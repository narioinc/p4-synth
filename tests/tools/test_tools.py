import gzip
import http.server
import importlib.util
import json
import pathlib
import subprocess
import sys
import tempfile
import threading
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def load_module(name: str, path: pathlib.Path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


class TestExampleSynthsStructure(unittest.TestCase):
    def test_all_example_synths_have_required_project_files(self):
        examples_dir = ROOT / "examples"
        synths = sorted(p for p in examples_dir.glob("p4-*") if p.is_dir())
        self.assertGreaterEqual(len(synths), 10, "Expected at least 10 example synths")
        for s in synths:
            for req in ("CMakeLists.txt", "partitions.csv", "sdkconfig.defaults", "main/CMakeLists.txt"):
                self.assertTrue((s / req).is_file(), f"{s.name} missing {req}")
            part_txt = (s / "partitions.csv").read_text(encoding="utf-8")
            self.assertIn("ota_0", part_txt, f"{s.name}/partitions.csv missing ota_0")
            self.assertIn("ota_1", part_txt, f"{s.name}/partitions.csv missing ota_1")


class TestP4NewScaffolder(unittest.TestCase):
    def setUp(self):
        self.script = ROOT / "tools" / "p4-new" / "p4_new.py"
        self.mod = load_module("p4_new", self.script)

    def test_slugify_normalizes_and_falls_back(self):
        self.assertEqual(self.mod.slugify("My-Cool Synth!"), "my_cool_synth")
        self.assertEqual(self.mod.slugify("p4-strata_2"), "p4_strata_2")
        self.assertEqual(self.mod.slugify("   !!!  "), "my_p4_synth")

    def test_p4_new_scaffolds_complete_project_and_refuses_overwrite(self):
        self.assertTrue(self.script.is_file())
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = pathlib.Path(tmp) / "p4-utest"
            res = subprocess.run(
                [sys.executable, str(self.script), "p4-utest", "--dir", str(out_dir)],
                capture_output=True,
                text=True,
            )
            self.assertEqual(res.returncode, 0, f"p4_new.py failed: {res.stderr}")
            for req in ("CMakeLists.txt", "partitions.csv", "sdkconfig.defaults", "main/CMakeLists.txt", "main/main.c"):
                self.assertTrue((out_dir / req).is_file(), f"Missing scaffolded file: {req}")

            cmake = (out_dir / "CMakeLists.txt").read_text(encoding="utf-8")
            self.assertIn("project(p4_utest)", cmake)
            self.assertIn("sdk/layer1", cmake)

            main_c = (out_dir / "main" / "main.c").read_text(encoding="utf-8")
            self.assertIn('TAG = "p4_utest"', main_c)
            self.assertIn("p4synth_init", main_c)

            # Second invocation on the same directory must fail safely without clobbering
            res2 = subprocess.run(
                [sys.executable, str(self.script), "p4-utest", "--dir", str(out_dir)],
                capture_output=True,
                text=True,
            )
            self.assertNotEqual(res2.returncode, 0)
            self.assertIn("already exists", res2.stderr)


class TestP4PortTool(unittest.TestCase):
    def setUp(self):
        self.script = ROOT / "tools" / "p4-port" / "p4_port.py"
        self.mod = load_module("p4_port", self.script)

    def test_p4_port_cli_help(self):
        res = subprocess.run([sys.executable, str(self.script), "--help"], capture_output=True, text=True)
        self.assertEqual(res.returncode, 0, f"p4_port.py --help failed: {res.stderr}")
        self.assertIn("build", res.stdout)

    def test_detect_adapter_identifies_all_supported_layouts(self):
        cases = [
            ("fm1-base", "app/fm1.toml"),
            ("sloop3-hal", "hal/fm1/board.h"),
            ("felucca-bsp", "firmware/hal/fm1_lcd_hw.h"),
            ("fm1-open", "sdk/include/fm1_engine_control.h"),
        ]
        for expected, marker in cases:
            with tempfile.TemporaryDirectory() as tmp:
                p = pathlib.Path(tmp) / marker
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text("// marker\n", encoding="utf-8")
                self.assertEqual(self.mod.detect_adapter(pathlib.Path(tmp)), expected)

        with tempfile.TemporaryDirectory() as tmp:
            self.assertEqual(self.mod.detect_adapter(pathlib.Path(tmp)), "unknown")

    def test_discover_custom_sections_and_write_auto_lf(self):
        with tempfile.TemporaryDirectory() as tmp:
            src_dir = pathlib.Path(tmp) / "src"
            src_dir.mkdir()
            (src_dir / "engine.c").write_text(
                'static uint8_t buf[1024] __attribute__((section(".pool.audio")));\n'
                'static int16_t ram[512] __attribute__((section(".ramx")));\n'
                'void __attribute__((section(".fast_code"))) dsp_hot(void) {}\n'
                'void __attribute__((section(".iram0.text"))) std_iram(void) {}\n'
                'static int x __attribute__((section(".bss.std")));\n',
                encoding="utf-8",
            )
            text_secs, bss_secs = self.mod.discover_custom_sections([src_dir])
            self.assertEqual(text_secs, [".fast_code"])
            self.assertEqual(bss_secs, [".pool.audio", ".ramx"])

            lf_path = pathlib.Path(tmp) / "auto.lf"
            self.mod.write_auto_lf(lf_path, "fm1_test", [src_dir])
            lf_txt = lf_path.read_text(encoding="utf-8")
            self.assertIn("[sections:fm1_auto_text]", lf_txt)
            self.assertIn(".fast_code+", lf_txt)
            self.assertIn("[sections:fm1_auto_bss]", lf_txt)
            self.assertIn(".pool.audio+", lf_txt)
            self.assertIn(".ramx+", lf_txt)


class TestP4WasmBuild(unittest.TestCase):
    def test_p4_wasm_layer1_sources_exist_and_exclude_hw_drivers(self):
        mod = load_module("build_wasm", ROOT / "tools" / "p4-wasm" / "build_wasm.py")
        srcs = mod.collect_portable_layer1_sources()
        self.assertGreater(len(srcs), 20)
        names = {pathlib.Path(s).name for s in srcs}
        for must_have in ("p4_wavetable.c", "p4_wt_ui.c", "mvave_smc_pad.c"):
            self.assertIn(must_have, names)
        for must_exclude in ("p4_audio.c", "p4_usb_midi.c", "p4_usb_audio_host.c", "p4_sdcard.c", "p4_sdio_link.c"):
            self.assertNotIn(must_exclude, names, f"Hardware-only driver leaked into WASM build: {must_exclude}")
        for s in srcs:
            self.assertTrue(pathlib.Path(s).is_file(), f"WASM Layer 1 source missing: {s}")


class TestSyncSynthsAndBuildScripts(unittest.TestCase):
    def setUp(self):
        self.sync_mod = load_module("sync_synths", ROOT / "scripts" / "sync_synths.py")
        self.build_mod = load_module("build_script", ROOT / "scripts" / "build.py")

    def test_discover_synths_resolves_all_and_aliases(self):
        all_synths = self.sync_mod.discover_synths([])
        self.assertGreaterEqual(len(all_synths), 10)

        picked = self.sync_mod.discover_synths(["p4-drums", "p4_guitarsynth.bin"])
        self.assertEqual([p.name for p in picked], ["p4-drums", "p4-guitarsynth"])

        with self.assertRaises(SystemExit) as ctx:
            self.sync_mod.discover_synths(["p4-nonexistent-synth"])
        self.assertEqual(ctx.exception.code, 2)

    def test_find_app_bin_ignores_system_and_small_bins_and_prefers_project_name(self):
        with tempfile.TemporaryDirectory() as tmp:
            proj = pathlib.Path(tmp) / "p4-drums"
            bdir = proj / "build"
            bdir.mkdir(parents=True)
            (bdir / "bootloader.bin").write_bytes(b"\x00" * 200_000)
            (bdir / "partition-table.bin").write_bytes(b"\x00" * 200_000)
            (bdir / "p4_drums_flashed.bin").write_bytes(b"\x00" * 200_000)
            (bdir / "tiny.bin").write_bytes(b"\x00" * 1024)
            (bdir / "other_app.bin").write_bytes(b"\x00" * 150_000)
            (bdir / "p4_drums.bin").write_bytes(b"\x00" * 180_000)

            found = self.sync_mod.find_app_bin(proj)
            self.assertEqual(found.name, "p4_drums.bin")

            # Missing build dir must raise FileNotFoundError
            with self.assertRaises(FileNotFoundError):
                self.sync_mod.find_app_bin(pathlib.Path(tmp) / "no-build")

    def test_sync_synths_http_fetch_status_and_upload_against_mock_server(self):
        uploaded = {}

        class MockSynthHandler(http.server.BaseHTTPRequestHandler):
            def log_message(self, format, *args):
                pass

            def do_GET(self):
                if self.path == "/api/sd/firmwares":
                    body = json.dumps({"firmwares": [{"file": "p4_nova.bin", "size": 512000}]}).encode()
                    self.send_response(200)
                    self.send_header("Content-Type", "application/json")
                    self.send_header("Content-Length", str(len(body)))
                    self.end_headers()
                    self.wfile.write(body)
                elif self.path == "/api/status":
                    body = b'{"ok":true}'
                    self.send_response(200)
                    self.send_header("Content-Length", str(len(body)))
                    self.end_headers()
                    self.wfile.write(body)
                else:
                    self.send_response(404)
                    self.end_headers()

            def do_POST(self):
                length = int(self.headers.get("Content-Length", "0"))
                data = self.rfile.read(length)
                uploaded[self.path] = data
                body = b'{"saved":true}'
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

        server = http.server.HTTPServer(("127.0.0.1", 0), MockSynthHandler)
        host = f"127.0.0.1:{server.server_address[1]}"
        t = threading.Thread(target=server.serve_forever, daemon=True)
        t.start()
        try:
            sd_map = self.sync_mod.fetch_sd_map(host)
            self.assertEqual(sd_map, {"p4_nova.bin": 512000})
            self.assertTrue(self.sync_mod.wait_for_synth(host, max_wait=3))

            with tempfile.TemporaryDirectory() as tmp:
                bin_path = pathlib.Path(tmp) / "p4_test.bin"
                payload = b"P4SYNTH_TEST_BIN" * 64
                bin_path.write_bytes(payload)
                ok, msg = self.sync_mod.upload_one(host, bin_path, retries=1, timeout=10)
                self.assertTrue(ok, msg)
                self.assertIn("/api/sd/upload?file=p4_test.bin", uploaded)
                self.assertEqual(uploaded["/api/sd/upload?file=p4_test.bin"], payload)
        finally:
            server.shutdown()
            server.server_close()

    def test_build_py_bundle_webui_single_html_inlines_assets_and_gzips(self):
        with tempfile.TemporaryDirectory() as tmp:
            fake_root = pathlib.Path(tmp)
            dist = fake_root / "webui" / "dist"
            (dist / "assets").mkdir(parents=True)
            (fake_root / "firmware" / "c6-radio" / "main").mkdir(parents=True)
            (dist / "assets" / "app.css").write_text("body{color:red}", encoding="utf-8")
            (dist / "assets" / "app.js").write_text("console.log('p4');", encoding="utf-8")
            (dist / "index.html").write_text(
                '<html><head><link rel="stylesheet" href="/assets/app.css"></head>'
                '<body><script src="/assets/app.js"></script></body></html>',
                encoding="utf-8",
            )

            orig_root = self.build_mod.ROOT
            self.build_mod.ROOT = fake_root
            try:
                self.build_mod.bundle_webui_single_html()
            finally:
                self.build_mod.ROOT = orig_root

            out_html = fake_root / "firmware" / "c6-radio" / "main" / "webui_bundle.html"
            out_gz = fake_root / "firmware" / "c6-radio" / "main" / "webui_bundle.html.gz"
            self.assertTrue(out_html.is_file())
            self.assertTrue(out_gz.is_file())
            html_txt = out_html.read_text(encoding="utf-8")
            self.assertIn("<style>body{color:red}</style>", html_txt)
            self.assertIn("<script type=\"module\">console.log('p4');</script>", html_txt)
            self.assertEqual(gzip.decompress(out_gz.read_bytes()).decode("utf-8"), html_txt)


if __name__ == "__main__":
    unittest.main()
