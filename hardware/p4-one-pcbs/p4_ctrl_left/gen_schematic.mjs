// Schematic generator for P4-CTRL-LEFT (57.0 x 94.0 mm Left 6x EC11 Backplane + Dual MCP23017 0x20/0x21 Hub)
// 100% compatible with existing sdk/layer1 MCP23017 pinout (docs/docs/hardware/wiring-p4-one.md §5):
//   - U1 (MCP23017 @ 0x20): PA0..PA7 = ENC1..4 S1/S2; PB0..PB7 = ENC5..8 S1/S2
//   - U2 (MCP23017 @ 0x21): PA0..PA3 = ENC9..10 S1/S2; PA4..PA7 = ENC1..4 KEY; PB0..PB5 = ENC5..10 KEY
//   - J1..J6: 6x 1x05 2.54mm female sockets on B.Cu plugging straight onto ENC5..10 round-PCB modules
//   - J7 (J_BOT_FFC14): Type-A 14p 1.0mm FFC from P4-ENC-BOT (mirrored 14..1 for flat untwisted Type-A ribbon)
//   - J12 (J_HAT_FFC14): Type-A 14p 1.0mm FFC to P4-WAVESHARE-HAT
//   - J8, J9: 3-pin JST-PH headers for existing 92mm fader modules + J10: 1x04 B2B mezzanine socket for P4-FADER-DUAL
//   - J11: 7-pin JST-SH header for v2 5x HTTM touch buttons
import { mkdirSync, writeFileSync, rmSync, existsSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const DIR = dirname(fileURLToPath(import.meta.url));
const PROJ_NAME = "p4_ctrl_left";
const SCH = join(DIR, `${PROJ_NAME}.kicad_sch`);
const PRO = join(DIR, `${PROJ_NAME}.kicad_pro`);
const PCB = join(DIR, `${PROJ_NAME}.kicad_pcb`);
const CUSTOM_FP_LIB = resolve(DIR, "..", "p4_custom.pretty");

mkdirSync(join(DIR, "build", "calls"), { recursive: true });

const FP = {
  MCP_SO:  "Package_SO:SOIC-28W_7.5x17.9mm_P1.27mm",
  ENC_HDR: "Connector_PinSocket_2.54mm:PinSocket_1x05_P2.54mm_Vertical",
  B2B_SKT: "Connector_PinSocket_2.54mm:PinSocket_1x04_P2.54mm_Vertical",
  FFC14:   "p4_custom:FFC_1x14-1MP_P1.00mm_Horizontal_HandSolder",
  JST_PH3: "Connector_JST:JST_PH_B3B-PH-K_1x03_P2.00mm_Vertical",
  JST_SH7: "Connector_JST:JST_SH_SM07B-SRSS-TB_1x07-1MP_P1.00mm_Horizontal",
  R0805:   "Resistor_SMD:R_0805_2012Metric_Pad1.20x1.40mm_HandSolder",
  C0805:   "Capacitor_SMD:C_0805_2012Metric_Pad1.18x1.45mm_HandSolder",
};

const components = [
  // 6x EC11 sockets (ENC5..ENC10)
  { symbol: "Connector_Generic:Conn_01x05", reference: "J1", value: "ENC5_SOCKET",  footprint: FP.ENC_HDR, position: { x: 45, y: 50 } },
  { symbol: "Connector_Generic:Conn_01x05", reference: "J2", value: "ENC6_SOCKET",  footprint: FP.ENC_HDR, position: { x: 45, y: 80 } },
  { symbol: "Connector_Generic:Conn_01x05", reference: "J3", value: "ENC7_SOCKET",  footprint: FP.ENC_HDR, position: { x: 45, y: 110 } },
  { symbol: "Connector_Generic:Conn_01x05", reference: "J4", value: "ENC8_SOCKET",  footprint: FP.ENC_HDR, position: { x: 45, y: 140 } },
  { symbol: "Connector_Generic:Conn_01x05", reference: "J5", value: "ENC9_SOCKET",  footprint: FP.ENC_HDR, position: { x: 45, y: 170 } },
  { symbol: "Connector_Generic:Conn_01x05", reference: "J6", value: "ENC10_SOCKET", footprint: FP.ENC_HDR, position: { x: 45, y: 200 } },

  // Dual MCP23017-E/SO I2C expanders
  { symbol: "Interface_Expansion:MCP23017_SO", reference: "U1", value: "MCP23017_0x20", footprint: FP.MCP_SO, position: { x: 145, y: 85 } },
  { symbol: "Interface_Expansion:MCP23017_SO", reference: "U2", value: "MCP23017_0x21", footprint: FP.MCP_SO, position: { x: 145, y: 185 } },

  // Inter-board FFC, Fader & HTTM connectors
  { symbol: "Connector_Generic_MountingPin:Conn_01x14_MountingPin", reference: "J7",  value: "J_BOT_FFC14", footprint: FP.FFC14,   position: { x: 240, y: 75 } },
  { symbol: "Connector_Generic_MountingPin:Conn_01x14_MountingPin", reference: "J12", value: "J_HAT_FFC14", footprint: FP.FFC14,   position: { x: 240, y: 165 } },
  { symbol: "Connector_Generic:Conn_01x03", reference: "J8",  value: "J_FAD1_JST", footprint: FP.JST_PH3, position: { x: 315, y: 55 } },
  { symbol: "Connector_Generic:Conn_01x03", reference: "J9",  value: "J_FAD2_JST", footprint: FP.JST_PH3, position: { x: 315, y: 85 } },
  { symbol: "Connector_Generic:Conn_01x04", reference: "J10", value: "J_FAD_B2B",  footprint: FP.B2B_SKT, position: { x: 315, y: 120 } },
  { symbol: "Connector_Generic_MountingPin:Conn_01x07_MountingPin", reference: "J11", value: "J_HTTM_V2", footprint: FP.JST_SH7, position: { x: 315, y: 165 } },

  // Pull-up & decoupling passives (0805 HandSolder)
  { symbol: "Device:R", reference: "R1", value: "10k",  footprint: FP.R0805, position: { x: 370, y: 55 } },
  { symbol: "Device:R", reference: "R2", value: "10k",  footprint: FP.R0805, position: { x: 370, y: 80 } },
  { symbol: "Device:R", reference: "R3", value: "10k",  footprint: FP.R0805, position: { x: 370, y: 105 } },
  { symbol: "Device:R", reference: "R4", value: "10k",  footprint: FP.R0805, position: { x: 370, y: 130 } },
  { symbol: "Device:C", reference: "C1", value: "100nF",footprint: FP.C0805, position: { x: 370, y: 160 } },
  { symbol: "Device:C", reference: "C2", value: "100nF",footprint: FP.C0805, position: { x: 370, y: 185 } },
  { symbol: "Device:C", reference: "C3", value: "10uF", footprint: FP.C0805, position: { x: 370, y: 210 } },
  { symbol: "power:PWR_FLAG", reference: "#FLG01", value: "PWR_FLAG", position: { x: 370, y: 35 } },
  { symbol: "power:PWR_FLAG", reference: "#FLG02", value: "PWR_FLAG", position: { x: 395, y: 35 } },
];

const connections = {
  // 6x Round-PCB EC11 sockets (Rear view 6 o'clock: 1=+3V3, 2=KEY, 3=S2, 4=S1, 5=GND)
  J1: { "1": "+3V3", "2": "ENC5_KEY",  "3": "ENC5_S2",  "4": "ENC5_S1",  "5": "GND" },
  J2: { "1": "+3V3", "2": "ENC6_KEY",  "3": "ENC6_S2",  "4": "ENC6_S1",  "5": "GND" },
  J3: { "1": "+3V3", "2": "ENC7_KEY",  "3": "ENC7_S2",  "4": "ENC7_S1",  "5": "GND" },
  J4: { "1": "+3V3", "2": "ENC8_KEY",  "3": "ENC8_S2",  "4": "ENC8_S1",  "5": "GND" },
  J5: { "1": "+3V3", "2": "ENC9_KEY",  "3": "ENC9_S2",  "4": "ENC9_S1",  "5": "GND" },
  J6: { "1": "+3V3", "2": "ENC10_KEY", "3": "ENC10_S2", "4": "ENC10_S1", "5": "GND" },

  // U1: MCP23017 #1 @ 0x20 (A2=0, A1=0, A0=0)
  U1: {
    "21": "ENC1_S1", "22": "ENC1_S2",
    "23": "ENC2_S1", "24": "ENC2_S2",
    "25": "ENC3_S1", "26": "ENC3_S2",
    "27": "ENC4_S1", "28": "ENC4_S2",
    "1":  "ENC5_S1", "2":  "ENC5_S2",
    "3":  "ENC6_S1", "4":  "ENC6_S2",
    "5":  "ENC7_S1", "6":  "ENC7_S2",
    "7":  "ENC8_S1", "8":  "ENC8_S2",
    "9":  "+3V3",    "10": "GND",
    "12": "I2C_SCL", "13": "I2C_SDA",
    "15": "GND",     "16": "GND",     "17": "GND",
    "18": "MCP1_RST",
    "20": "INT_MCP1",
  },

  // U2: MCP23017 #2 @ 0x21 (A2=0, A1=0, A0=1)
  U2: {
    "21": "ENC9_S1",  "22": "ENC9_S2",
    "23": "ENC10_S1", "24": "ENC10_S2",
    "25": "ENC1_KEY", "26": "ENC2_KEY",
    "27": "ENC3_KEY", "28": "ENC4_KEY",
    "1":  "ENC5_KEY", "2":  "ENC6_KEY",
    "3":  "ENC7_KEY", "4":  "ENC8_KEY",
    "5":  "ENC9_KEY", "6":  "ENC10_KEY",
    "9":  "+3V3",     "10": "GND",
    "12": "I2C_SCL",  "13": "I2C_SDA",
    "15": "+3V3",     "16": "GND",    "17": "GND",
    "18": "MCP2_RST",
    "20": "INT_MCP2",
  },

  // J7: Type-A FFC from P4-ENC-BOT (mirrored 14..1 relative to P4-ENC-BOT J5 1..14)
  J7: {
    "14": "+3V3",
    "13": "ENC1_S1",  "12": "ENC1_S2",  "11": "ENC1_KEY",
    "10": "ENC2_S1",  "9":  "ENC2_S2",  "8":  "ENC2_KEY",
    "7":  "ENC3_S1",  "6":  "ENC3_S2",  "5":  "ENC3_KEY",
    "4":  "ENC4_S1",  "3":  "ENC4_S2",  "2":  "ENC4_KEY",
    "1":  "GND",
    "MP": "GND",
  },

  // J12: Type-A FFC to P4-WAVESHARE-HAT (1..14 mirrors P4-WAVESHARE-HAT J2 14..1)
  J12: {
    "1":  "+3V3",
    "2":  "GND",
    "3":  "I2C_SDA",
    "4":  "I2C_SCL",
    "5":  "GND",
    "6":  "FADER1_WIPER",
    "7":  "FADER2_WIPER",
    "8":  "HTTM_SHIFT",
    "9":  "HTTM_MUTE",
    "10": "HTTM_REC",
    "11": "HTTM_PAUSE",
    "12": "HTTM_PLAY",
    "13": "INT_MCP2",
    "14": "INT_MCP1",
    "MP": "GND",
  },

  // Dual-mode Fader inputs (J8/J9 3-pin JST-PH for existing 92mm modules + J10 1x4 B2B mezzanine for P4-FADER-DUAL)
  J8:  { "1": "+3V3", "2": "FADER1_WIPER", "3": "GND" },
  J9:  { "1": "+3V3", "2": "FADER2_WIPER", "3": "GND" },
  J10: { "1": "+3V3", "2": "FADER1_WIPER", "3": "FADER2_WIPER", "4": "GND" },

  // v2 5x HTTM Capacitive Touch Buttons header
  J11: {
    "1": "+3V3",
    "2": "GND",
    "3": "HTTM_PLAY",
    "4": "HTTM_PAUSE",
    "5": "HTTM_REC",
    "6": "HTTM_MUTE",
    "7": "HTTM_SHIFT",
    "MP": "GND",
  },

  // Passives
  R1: { "1": "+3V3", "2": "MCP1_RST" },
  R2: { "1": "+3V3", "2": "MCP2_RST" },
  R3: { "1": "+3V3", "2": "INT_MCP1" },
  R4: { "1": "+3V3", "2": "INT_MCP2" },
  C1: { "1": "+3V3", "2": "GND" },
  C2: { "1": "+3V3", "2": "GND" },
  C3: { "1": "+3V3", "2": "GND" },
  "#FLG01": { "1": "+3V3" },
  "#FLG02": { "1": "GND" },
};

const noConnects = [
  { componentRef: "U1", pinName: "11" },
  { componentRef: "U1", pinName: "14" },
  { componentRef: "U1", pinName: "19" },
  { componentRef: "U2", pinName: "7" },
  { componentRef: "U2", pinName: "8" },
  { componentRef: "U2", pinName: "11" },
  { componentRef: "U2", pinName: "14" },
  { componentRef: "U2", pinName: "19" },
];

const props = {
  U1:  { MPN: "MCP23017-E/SO",    Manufacturer: "Microchip", Description: "16-Bit I2C GPIO Expander SOIC-28W (0x20: ENC1..8 Quadrature)" },
  U2:  { MPN: "MCP23017-E/SO",    Manufacturer: "Microchip", Description: "16-Bit I2C GPIO Expander SOIC-28W (0x21: ENC9..10 Quadrature + ENC1..10 Switches)" },
  J1:  { MPN: "PPTC051LFBN-RC",   Manufacturer: "Sullins",   Description: "1x05 2.54mm Female Header Socket (ENC5)" },
  J2:  { MPN: "PPTC051LFBN-RC",   Manufacturer: "Sullins",   Description: "1x05 2.54mm Female Header Socket (ENC6)" },
  J3:  { MPN: "PPTC051LFBN-RC",   Manufacturer: "Sullins",   Description: "1x05 2.54mm Female Header Socket (ENC7)" },
  J4:  { MPN: "PPTC051LFBN-RC",   Manufacturer: "Sullins",   Description: "1x05 2.54mm Female Header Socket (ENC8)" },
  J5:  { MPN: "PPTC051LFBN-RC",   Manufacturer: "Sullins",   Description: "1x05 2.54mm Female Header Socket (ENC9)" },
  J6:  { MPN: "PPTC051LFBN-RC",   Manufacturer: "Sullins",   Description: "1x05 2.54mm Female Header Socket (ENC10)" },
  J7:  { MPN: "200528-0140",      Manufacturer: "Molex",     Description: "14-Pin 1.00mm Right-Angle Bottom-Contact FFC Connector (from P4-ENC-BOT)" },
  J12: { MPN: "200528-0140",      Manufacturer: "Molex",     Description: "14-Pin 1.00mm Right-Angle Bottom-Contact FFC Connector (to P4-WAVESHARE-HAT)" },
  J8:  { MPN: "B3B-PH-K-S",       Manufacturer: "JST",       Description: "3-Pin JST-PH 2.00mm Vertical Header (Fader 1 Module)" },
  J9:  { MPN: "B3B-PH-K-S",       Manufacturer: "JST",       Description: "3-Pin JST-PH 2.00mm Vertical Header (Fader 2 Module)" },
  J10: { MPN: "PPTC041LFBN-RC",   Manufacturer: "Sullins",   Description: "1x04 2.54mm Female Mezzanine Socket (mates with P4-FADER-DUAL J3)" },
  J11: { MPN: "SM07B-SRSS-TB",    Manufacturer: "JST",       Description: "7-Pin JST-SH 1.00mm Horizontal Header (v2 5x HTTM Touch Buttons)" },
  R1:  { MPN: "RC0805FR-0710KL",  Manufacturer: "Yageo",     Description: "10k 1% 0805 Resistor" },
  R2:  { MPN: "RC0805FR-0710KL",  Manufacturer: "Yageo",     Description: "10k 1% 0805 Resistor" },
  R3:  { MPN: "RC0805FR-0710KL",  Manufacturer: "Yageo",     Description: "10k 1% 0805 Resistor" },
  R4:  { MPN: "RC0805FR-0710KL",  Manufacturer: "Yageo",     Description: "10k 1% 0805 Resistor" },
  C1:  { MPN: "CL21B104KBCNNNC",  Manufacturer: "Samsung",   Description: "100nF 50V X7R 0805 MLCC" },
  C2:  { MPN: "CL21B104KBCNNNC",  Manufacturer: "Samsung",   Description: "100nF 50V X7R 0805 MLCC" },
  C3:  { MPN: "CL21A106KAYNNNE",  Manufacturer: "Samsung",   Description: "10uF 25V X5R 0805 MLCC" },
};

const nets = {};
for (const [ref, pmap] of Object.entries(connections)) {
  for (const [pin, net] of Object.entries(pmap)) {
    (nets[net] ||= []).push(`${ref}.${pin}`);
  }
}
writeFileSync(join(DIR, "build", "design.json"), JSON.stringify({ nets, noConnects }, null, 2));

if (existsSync(SCH)) rmSync(SCH);

// Split batch_connect into chunks of <= 8 components per call for crisp fast progress
const connEntries = Object.entries(connections);
const connectCalls = [];
for (let i = 0; i < connEntries.length; i += 8) {
  connectCalls.push({
    name: "batch_connect",
    arguments: {
      schematicPath: SCH,
      connections: Object.fromEntries(connEntries.slice(i, i + 8)),
      labelType: "label",
      wireStub: 2.54,
    },
  });
}

const calls = [
  { name: "create_project", arguments: { path: DIR, name: PROJ_NAME, paper: "A2" } },
  { name: "register_footprint_library", arguments: { libraryPath: CUSTOM_FP_LIB, libraryName: "p4_custom", scope: "project", projectPath: PRO } },
  { name: "batch_add_components", arguments: { schematicPath: SCH, components } },
  ...connectCalls,
  { name: "batch_add_no_connects", arguments: { schematicPath: SCH, pins: noConnects } },
  ...Object.entries(props).map(([reference, properties]) => ({
    name: "edit_schematic_component",
    arguments: { schematicPath: SCH, reference, properties },
  })),
  { name: "autoplace_schematic_fields", arguments: { schematicPath: SCH } },
  { name: "add_schematic_text", arguments: { schematicPath: SCH, text: "P4-CTRL-LEFT: Left 6x EC11 Backplane + Dual MCP23017 Hub (57 x 94 mm)", position: [30, 22], fontSize: 3.0, bold: true } },
  { name: "add_schematic_text", arguments: { schematicPath: SCH, text: "U1=0x20 (ENC1..8 A/B) | U2=0x21 (ENC9..10 A/B + ENC1..10 KEY) | Type-A 14p FFCs to ENC-BOT & WAVESHARE-HAT", position: [30, 30], fontSize: 1.8 } },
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
      params: { x: 100, y: 60, width: 57.0, height: 94.0, cornerRadius: 3.0, unit: "mm" },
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
console.log("Wrote p4_ctrl_left calls/10_schematic.json, calls/30_board.json, and build/design.json");
