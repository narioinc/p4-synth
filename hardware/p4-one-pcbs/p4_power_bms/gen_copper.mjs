// Power copper & netclass generator for P4-POWER-BMS (52.0 x 32.0 mm, 2-layer 1 oz)
// High-current power nets (up to 2A): 1.2-1.5 mm traces + solid GND pours on F.Cu & B.Cu.
import { mkdirSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const DIR = dirname(fileURLToPath(import.meta.url));
const PRO = join(DIR, "p4_power_bms.kicad_pro");
mkdirSync(join(DIR, "build", "calls"), { recursive: true });

const calls = [
  { name: "open_project", arguments: { filename: PRO } },
  {
    name: "create_netclass",
    arguments: {
      name: "PowerHigh",
      traceWidth: 0.6,
      clearance: 0.2,
      viaDiameter: 0.8,
      viaDrill: 0.4,
      nets: ["/+5V_USB", "/VBAT_PACK", "/VBAT_SENSE", "/V_SYS", "/V_SYS_SW", "/BOOST_SW", "/+5V_OUT"],
    },
  },
  {
    name: "create_netclass",
    arguments: {
      name: "Power3V3",
      traceWidth: 0.4,
      clearance: 0.2,
      viaDiameter: 0.7,
      viaDrill: 0.35,
      nets: ["/+3V3"],
    },
  },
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
console.log("Wrote p4_power_bms/build/calls/60_copper.json");
