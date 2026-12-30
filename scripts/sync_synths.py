#!/usr/bin/env python3
"""
Rebuild all (or selected) P4-1 sample synths in examples/p4-* and upload them
one by one to the synth's microSD card (/sdcard/firmwares) over Wi-Fi, with
automatic retries and final byte-size verification.

Usage examples:
  python3 scripts/sync_synths.py                       # build all + upload all
  python3 scripts/sync_synths.py p4-drums p4-prism     # build & upload selected
  python3 scripts/sync_synths.py --upload-only         # upload dist/sdcard_firmwares/*.bin
  python3 scripts/sync_synths.py --build-only          # rebuild only, no upload
  python3 scripts/sync_synths.py --skip-matching       # resume: skip files with matching SD size
  python3 scripts/sync_synths.py --host 192.168.68.79  # override mDNS discovery
"""

import argparse
import glob
import json
import os
import pathlib
import shutil
import subprocess
import sys
import time
import urllib.error
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
EXAMPLES_DIR = ROOT / "examples"
STAGE_DIR = ROOT / "dist" / "sdcard_firmwares"

EXCLUDED_BINS = {
    "bootloader.bin",
    "partition-table.bin",
    "ota_data_initial.bin",
}


def find_idf_activate_script() -> str | None:
    if os.environ.get("IDF_ACTIVATE_SCRIPT"):
        return os.environ["IDF_ACTIVATE_SCRIPT"]
    if os.environ.get("IDF_PATH") and shutil.which("idf.py"):
        return None
    idf_path = os.environ.get("IDF_PATH")
    if idf_path:
        export_sh = os.path.join(idf_path, "export.sh")
        if os.path.exists(export_sh):
            return export_sh
    candidates = sorted(glob.glob(os.path.expanduser("~/.espressif/tools/activate_idf_*.sh")))
    if candidates:
        return candidates[-1]
    for fallback in ("/opt/esp/idf/export.sh", os.path.expanduser("~/esp/esp-idf/export.sh")):
        if os.path.exists(fallback):
            return fallback
    return None


def discover_synths(selected: list[str]) -> list[pathlib.Path]:
    all_dirs = sorted(
        p for p in EXAMPLES_DIR.glob("p4-*")
        if p.is_dir() and (p / "CMakeLists.txt").exists()
    )
    if not selected:
        return all_dirs

    by_name = {p.name: p for p in all_dirs}
    # Also accept underscore names like p4_drums or p4_drums.bin
    result: list[pathlib.Path] = []
    for raw in selected:
        key = raw.removesuffix(".bin").replace("_", "-")
        if key not in by_name:
            print(f"ERROR: Unknown synth '{raw}'. Available: {', '.join(by_name.keys())}", file=sys.stderr)
            sys.exit(2)
        result.append(by_name[key])
    return result


def find_app_bin(proj_dir: pathlib.Path) -> pathlib.Path:
    build_dir = proj_dir / "build"
    if not build_dir.is_dir():
        raise FileNotFoundError(f"No build/ directory in {proj_dir}")
    candidates = []
    for b in sorted(build_dir.glob("*.bin")):
        if b.name in EXCLUDED_BINS or b.name.endswith("_flashed.bin"):
            continue
        if b.stat().st_size > 100_000:
            candidates.append(b)
    if not candidates:
        raise FileNotFoundError(f"No app .bin (>100 KB) found in {build_dir}")
    # Prefer the binary matching the project dir name (e.g. p4_drums.bin)
    expected = proj_dir.name.replace("-", "_") + ".bin"
    for c in candidates:
        if c.name == expected:
            return c
    return candidates[0]


def build_synth(proj_dir: pathlib.Path, activate: str | None, clean: bool) -> pathlib.Path:
    prefix = f"source '{activate}' >/dev/null 2>&1 && " if activate else ""
    idf_cmd = "fullclean build" if clean else "build"
    cmd = f"{prefix}idf.py -DIDF_TARGET=esp32p4 {idf_cmd}"
    t0 = time.monotonic()
    res = subprocess.run(["bash", "-c", cmd], cwd=str(proj_dir))
    if res.returncode != 0:
        raise RuntimeError(f"Build failed for {proj_dir.name} (exit {res.returncode})")
    app_bin = find_app_bin(proj_dir)
    STAGE_DIR.mkdir(parents=True, exist_ok=True)
    staged = STAGE_DIR / app_bin.name
    shutil.copy2(app_bin, staged)
    dt = time.monotonic() - t0
    print(f"  -> Built {staged.name} ({staged.stat().st_size:,} B) in {dt:.1f}s")
    return staged


