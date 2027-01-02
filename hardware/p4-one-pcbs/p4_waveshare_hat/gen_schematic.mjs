// Schematic generator for P4-WAVESHARE-HAT (53.0 x 24.0 mm Waveshare ESP32-P4-WIFI6-DEV-KIT 40-Pin GPIO HAT)
// Verified against official Waveshare Rev 1.2 40-pin silkscreen (waveshare_inter.jpg & waveshare_size.jpg)
// and owner decisions (2026-12-31):
//   - 100% DIY hand-solderable (0805 passives, D_SMA-SMB_Universal_Handsoldering SS54, wide-pad 1.0mm FFC, THT headers)
//   - 2-pin JST-XH 5V power entry -> SS54 5A Schottky -> Waveshare 5V (Pins 2 & 4)
//   - Fader 1 -> GPIO 21 (Pin 11, ADC1_CH5), Fader 2 -> GPIO 22 (Pin 12, ADC1_CH6) via 1k + 100nF RC ADC filters
//   - HTTM_SHIFT -> GPIO 23 (Pin 7), MUTE -> GPIO 20 (Pin 13), REC -> GPIO 6 (Pin 15), PAUSE -> GPIO 5 (Pin 16), PLAY -> GPIO 4 (Pin 18)
//   - INT_MCP2 -> GPIO 3 (Pin 19), INT_MCP1 -> GPIO 2 (Pin 21)
//   - Shared 400kHz I2C -> SDA = GPIO 7 (Pin 3), SCL = GPIO 8 (Pin 5) + 4-pin Qwiic/Stemma QT header
import { mkdirSync, writeFileSync, rmSync, existsSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const DIR = dirname(fileURLToPath(import.meta.url));
const PROJ_NAME = "p4_waveshare_hat";
const SCH = join(DIR, `${PROJ_NAME}.kicad_sch`);
const PRO = join(DIR, `${PROJ_NAME}.kicad_pro`);
const PCB = join(DIR, `${PROJ_NAME}.kicad_pcb`);
const CUSTOM_FP_LIB = resolve(DIR, "..", "p4_custom.pretty");

mkdirSync(join(DIR, "build", "calls"), { recursive: true });

const FP = {
  HDR40:  "Connector_PinSocket_2.54mm:PinSocket_2x20_P2.54mm_Vertical",
  FFC14:  "p4_custom:FFC_1x14-1MP_P1.00mm_Horizontal_HandSolder",
  JST_XH: "Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical",
  QWIIC:  "Connector_JST:JST_SH_SM04B-SRSS-TB_1x04-1MP_P1.00mm_Horizontal",
  SS54:   "Diode_SMD:D_SMA-SMB_Universal_Handsoldering",
  R0805:  "Resistor_SMD:R_0805_2012Metric_Pad1.20x1.40mm_HandSolder",
  C0805:  "Capacitor_SMD:C_0805_2012Metric_Pad1.18x1.45mm_HandSolder",
};

const components = [
  { symbol: "Connector_Generic:Conn_02x20_Odd_Even", reference: "J1", value: "WAVESHARE_P4_40P", footprint: FP.HDR40, position: { x: 70, y: 115 } },
  { symbol: "Connector_Generic_MountingPin:Conn_01x14_MountingPin", reference: "J2", value: "J_HAT_FFC14", footprint: FP.FFC14, position: { x: 175, y: 110 } },
  { symbol: "Connector_Generic:Conn_01x02", reference: "J3", value: "J_PWR_5V", footprint: FP.JST_XH, position: { x: 165, y: 40 } },
  { symbol: "Device:D_Schottky", reference: "D1", value: "SS54", footprint: FP.SS54, position: { x: 205, y: 40 } },
  { symbol: "Connector_Generic_MountingPin:Conn_01x04_MountingPin", reference: "J4", value: "J_QWIIC", footprint: FP.QWIIC, position: { x: 240, y: 75 } },
  { symbol: "Device:R", reference: "R1", value: "1k", footprint: FP.R0805, position: { x: 235, y: 115 } },
  { symbol: "Device:C", reference: "C1", value: "100nF", footprint: FP.C0805, position: { x: 265, y: 115 } },
  { symbol: "Device:R", reference: "R2", value: "1k", footprint: FP.R0805, position: { x: 235, y: 145 } },
  { symbol: "Device:C", reference: "C2", value: "100nF", footprint: FP.C0805, position: { x: 265, y: 145 } },
  { symbol: "Device:C", reference: "C3", value: "100nF", footprint: FP.C0805, position: { x: 240, y: 40 } },
  { symbol: "power:PWR_FLAG", reference: "#FLG01", value: "PWR_FLAG", position: { x: 140, y: 40 } },
  { symbol: "power:PWR_FLAG", reference: "#FLG02", value: "PWR_FLAG", position: { x: 225, y: 40 } },
  { symbol: "power:PWR_FLAG", reference: "#FLG03", value: "PWR_FLAG", position: { x: 265, y: 40 } },
];

// Official Waveshare ESP32-P4-WIFI6-DEV-KIT 40-pin map (pinmap recorded for verify_netlist.mjs audit):
const wavesharePinmap = [
  "3V3",   "5V",    // 1, 2
  7,       "5V",    // 3 (SDA), 4
  8,       "GND",   // 5 (SCL), 6
  23,      37,      // 7 (SHIFT), 8 (TXD)
  "GND",   38,      // 9, 10 (RXD)
  21,      22,      // 11 (FADER1), 12 (FADER2)
  20,      "GND",   // 13 (MUTE), 14
  6,       5,       // 15 (REC), 16 (PAUSE)
  "3V3",   4,       // 17, 18 (PLAY)
  3,       "GND",   // 19 (INT2), 20
  2,       1,       // 21 (INT1), 22
  0,       36,      // 23, 24
  "GND",   32,      // 25, 26
  24,      25,      // 27, 28
  33,      "GND",   // 29, 30
  26,      54,      // 31, 32 (C6_RST - NC)
  48,      "GND",   // 33, 34
  53,      46,      // 35 (SPK_PA - NC), 36
  47,      27,      // 37, 38
  "GND",   45,      // 39, 40
];

const connections = {
  J1: {
    "1":  "+3V3",
    "2":  "+5V_HAT",
    "3":  "I2C_SDA",
    "4":  "+5V_HAT",
    "5":  "I2C_SCL",
    "6":  "GND",
    "7":  "HTTM_SHIFT",
    "9":  "GND",
    "11": "FADER1_ADC",
    "12": "FADER2_ADC",
    "13": "HTTM_MUTE",
    "14": "GND",
    "15": "HTTM_REC",
    "16": "HTTM_PAUSE",
    "17": "+3V3",
    "18": "HTTM_PLAY",
    "19": "INT_MCP2",
    "20": "GND",
    "21": "INT_MCP1",
    "25": "GND",
    "30": "GND",
    "34": "GND",
    "39": "GND",
  },
  // J2 (J_HAT_FFC14, Type-A FFC mirrored 14..1 so it mates flat & untwisted with P4-CTRL-LEFT J_HAT 1..14,
  // AND gives a 100% planar non-crossing left-to-right bus matching J1 Pins 1..21!)
  J2: {
    "14": "+3V3",
    "13": "GND",
    "12": "I2C_SDA",
    "11": "I2C_SCL",
    "10": "GND",
    "9":  "FADER1_RAW",
    "8":  "FADER2_RAW",
    "7":  "HTTM_SHIFT",
    "6":  "HTTM_MUTE",
    "5":  "HTTM_REC",
    "4":  "HTTM_PAUSE",
    "3":  "HTTM_PLAY",
    "2":  "INT_MCP2",
    "1":  "INT_MCP1",
    "MP": "GND",
  },
  // 2-pin JST-XH 5V power entry -> SS54 Schottky (D1: Pin 2 = Anode, Pin 1 = Cathode) -> +5V_HAT
  J3: { "1": "+5V_EXT", "2": "GND" },
  D1: { "2": "+5V_EXT", "1": "+5V_HAT" },
  // 4-pin Qwiic / Stemma QT (standard 1=GND, 2=3V3, 3=SDA, 4=SCL)
  J4: { "1": "GND", "2": "+3V3", "3": "I2C_SDA", "4": "I2C_SCL", "MP": "GND" },
  // Fader 1 & Fader 2 1k + 100nF ADC RC low-pass filters
  R1: { "1": "FADER1_RAW", "2": "FADER1_ADC" },
  C1: { "1": "FADER1_ADC", "2": "GND" },
  R2: { "1": "FADER2_RAW", "2": "FADER2_ADC" },
  C2: { "1": "FADER2_ADC", "2": "GND" },
  // Local +3V3 decoupling
  C3: { "1": "+3V3", "2": "GND" },
  "#FLG01": { "1": "+5V_EXT" },
  "#FLG02": { "1": "+3V3" },
  "#FLG03": { "1": "GND" },
};

// Unused Waveshare 40-pin GPIOs marked explicit No-Connect
const ncPins = [8, 10, 22, 23, 24, 26, 27, 28, 29, 31, 32, 33, 35, 36, 37, 38, 40];
const noConnects = ncPins.map((p) => ({ componentRef: "J1", pinName: String(p) }));

const props = {
  J1: { MPN: "PPTC202LFBN-RC", Manufacturer: "Sullins", Description: "2x20 2.54mm Low-Profile Female Header Socket (Waveshare ESP32-P4 40-Pin)" },
  J2: { MPN: "200528-0140",    Manufacturer: "Molex",   Description: "14-Pin 1.00mm Pitch Right-Angle Bottom-Contact FFC/FPC Connector" },
  J3: { MPN: "B2B-XH-A",       Manufacturer: "JST",     Description: "2-Pin JST-XH 2.50mm Vertical Power Entry Header (~5.3V from M19/Boost)" },
  J4: { MPN: "SM04B-SRSS-TB",  Manufacturer: "JST",     Description: "4-Pin JST-SH 1.00mm Horizontal Qwiic / Stemma QT I2C Header" },
  D1: { MPN: "SS54",           Manufacturer: " Vishay", Description: "40V 5A Schottky Back-Feed Blocking Diode (SMA/SMB HandSolder)" },
  R1: { MPN: "RC0805FR-071KL", Manufacturer: "Yageo",   Description: "1k 1% 0805 Resistor (Fader 1 ADC RC Filter)" },
  R2: { MPN: "RC0805FR-071KL", Manufacturer: "Yageo",   Description: "1k 1% 0805 Resistor (Fader 2 ADC RC Filter)" },
  C1: { MPN: "CL21B104KBCNNNC",Manufacturer: "Samsung", Description: "100nF 50V X7R 0805 MLCC (Fader 1 ADC RC Filter)" },
  C2: { MPN: "CL21B104KBCNNNC",Manufacturer: "Samsung", Description: "100nF 50V X7R 0805 MLCC (Fader 2 ADC RC Filter)" },
  C3: { MPN: "CL21B104KBCNNNC",Manufacturer: "Samsung", Description: "100nF 50V X7R 0805 MLCC (+3V3 Decoupling)" },
};

const nets = {};
for (const [ref, pmap] of Object.entries(connections)) {
  for (const [pin, net] of Object.entries(pmap)) {
    (nets[net] ||= []).push(`${ref}.${pin}`);
  }
}
writeFileSync(join(DIR, "build", "design.json"), JSON.stringify({ nets, noConnects, pinmap: { J1: wavesharePinmap } }, null, 2));

if (existsSync(SCH)) rmSync(SCH);

const calls = [
  { name: "create_project", arguments: { path: DIR, name: PROJ_NAME, paper: "A3" } },
  { name: "register_footprint_library", arguments: { libraryPath: CUSTOM_FP_LIB, libraryName: "p4_custom", scope: "project", projectPath: PRO } },
  { name: "batch_add_components", arguments: { schematicPath: SCH, components } },
  { name: "batch_connect", arguments: { schematicPath: SCH, connections, labelType: "label", wireStub: 2.54 } },
  { name: "batch_add_no_connects", arguments: { schematicPath: SCH, pins: noConnects } },
  ...Object.entries(props).map(([reference, properties]) => ({
    name: "edit_schematic_component",
    arguments: { schematicPath: SCH, reference, properties },
  })),
  { name: "autoplace_schematic_fields", arguments: { schematicPath: SCH } },
  { name: "add_schematic_text", arguments: { schematicPath: SCH, text: "P4-WAVESHARE-HAT: Waveshare ESP32-P4-WIFI6-DEV-KIT 40-Pin GPIO HAT (53 x 24 mm)", position: [30, 22], fontSize: 2.8, bold: true } },
  { name: "add_schematic_text", arguments: { schematicPath: SCH, text: "Fader1=G21(Pin11) | Fader2=G22(Pin12) | SHIFT=G23(Pin7) | SDA=G7(Pin3) | SCL=G8(Pin5) | 5V via SS54->Pins 2,4", position: [30, 29], fontSize: 1.6 } },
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
      params: { x: 100, y: 80, width: 53.0, height: 24.0, cornerRadius: 2.0, unit: "mm" },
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
console.log("Wrote p4_waveshare_hat calls/10_schematic.json, calls/30_board.json, and build/design.json");
