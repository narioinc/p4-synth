// Power copper & netclass generator for P4-ENC-BOT (120.0 x 16.0 mm, 2-layer 1 oz)
// Note: board net names carry the "/" root sheet prefix ("/GND", "/+3V3").
import { mkdirSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const DIR = dirname(fileURLToPath(import.meta.url));
const PRO = join(DIR, "p4_enc_bot.kicad_pro");
mkdirSync(join(DIR, "build", "calls"), { recursive: true });

const calls = [
  { name: "open_project", arguments: { filename: PRO } },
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
console.log("Wrote p4_enc_bot/build/calls/60_copper.json");