def resolve_host(host: str) -> str:
    if host != "p4-synth.local":
        return host
    if shutil.which("avahi-resolve"):
        try:
            out = subprocess.check_output(
                ["avahi-resolve", "-4", "-n", "p4-synth.local"],
                stderr=subprocess.DEVNULL,
                timeout=4,
                text=True,
            ).strip()
            parts = out.split()
            if len(parts) >= 2:
                return parts[1]
        except Exception:
            pass
    return host


def http_get_json(url: str, timeout: float = 10.0) -> dict:
    req = urllib.request.Request(url, method="GET")
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return json.loads(resp.read().decode("utf-8"))


def fetch_sd_map(host: str) -> dict[str, int]:
    data = http_get_json(f"http://{host}/api/sd/firmwares", timeout=15.0)
    entries = data.get("firmwares", []) if isinstance(data, dict) else []
    return {e["file"]: int(e["size"]) for e in entries if "file" in e and "size" in e}


def wait_for_synth(host: str, max_wait: int = 20) -> bool:
    deadline = time.monotonic() + max_wait
    while time.monotonic() < deadline:
        try:
            http_get_json(f"http://{host}/api/status", timeout=8.0)
            return True
        except Exception:
            time.sleep(1.5)
    return False


def upload_one(host: str, bin_path: pathlib.Path, retries: int, timeout: int) -> tuple[bool, str]:
    url = f"http://{host}/api/sd/upload?file={bin_path.name}"
    for attempt in range(1, retries + 1):
        cmd = [
            "curl", "-sS",
            "--max-time", str(timeout),
            "-H", "Expect:",
            "-w", "\n%{time_total} %{speed_upload}",
            "-X", "POST",
            "--data-binary", f"@{bin_path}",
            url,
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        out = (res.stdout + res.stderr).strip()
        lines = out.splitlines()
        body = "\n".join(lines[:-1]) if len(lines) >= 2 else out
        stats = lines[-1] if len(lines) >= 2 else ""

        if res.returncode == 0 and '"saved":true' in body:
            try:
                t_sec, bps = stats.split()
                kbps = float(bps) / 1024.0
                return True, f"saved in {float(t_sec):.1f}s ({kbps:.1f} KB/s)"
            except Exception:
                return True, "saved"

        err_msg = body or out or f"curl exit {res.returncode}"
        if attempt < retries:
            print(f"     attempt {attempt}/{retries} failed ({err_msg}); waiting before retry...")
            time.sleep(3)
            wait_for_synth(host, max_wait=12)
        else:
            return False, err_msg
    return False, "unreachable"


def main() -> None:
    ap = argparse.ArgumentParser(
        description="Rebuild and upload P4-1 sample synth firmwares to microSD."
    )
    ap.add_argument(
        "synths", nargs="*",
        help="Optional synth names (e.g. p4-drums p4-prism). Defaults to all examples/p4-*.",
    )
    ap.add_argument("--host", default="p4-synth.local", help="Synth hostname or IP (default: p4-synth.local)")
    ap.add_argument("--build-only", action="store_true", help="Only rebuild and stage binaries; skip upload")
    ap.add_argument("--upload-only", action="store_true", help="Skip building; upload already-staged binaries")
    ap.add_argument("--clean", action="store_true", help="Run idf.py fullclean before building each synth")
    ap.add_argument("--skip-matching", action="store_true", help="Skip upload if SD already has exact matching file size")
    ap.add_argument("--retries", type=int, default=3, help="Upload retries per file (default: 3)")
    ap.add_argument("--timeout", type=int, default=90, help="Per-file upload timeout in seconds (default: 90)")
    ap.add_argument("--pause", type=float, default=1.5, help="Pause in seconds between uploads (default: 1.5)")
    args = ap.parse_args()

    if args.build_only and args.upload_only:
        ap.error("--build-only and --upload-only cannot be used together")

    synths = discover_synths(args.synths)
    if not synths:
        print("No sample synths found in examples/p4-*", file=sys.stderr)
        sys.exit(1)

    staged_bins: list[pathlib.Path] = []

    # ── Phase 1: Build ────────────────────────────────────────────────────────
    if not args.upload_only:
        activate = find_idf_activate_script()
        print(f"=== Building {len(synths)} synth(s) (IDF: {activate or 'active env'}) ===")
        build_failures: list[str] = []
        for idx, proj in enumerate(synths, 1):
            print(f"\n[{idx}/{len(synths)}] Building {proj.name} ...")
            try:
                staged_bins.append(build_synth(proj, activate, args.clean))
            except Exception as exc:
                print(f"  !! FAILED: {exc}", file=sys.stderr)
                build_failures.append(proj.name)
        if build_failures:
            print(f"\nBuild failed for {len(build_failures)} synth(s): {', '.join(build_failures)}", file=sys.stderr)
            sys.exit(1)
    else:
        for proj in synths:
            expected = STAGE_DIR / (proj.name.replace("-", "_") + ".bin")
            if not expected.exists():
                try:
                    app_bin = find_app_bin(proj)
                    STAGE_DIR.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(app_bin, STAGE_DIR / app_bin.name)
                    expected = STAGE_DIR / app_bin.name
                except FileNotFoundError:
                    print(f"ERROR: Missing staged binary {expected}. Run without --upload-only first.", file=sys.stderr)
                    sys.exit(1)
            staged_bins.append(expected)

    if args.build_only:
        print(f"\nAll {len(staged_bins)} binary(ies) staged in {STAGE_DIR.relative_to(ROOT)}/.")
        return

    # ── Phase 2: Upload ───────────────────────────────────────────────────────
    host = resolve_host(args.host)
    print(f"\n=== Connecting to synth at {host} ===")
    if not wait_for_synth(host, max_wait=12):
        print(f"ERROR: Synth at {host} is unreachable (/api/status timed out).", file=sys.stderr)
        print("Check Wi-Fi or reset the synth, then re-run with: --upload-only --skip-matching", file=sys.stderr)
        sys.exit(1)

    sd_before: dict[str, int] = {}
    if args.skip_matching:
        try:
            sd_before = fetch_sd_map(host)
        except Exception as exc:
            print(f"Warning: could not fetch current SD list ({exc}); uploading all.")

    print(f"\n=== Uploading {len(staged_bins)} firmware(s) to microSD ===")
    failed: list[str] = []
    skipped = 0
    uploaded = 0

    for idx, bin_path in enumerate(staged_bins, 1):
        sz = bin_path.stat().st_size
        if args.skip_matching and sd_before.get(bin_path.name) == sz:
            print(f"[{idx}/{len(staged_bins)}] {bin_path.name:20s} ({sz:>7,} B) -> skipped (size matches SD)")
            skipped += 1
            continue

        print(f"[{idx}/{len(staged_bins)}] {bin_path.name:20s} ({sz:>7,} B) ... ", end="", flush=True)
        ok, info = upload_one(host, bin_path, args.retries, args.timeout)
        if ok:
            print(f"OK ({info})")
            uploaded += 1
        else:
            print(f"FAILED ({info})")
            failed.append(bin_path.name)

        if idx < len(staged_bins) and args.pause > 0:
            time.sleep(args.pause)

    # ── Phase 3: Verify ───────────────────────────────────────────────────────
    print(f"\n=== Verifying microSD contents on {host} ===")
    try:
        sd_after = fetch_sd_map(host)
        mismatches = []
        for bin_path in staged_bins:
            local_sz = bin_path.stat().st_size
            sd_sz = sd_after.get(bin_path.name)
            if sd_sz != local_sz:
                mismatches.append((bin_path.name, local_sz, sd_sz))
        print(f"Uploaded: {uploaded}, Skipped: {skipped}, Failed: {len(failed)}, SD total: {len(sd_after)}")
        if mismatches:
            print("Size mismatches on microSD:", file=sys.stderr)
            for name, lsz, ssz in mismatches:
                print(f"  {name}: local={lsz}, sd={ssz}", file=sys.stderr)
            sys.exit(1)
    except Exception as exc:
        print(f"Warning: could not verify final SD list ({exc})", file=sys.stderr)

    if failed:
        print(f"\nFailed uploads ({len(failed)}): {', '.join(failed)}", file=sys.stderr)
        print("Re-run with: python3 scripts/sync_synths.py --upload-only --skip-matching", file=sys.stderr)
        sys.exit(1)

    print("\nAll synths synced and verified on microSD!")


if __name__ == "__main__":
    main()
