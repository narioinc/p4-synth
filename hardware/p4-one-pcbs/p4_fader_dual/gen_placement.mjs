// Placement generator for P4-FADER-DUAL (49.5 x 90.5 mm, board frame: top-left = (0, 0), +x right, +y down)
// Enclosure frame mapping (viewed from Rear +Z -> -Z, +Y_encl UP -> -y_board):
//   Board spans X_encl = [-101.60 .. -52.10 mm], Y_encl = [-31.25 .. +59.25 mm], Z_encl = [10.0 .. 11.6 mm].
//   x_board = X_encl + 101.60
//   y_board = 59.25 - Y_encl
//
// 8x Existing FrontBezel_Left M2.5 Standoffs:
//   Fader 1 (pcx = -90.10): X_encl = [-97.60, -82.60] -> x_board = [4.00, 19.00]
//   Fader 2 (pcx = -64.10): X_encl = [-71.60, -56.60] -> x_board = [30.00, 45.00]
//   Both Y_encl = [+56.50, -28.50] -> y_board = [2.75, 87.75]
//
// 2x Bare Slide Pots (RV1, RV2 on B.Cu "bottom" facing -Z out the front bezel slots):
//   Slot X_encl = [-86.0, -60.0] -> x_board = [15.60, 41.60]; Slot Y_encl = +14.0 -> y_board = 45.25.
//   In Bourns PTA6043 footprint: travel axis is local y = +1.75 mm, length midpoint is local x = +36.75 mm,
//   Pad 1 (0%/GND) is at local (0, 0), Pad 3 (100%/+3V3) is at local (73.5, 0).
//   On B.Cu ("bottom", flipped X -> -X) with rot = 90 deg:
//     local (x, y) -> flipped (-x, y) -> rot +90 CCW (-y, -x) =>
//     Pad 1 (0,0) at origin (px, py); Pad 3 (73.5, 0) at (px, py - 73.5)!
//     Travel axis (local y = +1.75) lands at px - 1.75 => px = x_slot + 1.75, py = 45.25 + 36.75 = 82.00!
import { writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const DIR = dirname(fileURLToPath(import.meta.url));

const placement = {
  parts: {
    // 8x M2.5 mounting holes aligned 1:1 to FrontBezel_Left standoffs
    H1: [4.00,  2.75,  0],
    H2: [19.00, 2.75,  0],
    H3: [4.00,  87.75, 0],
    H4: [19.00, 87.75, 0],
    H5: [30.00, 2.75,  0],
    H6: [45.00, 2.75,  0],
    H7: [30.00, 87.75, 0],
    H8: [45.00, 87.75, 0],

    // 2x Bourns PTA6043 60mm-travel THT slide pots on B.Cu (facing -Z toward bezel slots)
    RV1: [15.60 + 1.75, 82.00, 90, "bottom"],
    RV2: [41.60 + 1.75, 82.00, 90, "bottom"],

    // 2x 3-pin JST-PH vertical headers on F.Cu (+Z rear face) in central channel (x = 27.5)
    J1: [27.50, 28.00, 90],
    J2: [27.50, 58.00, 90],

    // 1x4 2.54mm vertical B2B male mezzanine header on F.Cu at X_encl = -98.10 (x_board = 3.50), centered on Y_encl = +14.0 (y_board = 45.25)
    // Pad 1 at y = 45.25 - 3.81 = 41.44 .. Pad 4 at 49.06 -> mates directly into P4-CTRL-LEFT J_FAD_B2B!
    J3: [3.50, 41.44, 0],

    // 2x 100nF 0805 decoupling caps on F.Cu
    C1: [27.50, 18.00, 0],
    C2: [27.50, 72.00, 0],
  },
  overhang: {
    // Mounting holes at 2.75mm from top/bottom edges have 2.95mm courtyard radius (0.2mm nominal edge touch)
    H1: 0.3, H2: 0.3, H3: 0.3, H4: 0.3, H5: 0.3, H6: 0.3, H7: 0.3, H8: 0.3,
  },
};

writeFileSync(join(DIR, "placement.json"), JSON.stringify(placement, null, 2));
console.log("Wrote p4_fader_dual/placement.json");
