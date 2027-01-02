// Placement generator for P4-ENC-BOT (120.0 x 16.0 mm, board frame: top-left = (0, 0), +x right, +y down)
// Enclosure frame mapping (viewed from Rear +Z -> -Z, +Y_encl UP -> -y_board):
//   Board spans X_encl = [-2.0 .. +118.0 mm] (10.0 mm clear of Display Bar anchors at -12.0 & +128.0!),
//               Y_encl = [-76.5 .. -60.5 mm] (3.6 mm clear of RearConsole_Right bottom inner wall -80.1!),
//               Z_encl = [18.6 .. 20.2 mm].
//   x_board = X_encl - (-2.0) = X_encl + 2.0
//   y_board = -60.5 - Y_encl
//
// Encoder 5-pin header centers (6 o'clock, dy=-7.96 below Y_encl=-65.5 -> Y_encl=-73.46 -> y_board = 12.96 mm):
//   ENC1..4 X_encl = [7.0, 41.0, 75.0, 109.0] -> x_board = [9.0, 43.0, 77.0, 111.0].
//   On B.Cu ("bottom") with rot = 270 deg, Pad 1 (+3V3) sits at x_center - 5.08 and Pad 5 (GND) at x_center + 5.08!
import { writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const DIR = dirname(fileURLToPath(import.meta.url));

const ENC_X = [9.0, 43.0, 77.0, 111.0];
const SOCKET_Y = 12.96; // Y_encl = -73.46 mm

const placement = {
  parts: {
    // Bottom-side (B.Cu, facing -Z toward bezel) 1x5 sockets: Pad 1 at x_center - 5.08
    J1: [ENC_X[0] - 5.08, SOCKET_Y, 270, "bottom"],
    J2: [ENC_X[1] - 5.08, SOCKET_Y, 270, "bottom"],
    J3: [ENC_X[2] - 5.08, SOCKET_Y, 270, "bottom"],
    J4: [ENC_X[3] - 5.08, SOCKET_Y, 270, "bottom"],
    // Top-side (F.Cu, facing +Z) 14-pin FFC centered at x=26.0 (between ENC1 & ENC2), cable mouth pointing UP (-y_board, rot=180)
    J5: [26.0, 4.9, 180],
    // Top-side 100nF 0805 decoupling cap right next to J5 +3V3/GND
    C1: [40.5, 5.2, 0],
  },
  overhang: {
    J5: 0.3, // FFC cable mouth flush near top edge y=0
  },
};

writeFileSync(join(DIR, "placement.json"), JSON.stringify(placement, null, 2));
console.log("Wrote p4_enc_bot/placement.json");
