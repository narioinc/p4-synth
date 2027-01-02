// Placement generator for P4-CTRL-LEFT (57.0 x 94.0 mm, board frame: top-left = (0, 0), +x right, +y down)
// Enclosure frame mapping (viewed from Rear +Z -> -Z, +Y_encl UP -> -y_board):
//   Board spans X_encl = [-152.00 .. -95.00 mm], Y_encl = [-30.50 .. +63.50 mm], Z_encl = [18.60 .. 20.20 mm].
//   x_board = X_encl + 152.00
//   y_board = 63.50 - Y_encl
//
// 6x Round-PCB EC11 1x05 Female Sockets on B.Cu ("bottom", rot=270, Pad 1 at x_shaft - 5.08, y = y_shaft + 7.96):
//   Cols: X_encl = [-140.0, -114.0] -> x_shaft = [12.00, 38.00] -> Pad 1 x = [6.92, 32.92]
//   Rows: Y_encl = [+46.0, +14.0, -18.0] -> y_shaft = [17.50, 49.50, 81.50] -> Socket y = [25.46, 57.46, 89.46]
//
// 1x04 Mezzanine Female Socket J10 on B.Cu ("bottom", rot=0) mating 1:1 with P4-FADER-DUAL J3:
//   X_encl = -98.10 -> x_board = 53.90; Pad 1 (+3V3) at Y_encl = +17.81 -> y_board = 45.69 (Pad 4 at 53.31).
//
// Active ICs & Connectors on F.Cu (+Z rear face, wide open between the 3 encoder socket rows!):
//   - Top band (y = 0 .. 22 mm, above Row 1 sockets at y=25.46):
//       * J12 (J_HAT_FFC14, rot=180, mouth UP -y_board at y=0.25 -> routes along top edge above LiPo to Waveshare HAT!)
//       * C3 (10uF bulk cap) + R3/R4 (INT1/INT2 pull-ups)
//   - Upper-mid band (y = 30 .. 53 mm, between Row 1 y=25.46 and Row 2 y=57.46 -> 28 mm clear vertical band!):
//       * U1 (MCP23017 @ 0x20, SOIC-28W 11.9 x 18.4 mm) centered at x = 25.0, y = 41.5 + C1 + R1
//       * J8 (J_FAD1_JST 3p JST-PH) at x = 48.0, y = 34.0
//   - Lower-mid band (y = 61 .. 85 mm, between Row 2 y=57.46 and Row 3 y=89.46 -> 28 mm clear vertical band!):
//       * U2 (MCP23017 @ 0x21, SOIC-28W 11.9 x 18.4 mm) centered at x = 20.0, y = 73.5 + C2 + R2
//       * J9 (J_FAD2_JST 3p JST-PH) at x = 48.0, y = 63.5
//       * J7 (J_BOT_FFC14, rot=90 or 270 -> mouth RIGHT +x_board at x=52.1, y=76.5 -> straight to P4-ENC-BOT!)
//       * J11 (J_HTTM_V2 7p JST-SH) at x = 25.0, y = 90.4 (fits cleanly in the 12.2 mm gap between J5 x<=18.8 & J6 x>=31.1!)
import { writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const DIR = dirname(fileURLToPath(import.meta.url));

const placement = {
  parts: {
    // 6x EC11 1x05 sockets on B.Cu
    J1: [6.92,  25.46, 270, "bottom"],
    J2: [32.92, 25.46, 270, "bottom"],
    J3: [6.92,  57.46, 270, "bottom"],
    J4: [32.92, 57.46, 270, "bottom"],
    J5: [6.92,  89.46, 270, "bottom"],
    J6: [32.92, 89.46, 270, "bottom"],

    // 1x04 B2B mezzanine socket on B.Cu (exact 0.00mm 3D match to P4-FADER-DUAL J3: Y_encl = +17.81 .. +10.19!)
    J10: [53.90, 45.69, 180, "bottom"],

    // Top band (y = 4..16): J12 FFC to Waveshare HAT (mouth UP -y_board, rot=180)
    J12: [26.00, 4.90, 180],
    C3:  [42.00, 5.50, 0],
    R3:  [42.00, 9.50, 0],
    R4:  [42.00, 13.50, 0],

    // Upper-mid band (y = 30..53): U1 (0x20) + C1 + R1 + J8 (Fader 1 JST-PH)
    U1:  [23.00, 41.50, 0],
    C1:  [11.50, 34.50, 90],
    R1:  [11.50, 48.50, 90],
    J8:  [48.50, 33.00, 90],

    // Lower-mid band (y = 61..85): U2 (0x21) + C2 + R2 + J9 (Fader 2 JST-PH) + J7 (FFC from P4-ENC-BOT, mouth RIGHT +x_board)
    U2:  [18.00, 73.50, 0],
    C2:  [8.50,  66.50, 90],
    R2:  [8.50,  80.50, 90],
    J9:  [38.00, 65.50, 0],
    J7:  [52.10, 74.50, 90],  // rot=90 -> mouth points RIGHT (+x_board) toward P4-ENC-BOT!

    // Bottom center gap between J5 (x=5.1..18.8) and J6 (x=31.1..44.8): J11 7-pin JST-SH for v2 HTTM buttons (mouth DOWN +y_board, rot=0)
    J11: [25.00, 90.50, 0],
  },
  overhang: {
    J12: 0.4,
    J7:  0.4,
    J11: 0.4,
  },
};

writeFileSync(join(DIR, "placement.json"), JSON.stringify(placement, null, 2));
console.log("Wrote p4_ctrl_left/placement.json");
