#!/usr/bin/env python3
"""
Generate 8 studio-grade 48 kHz 16-bit seamless-loop WAV sample files for
P4-Granular Pro and optionally upload them to /sdcard/samples/ on a connected
P4-One over USB serial (P4SDPUT: protocol).

Usage:
  python3 scripts/gen_granular_samples.py                  # generate only -> dist/granular_samples/
  python3 scripts/gen_granular_samples.py --upload         # generate + upload to /sdcard/samples/
  python3 scripts/gen_granular_samples.py --upload --port /dev/ttyACM0
"""

import argparse
import glob
import math
import os
import pathlib
import struct
import sys
import time
import wave

SR = 48000
DUR_S = 3.0
N = int(SR * DUR_S)
TWO_PI = 2.0 * math.pi

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT_DIR = ROOT / "dist" / "granular_samples"


def write_wav_mono(path: pathlib.Path, samples: list[float]) -> None:
    # Seamless loop crossfade (first/last 64 ms) + soft-clip normalization
    xf = int(SR * 0.064)
    n = len(samples)
    out = list(samples)
    for i in range(xf):
        a = i / float(xf)
        # Blend end into start so loop wraps with zero click
        out[i] = out[i] * a + out[n - xf + i] * (1.0 - a)
    peak = max((abs(x) for x in out), default=1.0)
    scale = 0.88 / max(peak, 1e-6)
    pcm = bytearray(n * 2)
    for i, x in enumerate(out):
        v = math.tanh(x * scale * 1.15) * 0.92
        s16 = max(-32767, min(32767, int(v * 32767.0)))
        struct.pack_into("<h", pcm, i * 2, s16)
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(SR)
        wf.writeframes(bytes(pcm))


def gen_01_celestial_choir() -> list[float]:
    # Evolving formant choir (Cmaj9 -> Am9) with gentle vibrato
    notes = [130.81, 196.00, 246.94, 293.66, 329.63, 392.00]
    out = [0.0] * N
    for i in range(N):
        t = i / SR
        morph = 0.5 - 0.5 * math.cos(TWO_PI * t / DUR_S)
        s = 0.0
        for idx, f0 in enumerate(notes):
            vib = 1.0 + 0.004 * math.sin(TWO_PI * (4.2 + 0.3 * idx) * t)
            f = f0 * vib
            # Formant-like harmonics (fundamental + 2nd + 3rd + airy 5th)
            w = 0.7 + 0.3 * math.sin(TWO_PI * (0.33 * (idx + 1)) * t)
            s += w * (
                1.00 * math.sin(TWO_PI * f * t)
                + (0.45 + 0.25 * morph) * math.sin(TWO_PI * 2.0 * f * t + 0.4)
                + (0.28 - 0.12 * morph) * math.sin(TWO_PI * 3.0 * f * t + 1.1)
                + 0.14 * morph * math.sin(TWO_PI * 5.0 * f * t)
            )
        out[i] = s * 0.14
    return out


def gen_02_glass_marimba() -> list[float]:
    # Crystalline pentatonic marimba/glass arpeggio with woody overtones
    freqs = [261.63, 293.66, 329.63, 392.00, 440.00, 523.25, 659.25, 783.99]
    out = [0.0] * N
    step_s = DUR_S / 12.0
    for k in range(12):
        f = freqs[(k * 3) % len(freqs)]
        t0 = k * step_s
        i0 = int(t0 * SR)
        dur = int(min(0.85 * SR, N - i0))
        for j in range(dur):
            dt = j / SR
            env = math.exp(-dt * 4.8) * (1.0 - math.exp(-dt * 450.0))
            env_hi = math.exp(-dt * 16.0)
            v = (
                env * math.sin(TWO_PI * f * dt)
                + 0.42 * env_hi * math.sin(TWO_PI * f * 3.98 * dt)
                + 0.18 * env_hi * math.sin(TWO_PI * f * 9.21 * dt)
            )
            out[(i0 + j) % N] += v * 0.45
    return out


def gen_03_tape_mellotron() -> list[float]:
    # Warm detuned tape strings with subtle wow/flutter
    freqs = [130.81, 196.00, 261.63, 311.13, 392.00, 523.25]  # Cm7 lush
    out = [0.0] * N
    for i in range(N):
        t = i / SR
        wow = 1.0 + 0.0035 * math.sin(TWO_PI * 0.67 * t) + 0.0012 * math.sin(TWO_PI * 5.3 * t)
        s = 0.0
        for idx, f0 in enumerate(freqs):
            for det in (-0.0035, 0.0, 0.0038):
                f = f0 * (1.0 + det) * wow
                # Bandlimited warm saw (6 harmonics)
                for h in range(1, 7):
                    s += (1.0 / (h * h * 0.7 + 0.3)) * math.sin(TWO_PI * f * h * t + idx * 0.7)
        out[i] = s * 0.045
    return out


