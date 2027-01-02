// Schematic generator for P4-FADER-DUAL (Dual-Mode Z=10.0mm Fader Carrier: Bare THT Slide Pots + 2x JST-PH + 1x4 B2B Mezzanine)
// Board size: 49.5 x 90.5 mm (R=3.0 mm), mounts onto the 8 existing FrontBezel_Left M2.5 fader standoffs.
import { mkdirSync, writeFileSync, rmSync, existsSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const DIR = dirname(fileURLToPath(import.meta.url));
const PROJ_NAME = "p4_fader_dual";
const SCH = join(DIR, `${PROJ_NAME}.kicad_sch`);
const PRO = join(DIR, `${PROJ_NAME}.kicad_pro`);
const PCB = join(DIR, `${PROJ_NAME}.kicad_pcb`);

mkdirSync(join(DIR, "build", "calls"), { recursive: true });

const FP = {
  SLIDE_POT: "Potentiometer_THT:Potentiometer_Bourns_PTA6043_Single_Slide",
  JST_PH3:   "Connector_JST:JST_PH_B3B-PH-K_1x03_P2.00mm_Vertical",
  B2B_HDR4:  "Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical",
  C0805:     "Capacitor_SMD:C_0805_2012Metric_Pad1.18x1.45mm_HandSolder",
  MH_M25:    "MountingHole:MountingHole_2.7mm_M2.5",
};

const components = [
  { symbol: "Device:R_Potentiometer_MountingPin", reference: "RV1", value: "10k_Linear", footprint: FP.SLIDE_POT, position: { x: 55, y: 65 } },
  { symbol: "Device:R_Potentiometer_MountingPin", reference: "RV2", value: "10k_Linear", footprint: FP.SLIDE_POT, position: { x: 55, y: 120 } },
  { symbol: "Connector_Generic:Conn_01x03", reference: "J1", value: "J_FAD1_JST", footprint: FP.JST_PH3, position: { x: 135, y: 60 } },
  { symbol: "Connector_Generic:Conn_01x03", reference: "J2", value: "J_FAD2_JST", footprint: FP.JST_PH3, position: { x: 135, y: 95 } },
  { symbol: "Connector_Generic:Conn_01x04", reference: "J3", value: "J_FAD_B2B",  footprint: FP.B2B_HDR4, position: { x: 135, y: 135 } },
  { symbol: "Device:C", reference: "C1", value: "100nF", footprint: FP.C0805, position: { x: 205, y: 75 } },
  { symbol: "Device:C", reference: "C2", value: "100nF", footprint: FP.C0805, position: { x: 205, y: 115 } },
  ...Array.from({ length: 8 }, (_, i) => ({
    symbol: "Mechanical:MountingHole",
    reference: `H${i + 1}`,
    value: "M2.5",
    footprint: FP.MH_M25,
    position: { x: 245, y: 45 + i * 14 },
  })),
  { symbol: "power:PWR_FLAG", reference: "#FLG01", value: "PWR_FLAG", position: { x: 205, y: 45 } },
  { symbol: "power:PWR_FLAG", reference: "#FLG02", value: "PWR_FLAG", position: { x: 205, y: 150 } },
];

// Bourns PTA6043: Pin 1 = 0% (bottom -> GND), Pin 2 = Wiper, Pin 3 = 100% (top -> +3V3), MP = Metal body shield (GND)
const connections = {
  RV1: { "1": "GND", "2": "FADER1_WIPER", "3": "+3V3", "MP": "GND" },
  RV2: { "1": "GND", "2": "FADER2_WIPER", "3": "+3V3", "MP": "GND" },
  J1:  { "1": "+3V3", "2": "FADER1_WIPER", "3": "GND" },
  J2:  { "1": "+3V3", "2": "FADER2_WIPER", "3": "GND" },
  J3:  { "1": "+3V3", "2": "FADER1_WIPER", "3": "FADER2_WIPER", "4": "GND" },
  C1:  { "1": "+3V3", "2": "GND" },
  C2:  { "1": "+3V3", "2": "GND" },
  "#FLG01": { "1": "+3V3" },
  "#FLG02": { "1": "GND" },
};

const props = {
  RV1: { MPN: "PTA6043-2015CPB103", Manufacturer: "Bourns", Description: "60mm Travel 10k Linear Slide Potentiometer (75mm body)" },
  RV2: { MPN: "PTA6043-2015CPB103", Manufacturer: "Bourns", Description: "60mm Travel 10k Linear Slide Potentiometer (75mm body)" },
  J1:  { MPN: "B3B-PH-K-S",         Manufacturer: "JST",    Description: "3-Pin JST-PH 2.00mm Vertical Header (Fader 1 I/O)" },
  J2:  { MPN: "B3B-PH-K-S",         Manufacturer: "JST",    Description: "3-Pin JST-PH 2.00mm Vertical Header (Fader 2 I/O)" },
  J3:  { MPN: "PREC004SAAN-RC",     Manufacturer: "Sullins",Description: "1x04 2.54mm Vertical Male Pin Header (8.5mm B2B Mezzanine to P4-CTRL-LEFT)" },
  C1:  { MPN: "CL21B104KBCNNNC",    Manufacturer: "Samsung",Description: "100nF 50V X7R 0805 MLCC" },
  C2:  { MPN: "CL21B104KBCNNNC",    Manufacturer: "Samsung",Description: "100nF 50V X7R 0805 MLCC" },
};

const nets = {};
for (const [ref, pmap] of Object.entries(connections)) {
  for (const [pin, net] of Object.entries(pmap)) {
    (nets[net] ||= []).push(`${ref}.${pin}`);
  }
}
writeFileSync(join(DIR, "build", "design.json"), JSON.stringify({ nets, noConnects: [] }, null, 2));

if (existsSync(SCH)) rmSync(SCH);

const calls = [
  { name: "create_project", arguments: { path: DIR, name: PROJ_NAME, paper: "A4" } },
  { name: "batch_add_components", arguments: { schematicPath: SCH, components } },
  { name: "batch_connect", arguments: { schematicPath: SCH, connections, labelType: "label", wireStub: 2.54 } },
  ...Object.entries(props).map(([reference, properties]) => ({
    name: "edit_schematic_component",
    arguments: { schematicPath: SCH, reference, properties },
  })),
  { name: "autoplace_schematic_fields", arguments: { schematicPath: SCH } },
  { name: "add_schematic_text", arguments: { schematicPath: SCH, text: "P4-FADER-DUAL: Z=10.0mm Dual-Mode Fader Carrier (49.5 x 90.5 mm)", position: [25, 20], fontSize: 2.5, bold: true } },
  { name: "add_schematic_text", arguments: { schematicPath: SCH, text: "Supports Bare THT Bourns PTA6043 Slide Pots AND/OR 3-Pin JST-PH + 1x4 B2B Mezzanine", position: [25, 26], fontSize: 1.5 } },
  { name: "save_project", arguments: {} },
];
writeFileSync(join(DIR, "build", "calls", "10_schematic.json"), JSON.stringify(calls, null, 2));

const boardCalls = [
  { name: "open_project", arguments: { filename: PRO } },
  { name: "create_board_from_schematic", arguments: { schematicPath: SCH, boardPath: PCB, overwrite: true } },
  {
    name: "add_board_outline",
    arguments: {
      shape: "rounded_rectangle",
      params: { x: 100, y: 60, width: 49.5, height: 90.5, cornerRadius: 3.0, unit: "mm" },
    },
  },
  {
    name: "set_design_rules",
    arguments: {
      clearance: 0.2,
      trackWidth: 0.3,
      minTrackWidth: 0.2,
      viaDiameter: 0.7,
      viaDrill: 0.35,
      minViaDiameter: 0.6,
      minViaDrill: 0.3,
    },
  },
  { name: "save_project", arguments: {} },
];
writeFileSync(join(DIR, "build", "calls", "30_board.json"), JSON.stringify(boardCalls, null, 2));
console.log("Wrote p4_fader_dual calls/10_schematic.json, calls/30_board.json, and build/design.json");
