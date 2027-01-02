// Placement generator for P4-WAVESHARE-HAT (53.0 x 24.0 mm, board frame: top-left = (0, 0), +x right, +y down)
// Orientation: When plugged onto the Waveshare ESP32-P4-WIFI6-DEV-KIT standing as in waveshare_size.jpg
//   (40-pin header along top edge of Waveshare board, USB-C/Audio at bottom, Ethernet on right):
//   - J1 (2x20 female socket on B.Cu "bottom") sits along the bottom edge of the HAT (y = 18.00 / 20.54):
//       * Pin 1 (3V3)  at (2.37, 20.54), Pin 2 (5V)     at (2.37, 18.00)  [Left / -X end]
//       * Pin 39 (GND) at (50.63, 20.54), Pin 40 (G45)  at (50.63, 18.00) [Right / +X end]
//   - The HAT body (y = 0 .. 16 mm) overhangs OUTWARD into the open interior synth cavity (AWAY from ESP32-P4/C6 & U.FL!).
//   - Rightmost 10 mm (x = 43 .. 53 mm, near Right Display Bar at X_global = +128.0) has ZERO tall components!
//   - Power entry J3 (JST-XH) + D1 (SS54) sit right at the left end directly above Pins 2 & 4 (+5V) (<8 mm power path!).
//   - J2 (14-pin FFC, rot=180, mouth UP -y_board) sits at x=25.5, y=4.9 directly above Pins 3..21 (planar non-crossing bus!).
import { writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const DIR = dirname(fileURLToPath(import.meta.url));

const placement = {
  parts: {
    // 40-pin socket on B.Cu facing down onto Waveshare male pins
    J1: [2.37, 19.60, 270, "bottom"],

    // Left power entry block (x = 3..13, directly above Pins 1..4): >= 3 mm away from 0805s per owner-defaults!
    J3: [4.20, 4.50, 0],     // 2-pin JST-XH (Pin 1 = +5V_EXT at 4.2, Pin 2 = GND at 6.7)
    D1: [7.20, 12.20, 180],  // SS54 Schottky (rot=180: Pin 2 Anode left @ 4.3, Pin 1 Cathode right @ 10.1 -> drops straight to Pins 2,4!)

    // Central 14-pin FFC connector (x = 14.5..36.5, y = 0.15..7.55, mouth pointing UP -y_board into open cavity)
    J2: [25.50, 4.90, 180],

    // Planar passive row between J2 and J1 (y = 12.20):
    C3: [15.50, 12.20, 0],   // +3V3 100nF decoupling
    R1: [21.00, 12.20, 0],   // Fader 1 1k series (right above Pin 11 GPIO21 at x=15.07)
    C1: [25.50, 12.20, 0],   // Fader 1 100nF to GND
    R2: [30.50, 12.20, 0],   // Fader 2 1k series (right above Pin 12 GPIO22 at x=15.07)
    C2: [35.00, 12.20, 0],   // Fader 2 100nF to GND

    // Qwiic 4-pin JST-SH on upper-right (x = 41.5, still left of Display Bar zone x=46..53, low 2.9mm height!)
    J4: [41.50, 3.60, 180],
  },
  overhang: {
    J2: 0.4,
    J4: 0.4,
  },
};

writeFileSync(join(DIR, "placement.json"), JSON.stringify(placement, null, 2));
console.log("Wrote p4_waveshare_hat/placement.json");
