#!/usr/bin/env python3
"""Unified host-native unit & integration test runner for P4-1 Synth SDK and tools."""
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SHIMS = ROOT / "tests" / "host_shims"
L1_INC = ROOT / "sdk" / "layer1" / "include"
L2_INC = ROOT / "sdk" / "layer2-fm1" / "include"
COMMON_INC = ROOT / "sdk" / "common"


def run(cmd, cwd=ROOT, label=""):
    print(f"\n=== {label or ' '.join(cmd)} ===")
    res = subprocess.run(cmd, cwd=cwd)
    if res.returncode != 0:
        print(f"FAILED: {label} (exit {res.returncode})")
        sys.exit(res.returncode)


def main():
    with tempfile.TemporaryDirectory(prefix="p4_tests_") as build_dir:
        bd = pathlib.Path(build_dir)
        base_cflags = [
            "gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
            "-Wno-unused-function", "-Wno-unused-parameter",
            f"-I{SHIMS}", f"-I{L1_INC}", f"-I{L2_INC}", f"-I{COMMON_INC}",
        ]

        # 1. Layer 1 Core DSP, Velocity, RingBuf, Filters, Reverb, Tuning
        bin_dsp = bd / "test_dsp_core"
        run(base_cflags + [
            str(ROOT / "tests/layer1/test_dsp_core.c"),
            str(ROOT / "sdk/layer1/dsp/p4_fastmath.c"),
            str(ROOT / "sdk/layer1/dsp/p4_fx.c"),
            str(ROOT / "sdk/layer1/dsp/p4_pitch.c"),
            str(ROOT / "sdk/layer1/dsp/p4_pitch_detect.c"),
            str(ROOT / "sdk/layer1/dsp/p4_physical.c"),
            str(ROOT / "sdk/layer1/dsp/p4_tuning.c"),
            "-lm", "-o", str(bin_dsp),
        ], label="Compile Layer 1 DSP Core Tests")
        run([str(bin_dsp)], label="Run Layer 1 DSP Core Tests")

        # 2. Layer 1 Advanced Wavetable v2 Engine
        bin_wt = bd / "test_wavetable"
        run(base_cflags + [
            str(ROOT / "tests/layer1/test_wavetable.c"),
            str(ROOT / "sdk/layer1/dsp/p4_fastmath.c"),
            str(ROOT / "sdk/layer1/dsp/p4_wavetable.c"),
            "-lm", "-o", str(bin_wt),
        ], label="Compile Layer 1 Wavetable v2 Tests")
        run([str(bin_wt)], label="Run Layer 1 Wavetable v2 Tests")

        # 3. Layer 1 USB-MIDI Surface Profiles (SMC-PAD Cable 2 LEDs, Akai, etc.)
        bin_midi = bd / "test_midi_profiles"
        run(base_cflags + [
            str(ROOT / "tests/layer1/test_midi_profiles.c"),
            str(ROOT / "sdk/layer1/midi/profiles/mvave_smc_pad.c"),
            str(ROOT / "sdk/layer1/midi/profiles/akai_mpk_mini_mk4.c"),
            "-lm", "-o", str(bin_midi),
        ], label="Compile Layer 1 MIDI Profile Tests")
        run([str(bin_midi)], label="Run Layer 1 MIDI Profile Tests")

        # 4. Layer 2 FM-1 Virtualization & SDIO Link Protocol Invariants
        bin_l2 = bd / "test_fm1_virt"
        run(base_cflags + [
            str(ROOT / "tests/layer2/test_fm1_virt.c"),
            "-o", str(bin_l2),
        ], label="Compile Layer 2 & Link Protocol Tests")
        run([str(bin_l2)], label="Run Layer 2 & Link Protocol Tests")

    # 5. Rust p4-tools-core Unit & Integration Tests
    run([
        "cargo", "test", "--manifest-path", str(ROOT / "tools/p4-tools/Cargo.toml"),
    ], label="Run Rust p4-tools Unit & Integration Tests")

    # 6. Python Tools Unit & Integration Tests
    run([
        sys.executable, "-m", "unittest", "discover", "-s", str(ROOT / "tests/tools"), "-v",
    ], label="Run Python Tools Tests")

    print("\nALL P4-1 SYNTH UNIT & INTEGRATION TESTS PASSED!")


if __name__ == "__main__":
    main()
