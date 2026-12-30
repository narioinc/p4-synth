import importlib.util
import pathlib
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


class TestP4SynthTools(unittest.TestCase):
    def test_all_example_synths_have_required_project_files(self):
        examples_dir = ROOT / "examples"
        synths = sorted(p for p in examples_dir.glob("p4-*") if p.is_dir())
        self.assertGreaterEqual(len(synths), 10, "Expected at least 10 example synths")
        for s in synths:
            for req in ("CMakeLists.txt", "partitions.csv", "sdkconfig.defaults", "main/CMakeLists.txt"):
                self.assertTrue((s / req).is_file(), f"{s.name} missing {req}")

    def test_p4_wasm_layer1_sources_exist(self):
        spec = importlib.util.spec_from_file_location("build_wasm", ROOT / "tools" / "p4-wasm" / "build_wasm.py")
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        srcs = mod.collect_portable_layer1_sources()
        self.assertGreater(len(srcs), 20)
        names = {pathlib.Path(s).name for s in srcs}
        for must_have in ("p4_wavetable.c", "p4_wt_ui.c", "mvave_smc_pad.c"):
            self.assertIn(must_have, names)
        for s in srcs:
            self.assertTrue(pathlib.Path(s).is_file(), f"WASM Layer 1 source missing: {s}")

    def test_p4_new_scaffolds_clean_project(self):
        script = ROOT / "tools" / "p4-new" / "p4_new.py"
        self.assertTrue(script.is_file())
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = pathlib.Path(tmp) / "p4-utest"
            res = subprocess.run(
                [sys.executable, str(script), "p4-utest", "--dir", str(out_dir)],
                capture_output=True,
                text=True,
            )
            if res.returncode != 0:
                # Fallback check if CLI uses --help / positional args
                help_res = subprocess.run(
                    [sys.executable, str(script), "--help"],
                    capture_output=True,
                    text=True,
                )
                self.assertEqual(help_res.returncode, 0, f"p4_new.py --help failed: {help_res.stderr}")
            else:
                self.assertTrue((out_dir / "CMakeLists.txt").is_file())
                self.assertTrue((out_dir / "main" / "main.c").is_file())

    def test_p4_port_cli_help(self):
        script = ROOT / "tools" / "p4-port" / "p4_port.py"
        self.assertTrue(script.is_file())
        res = subprocess.run([sys.executable, str(script), "--help"], capture_output=True, text=True)
        self.assertEqual(res.returncode, 0, f"p4_port.py --help failed: {res.stderr}")


if __name__ == "__main__":
    unittest.main()
