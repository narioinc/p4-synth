// Placement generator for P4-POWER-BMS (58.0 x 36.0 mm, board frame: top-left=(0,0), +x right, +y down)
// Clean DIY hand-solderable spacing (0 courtyard overlaps, >= 2 mm clearances between power blocks):
import { writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const DIR = dirname(fileURLToPath(import.meta.url));

const placement = {
  parts: {
    // Left edge: USB-C 6P (rot=270 -> mouth facing OUT left edge, pins facing right into board!)
    J1:  [4.50, 18.00, 270],
    R1:  [10.50, 11.50, 0],
    R2:  [10.50, 24.50, 0],
    C1:  [11.00, 18.00, 90],

    // Top-left/center: TP4056 1A Charger + status LEDs + 0.05R Shunt + LiPo JST-PH
    D2:  [11.00, 3.50, 0],
    R4:  [11.00, 7.00, 0],
    D3:  [17.50, 3.50, 0],
    R5:  [17.50, 7.00, 0],
    U1:  [19.00, 14.00, 0],
    R3:  [14.50, 19.50, 0],
    J2:  [26.00, 5.00, 180],
    R11: [27.00, 13.50, 0],

    // Bottom-center: Hardware Load-Sharing (D1 SS54 + Q1 AO3401A + R6 100k) + Main Switch J5 + C2
    D1:  [18.00, 26.00, 180],
    R6:  [11.00, 31.50, 0],
    Q1:  [26.50, 21.50, 0],
    J5:  [21.00, 31.20, 0],
    C2:  [31.50, 31.50, 90],

    // Top-right: INA219 Bidirectional I2C Telemetry + Qwiic J4 + ADC/STAT J6
    R9:  [33.50, 4.00, 0],
    R10: [33.50, 7.50, 0],
    C6:  [38.50, 5.50, 90],
    U3:  [36.50, 13.50, 0],
    C5:  [42.00, 14.50, 90],
    J4:  [46.50, 4.00, 180],
    J6:  [54.50, 8.50, 0],

    // Bottom-right: MT3608 5V 2A Boost + 4.7uH L1 + D4 SS54 + C3/C4 + R7/R8 + J3 (+5V_OUT)
    L1:  [35.50, 22.50, 0],
    U2:  [37.00, 31.00, 0],
    R7:  [43.00, 33.50, 0],
    R8:  [43.00, 29.50, 0],
    D4:  [45.50, 22.50, 180],
    C3:  [52.10, 22.50, 90],
    C4:  [55.60, 22.50, 90],
    J3:  [52.50, 32.00, 180],
  },
  overhang: {
    J1: 1.5,
    J4: 0.4,
  },
};

writeFileSync(join(DIR, "placement.json"), JSON.stringify(placement, null, 2));
console.log("Wrote p4_power_bms/placement.json");
