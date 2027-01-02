// Power copper & netclass generator for P4-WAVESHARE-HAT (53.0 x 24.0 mm, 2-layer 1 oz)
// Board outline sits at page (100, 80) -> (153, 104).
// High-current 5V path (1.5A cont / 2.2A peak):
//   J3.1 (+5V_EXT) at board (4.2, 4.5) -> D1.2 (+5V_EXT) at board (4.3, 12.2)
//   D1.1 (+5V_HAT) at board (10.1, 12.2) -> J1.2 (2.37, 17.06) & J1.4 (4.91, 17.06)
import { mkdirSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const DIR = dirname(fileURLToPath(import.meta.url));
const PRO = join(DIR, "p4_waveshare_hat.kicad_pro");
mkdirSync(join(DIR, "build", "calls"), { recursive: true });

// Helper: board-frame (bx, by) -> KiCad page coordinates (100 + bx, 80 + by)
const pt = (bx, by) => ({ x: +(100 + bx).toFixed(3), y: +(80 + by).toFixed(3) });

const calls = [
  { name: "open_project", arguments: { filename: PRO } },
  {
    name: "create_netclass",
    arguments: {
      name: "Power5V",
      traceWidth: 1.5,
      clearance: 0.2,
      viaDiameter: 0.8,
      viaDrill: 0.4,
      nets: ["/+5V_EXT", "/+5V_HAT"],
    },
  },
  {
    name: "create_netclass",
    arguments: {
      name: "Power3V3",
      traceWidth: 0.5,
      clearance: 0.2,
      viaDiameter: 0.7,
      viaDrill: 0.35,
      nets: ["/+3V3"],
    },
  },
  // Dedicated F.Cu solid pour for +5V_EXT (J3.1 -> D1.2, left edge)
  {
    name: "add_copper_pour",
    arguments: {
      layer: "F.Cu",
      net: "/+5V_EXT",
      clearance: 0.25,
      minWidth: 0.25,
      priority: 2,
      padConnection: "solid",
      outline: [pt(1.5, 2.5), pt(5.5, 2.5), pt(6.2, 14.5), pt(1.5, 14.5)],
    },
  },
  // Dedicated F.Cu solid pour for +5V_HAT (D1.1 -> J1.2 & J1.4)
  {
    name: "add_copper_pour",
    arguments: {
      layer: "F.Cu",
      net: "/+5V_HAT",
      clearance: 0.25,
      minWidth: 0.25,
      priority: 2,
      padConnection: "solid",
      outline: [pt(1.2, 15.2), pt(12.2, 10.2), pt(12.2, 14.2), pt(6.3, 18.2), pt(1.2, 18.2)],
    },
  },
  // Full-board GND pours on both layers (priority 0)
  {
    name: "add_copper_pour",
    arguments: { layer: "F.Cu", net: "/GND", clearance: 0.25, minWidth: 0.25, priority: 0, padConnection: "thermal" },
  },
  {
    name: "add_copper_pour",
    arguments: { layer: "B.Cu", net: "/GND", clearance: 0.25, minWidth: 0.25, priority: 0, padConnection: "thermal" },
  },
  { name: "save_project", arguments: {} },
];

writeFileSync(join(DIR, "build", "calls", "60_copper.json"), JSON.stringify(calls, null, 2));
console.log("Wrote p4_waveshare_hat/build/calls/60_copper.json");