def gen_04_analog_brass() -> list[float]:
    # Rich brass swell with harmonic filter sweep
    freqs = [130.81, 196.00, 246.94, 329.63]
    out = [0.0] * N
    for i in range(N):
        t = i / SR
        swell = 0.35 + 0.65 * (0.5 - 0.5 * math.cos(TWO_PI * t / DUR_S))
        s = 0.0
        for idx, f0 in enumerate(freqs):
            for det in (-0.0025, 0.0025):
                f = f0 * (1.0 + det)
                for h in range(1, 10):
                    atten = math.exp(-h * (0.55 - 0.38 * swell))
                    s += atten * (1.0 / h) * math.sin(TWO_PI * f * h * t + idx)
        out[i] = s * 0.14
    return out


def gen_05_crystal_harp() -> list[float]:
    # Shimmering Lydian harp glissando (C D E F# G A B C5 D5 E5 F#5 G5)
    freqs = [261.63, 293.66, 329.63, 369.99, 392.00, 440.00, 493.88,
             523.25, 587.33, 659.25, 739.99, 783.99, 987.77, 1046.50]
    out = [0.0] * N
    step_s = DUR_S / len(freqs)
    for k, f in enumerate(freqs):
        i0 = int(k * step_s * SR)
        dur = int(1.6 * SR)
        for j in range(dur):
            dt = j / SR
            env = math.exp(-dt * 2.4) * (1.0 - math.exp(-dt * 600.0))
            v = env * (
                1.0 * math.sin(TWO_PI * f * dt)
                + 0.45 * math.exp(-dt * 3.0) * math.sin(TWO_PI * 2.0 * f * dt)
                + 0.22 * math.exp(-dt * 6.0) * math.sin(TWO_PI * 3.0 * f * dt)
                + 0.12 * math.exp(-dt * 9.0) * math.sin(TWO_PI * 4.0 * f * dt)
            )
            out[(i0 + j) % N] += v * 0.32
    return out


def gen_06_deep_sub_drone() -> list[float]:
    # Sub-bass + fifths + slow evolving metallic overtone bed
    out = [0.0] * N
    for i in range(N):
        t = i / SR
        lfo1 = 0.5 + 0.5 * math.sin(TWO_PI * (1.0 / DUR_S) * t)
        lfo2 = 0.5 + 0.5 * math.sin(TWO_PI * (2.0 / DUR_S) * t + 1.2)
        s = (
            0.90 * math.sin(TWO_PI * 65.41 * t)
            + 0.55 * math.sin(TWO_PI * 130.81 * t + 0.4 * lfo1)
            + 0.40 * math.sin(TWO_PI * 196.00 * t + 0.8 * lfo2)
            + 0.25 * lfo1 * math.sin(TWO_PI * 261.63 * t + 1.5 * math.sin(TWO_PI * 130.81 * t))
            + 0.18 * lfo2 * math.sin(TWO_PI * 392.00 * t)
        )
        out[i] = s * 0.35
    return out


def gen_07_metallic_bells() -> list[float]:
    # FM tubular / Tibetan bell cluster (inharmonic FM ratios 1 : 2.756 : 5.404)
    roots = [261.63, 392.00, 523.25, 329.63, 587.33, 440.00]
    out = [0.0] * N
    step_s = DUR_S / len(roots)
    for k, f in enumerate(roots):
        i0 = int(k * step_s * SR)
        dur = int(2.1 * SR)
        for j in range(dur):
            dt = j / SR
            env = math.exp(-dt * 1.9) * (1.0 - math.exp(-dt * 500.0))
            idx = 2.6 * math.exp(-dt * 4.2)
            mod = idx * math.sin(TWO_PI * f * 2.756 * dt)
            v = env * (
                0.75 * math.sin(TWO_PI * f * dt + mod)
                + 0.30 * math.exp(-dt * 2.5) * math.sin(TWO_PI * f * 2.003 * dt)
                + 0.16 * math.exp(-dt * 5.0) * math.sin(TWO_PI * f * 5.404 * dt)
            )
            out[(i0 + j) % N] += v * 0.36
    return out


