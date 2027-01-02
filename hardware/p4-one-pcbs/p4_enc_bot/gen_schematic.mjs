// Schematic generator for P4-ENC-BOT (Under-Display 4x Round-PCB EC11 Backplane -> 14-pin 1.0mm Type-A FFC)
// Outputs: build/calls/10_schematic.json (MCP batch) and build/design.json (golden netlist for verify_netlist.mjs)
import { mkdirSync, writeFileSync, rmSync, existsSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const DIR = dirname(fileURLToPath(import.meta.url));
const PROJ_NAME = "p4_enc_bot";
const SCH = join(DIR, `${PROJ_NAME}.kicad_sch`);
const PRO = join(DIR, `${PROJ_NAME}.kicad_pro`);
const PCB = join(DIR, `${PROJ_NAME}.kicad_pcb`);
const CUSTOM_FP_LIB = resolve(DIR, "..", "p4_custom.pretty");

mkdirSync(join(DIR, "build", "calls"), { recursive: true });

// Footprint table (100% DIY hand-solderable, owner decision 2026-12-31)
const FP = {
  ENC_HDR: "Connector_PinSocket_2.54mm:PinSocket_1x05_P2.54mm_Vertical",
  FFC14:   "p4_custom:FFC_1x14-1MP_P1.00mm_Horizontal_HandSolder",
  C0805:   "Capacitor_SMD:C_0805_2012Metric_Pad1.18x1.45mm_HandSolder",
};

// Components
const components = [
  { symbol: "Connector_Generic:Conn_01x05", reference: "J1", value: "ENC1_SOCKET", footprint: FP.ENC_HDR, position: { x: 55,  y: 55 } },
  { symbol: "Connector_Generic:Conn_01x05", reference: "J2", value: "ENC2_SOCKET", footprint: FP.ENC_HDR, position: { x: 55,  y: 90 } },
  { symbol: "Connector_Generic:Conn_01x05", reference: "J3", value: "ENC3_SOCKET", footprint: FP.ENC_HDR, position: { x: 55,  y: 125 } },
  { symbol: "Connector_Generic:Conn_01x05", reference: "J4", value: "ENC4_SOCKET", footprint: FP.ENC_HDR, position: { x: 55,  y: 160 } },
  { symbol: "Connector_Generic_MountingPin:Conn_01x14_MountingPin", reference: "J5", value: "J_BOT_FFC14", footprint: FP.FFC14, position: { x: 165, y: 100 } },
  { symbol: "Device:C", reference: "C1", value: "100nF", footprint: FP.C0805, position: { x: 225, y: 80 } },
  { symbol: "power:PWR_FLAG", reference: "#FLG01", value: "PWR_FLAG", position: { x: 225, y: 50 } },
  { symbol: "power:PWR_FLAG", reference: "#FLG02", value: "PWR_FLAG", position: { x: 225, y: 115 } },
];

// Pin connections:
// Physical round-PCB EC11 module (EC11+STEP_with_pcb.step), viewed from rear (+Z -> -Z) with 5-pin header at 6 o'clock:
// Left -> Right = 1:5V(+3V3), 2:KEY, 3:S2, 4:S1, 5:GND (owner measured 2026-12-31)
const connections = {
  J1: { "1": "+3V3", "2": "ENC1_KEY", "3": "ENC1_S2", "4": "ENC1_S1", "5": "GND" },
  J2: { "1": "+3V3", "2": "ENC2_KEY", "3": "ENC2_S2", "4": "ENC2_S1", "5": "GND" },
  J3: { "1": "+3V3", "2": "ENC3_KEY", "3": "ENC3_S2", "4": "ENC3_S1", "5": "GND" },
  J4: { "1": "+3V3", "2": "ENC4_KEY", "3": "ENC4_S2", "4": "ENC4_S1", "5": "GND" },
  J5: {
    "1": "+3V3",
    "2": "ENC1_S1",  "3": "ENC1_S2",  "4": "ENC1_KEY",
    "5": "ENC2_S1",  "6": "ENC2_S2",  "7": "ENC2_KEY",
    "8": "ENC3_S1",  "9": "ENC3_S2",  "10": "ENC3_KEY",
    "11": "ENC4_S1", "12": "ENC4_S2", "13": "ENC4_KEY",
    "14": "GND",
    "MP": "GND",
  },
  C1: { "1": "+3V3", "2": "GND" },
  "#FLG01": { "1": "+3V3" },
  "#FLG02": { "1": "GND" },
};

// BOM metadata properties
const props = {
  J1: { MPN: "PPTC051LFBN-RC", Manufacturer: "Sullins", Description: "1x05 2.54mm Female Header Socket (8.5mm height) for Round-PCB EC11" },
  J2: { MPN: "PPTC051LFBN-RC", Manufacturer: "Sullins", Description: "1x05 2.54mm Female Header Socket (8.5mm height) for Round-PCB EC11" },
  J3: { MPN: "PPTC051LFBN-RC", Manufacturer: "Sullins", Description: "1x05 2.54mm Female Header Socket (8.5mm height) for Round-PCB EC11" },
  J4: { MPN: "PPTC051LFBN-RC", Manufacturer: "Sullins", Description: "1x05 2.54mm Female Header Socket (8.5mm height) for Round-PCB EC11" },
  J5: { MPN: "200528-0140",    Manufacturer: "Molex",   Description: "14-Pin 1.00mm Pitch Right-Angle Bottom-Contact FFC/FPC Connector" },
  C1: { MPN: "CL21B104KBCNNNC", Manufacturer: "Samsung", Description: "100nF 50V X7R 0805 MLCC" },
};

// Build design.json netlist map
const nets = {};
for (const [ref, pmap] of Object.entries(connections)) {
  for (const [pin, net] of Object.entries(pmap)) {
    (nets[net] ||= []).push(`${ref}.${pin}`);
  }
}
writeFileSync(join(DIR, "build", "design.json"), JSON.stringify({ nets, noConnects: [] }, null, 2));

// Build MCP call sequence (start from fresh schematic skeleton by deleting old .kicad_sch if rebuilding)
if (existsSync(SCH)) rmSync(SCH);

const calls = [
  { name: "create_project", arguments: { path: DIR, name: PROJ_NAME, paper: "A4" } },
  { name: "register_footprint_library", arguments: { libraryPath: CUSTOM_FP_LIB, libraryName: "p4_custom", scope: "project", projectPath: PRO } },
  { name: "batch_add_components", arguments: { schematicPath: SCH, components } },
  { name: "batch_connect", arguments: { schematicPath: SCH, connections, labelType: "label", wireStub: 2.54 } },
  ...Object.entries(props).map(([reference, properties]) => ({
    name: "edit_schematic_component",
    arguments: { schematicPath: SCH, reference, properties },
  })),
  { name: "autoplace_schematic_fields", arguments: { schematicPath: SCH } },
  { name: "add_schematic_text", arguments: { schematicPath: SCH, text: "P4-ENC-BOT: Under-Display 4x Round-PCB EC11 Backplane (120 x 16 mm)", position: [30, 22], fontSize: 2.5, bold: true } },
  { name: "add_schematic_text", arguments: { schematicPath: SCH, text: "Socket Pinout (Rear View, 6 o'clock): 1=+3V3(5V) | 2=KEY | 3=S2 | 4=S1 | 5=GND", position: [30, 28], fontSize: 1.5 } },
  { name: "save_project", arguments: {} },
];

writeFileSync(join(DIR, "build", "calls", "10_schematic.json"), JSON.stringify(calls, null, 2));

// Board initialization calls (30_board.json): 116.0 x 16.0 mm rounded rectangle (R=2.5 mm) at page (90, 90) -> center (148, 98)
const boardCalls = [
  { name: "open_project", arguments: { filename: PRO } },
  { name: "create_board_from_schematic", arguments: { schematicPath: SCH, boardPath: PCB, overwrite: true } },
  {
    name: "add_board_outline",
    arguments: {
      shape: "rounded_rectangle",
      params: { x: 90, y: 90, width: 120.0, height: 16.0, cornerRadius: 2.5, unit: "mm" },
    },
  },
  {
    name: "set_design_rules",
    arguments: {
      clearance: 0.2,
      trackWidth: 0.25,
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
console.log("Wrote p4_enc_bot calls/10_schematic.json, calls/30_board.json, and build/design.json");