def gen_08_warm_rhodes() -> list[float]:
    # Warm tine electric piano chord (Fmaj9) with stereo-feel tremolo
    freqs = [174.61, 220.00, 261.63, 329.63, 392.00]
    out = [0.0] * N
    for i in range(N):
        t = i / SR
        trem = 0.78 + 0.22 * math.sin(TWO_PI * 3.0 * t)
        tine_env = math.exp(-t * 3.2) + 0.25 * math.exp(-((t - 1.5) ** 2) * 8.0)
        s = 0.0
        for idx, f in enumerate(freqs):
            s += (
                0.85 * math.sin(TWO_PI * f * t + idx * 0.3)
                + 0.25 * math.sin(TWO_PI * 2.0 * f * t)
                + 0.22 * tine_env * math.sin(TWO_PI * 7.0 * f * t)
            )
        out[i] = s * trem * 0.16
    return out


SAMPLES = [
    ("01_celestial_choir.wav", gen_01_celestial_choir),
    ("02_glass_marimba.wav",   gen_02_glass_marimba),
    ("03_tape_mellotron.wav",  gen_03_tape_mellotron),
    ("04_analog_brass.wav",    gen_04_analog_brass),
    ("05_crystal_harp.wav",    gen_05_crystal_harp),
    ("06_deep_sub_drone.wav",  gen_06_deep_sub_drone),
    ("07_metallic_bells.wav",  gen_07_metallic_bells),
    ("08_warm_rhodes.wav",     gen_08_warm_rhodes),
]


def detect_port() -> str:
    matches = sorted(glob.glob("/dev/serial/by-id/usb-1a86_USB_Single_Serial*-if00"))
    if matches:
        return os.path.realpath(matches[0])
    for p in ("/dev/ttyACM0", "/dev/ttyACM1"):
        if os.path.exists(p):
            return p
    raise RuntimeError("No ESP32-P4 USB serial port found")


def wait_token(ser, prefix: str, timeout: float = 8.0) -> str:
    deadline = time.monotonic() + timeout
    buf = b""
    while time.monotonic() < deadline:
        chunk = ser.read(ser.in_waiting or 1)
        if chunk:
            buf += chunk
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                txt = line.decode("utf-8", errors="replace").strip()
                if prefix in txt:
                    return txt
                if "@@P4SDPUT:ERR" in txt:
                    raise RuntimeError(f"Device error: {txt}")
    raise TimeoutError(f"Timed out waiting for {prefix}")


def upload_wav(ser, wav_path: pathlib.Path) -> None:
    data = wav_path.read_bytes()
    rel = f"/samples/{wav_path.name}"
    ser.reset_input_buffer()
    ser.write(f"\nP4SDPUT:{rel} {len(data)}\n".encode("ascii"))
    ser.flush()
    wait_token(ser, "@@P4SDPUT:READY", timeout=6.0)

    chunk_sz = 2048
    t0 = time.monotonic()
    for off in range(0, len(data), chunk_sz):
        chunk = data[off : off + chunk_sz]
        ser.write(chunk)
        ser.flush()
        wait_token(ser, "@@P4SDPUT:ACK", timeout=6.0)
    ok_line = wait_token(ser, "@@P4SDPUT:OK", timeout=6.0)
    dt = time.monotonic() - t0
    print(f"  [OK] {rel} ({len(data):,} B) in {dt:.1f}s ({len(data)/1024/dt:.1f} KB/s) -> {ok_line}")


def main() -> None:
    ap = argparse.ArgumentParser(description="Generate & upload 8 granular WAV samples to P4-One SD card")
    ap.add_argument("--upload", action="store_true", help="Upload generated WAVs to /sdcard/samples/ over USB serial")
    ap.add_argument("--port", default="", help="Override serial port (e.g. /dev/ttyACM0)")
    args = ap.parse_args()

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    paths: list[pathlib.Path] = []
    for fname, fn in SAMPLES:
        out_p = OUT_DIR / fname
        print(f"Generating {out_p.name} ({DUR_S:.1f}s @ {SR} Hz)...")
        write_wav_mono(out_p, fn())
        paths.append(out_p)

    print(f"\nGenerated {len(paths)} WAV files in {OUT_DIR}")

    if args.upload:
        import serial  # type: ignore
        port = args.port or detect_port()
        print(f"\nUploading {len(paths)} WAV files to /sdcard/samples/ via {port} @ 115200...")
        with serial.Serial(port, 115200, timeout=0.2, dsrdtr=False, rtscts=False) as ser:
            ser.dtr = False
            ser.rts = False
            time.sleep(0.3)
            for p in paths:
                upload_wav(ser, p)
        print("\nAll 8 WAV samples uploaded to /sdcard/samples/!")


if __name__ == "__main__":
    main()
