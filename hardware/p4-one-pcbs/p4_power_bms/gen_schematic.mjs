// Schematic generator for P4-POWER-BMS (52.0 x 32.0 mm 1S LiPo Charger + Load-Sharing + 5V Boost + INA219 Telemetry)
// 100% DIY Hand-Solderable (0805/1206 HandSolder passives, SOIC-8 TP4056 & INA219, SOT-23 AO3401A, SOT-23-6 MT3608):
//   - USB-C 5V Input (J1, 6-pin power-only) + 5.1k CC1/CC2 pull-downs (R1, R2)
//   - 1A 1S LiPo Charger (U1: TP4056-42-ESOP8, R3=1.2k PROG, D2/D3 Red/Green status LEDs)
//   - Bidirectional 0.05 Ohm 1206 Shunt (R11) between VBAT_SENSE and J2 (JST-PH 2P LiPo)
//   - True Hardware Load-Sharing (Power-Path): Q1 (AO3401A P-MOSFET, D=VBAT_SENSE, S=V_SYS, G=+5V_USB) + D1 (SS54) + R6 (100k)
//   - Main Power Switch Header (J5: V_SYS -> V_SYS_SW) so USB charges LiPo even when synth is switched OFF
//   - 5V 2A Step-Up Boost (U2: MT3608, L1=4.7uH 3A, D4=SS54, R7=22k / R8=3.0k -> 5.00V exact) -> J3 (JST-XH 2P -> p4_waveshare_hat J3)
//   - Bidirectional I2C Battery Telemetry (U3: INA219AxD SOIC-8 @ 0x40) -> J4 (4-pin Qwiic -> p4_waveshare_hat J4)
//   - Fallback 100k/100k ADC Divider (R9/R10 + C6) + CHRG#/STDBY# breakout (J6: 1x4 2.54mm header)
import { mkdirSync, writeFileSync, rmSync, existsSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const DIR = dirname(fileURLToPath(import.meta.url));
const PROJ_NAME = "p4_power_bms";
const SCH = join(DIR, `${PROJ_NAME}.kicad_sch`);
const PRO = join(DIR, `${PROJ_NAME}.kicad_pro`);
const PCB = join(DIR, `${PROJ_NAME}.kicad_pcb`);

mkdirSync(join(DIR, "build", "calls"), { recursive: true });

const FP = {
  USBC6:   "Connector_USB:USB_C_Receptacle_GCT_USB4125-xx-x_6P_TopMnt_Horizontal",
  SOIC8EP: "Package_SO:SOIC-8-1EP_3.9x4.9mm_P1.27mm_EP2.29x3mm",
  SOIC8:   "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm",
  SOT23:   "Package_TO_SOT_SMD:SOT-23",
  SOT23_6: "Package_TO_SOT_SMD:SOT-23-6_Handsoldering",
  SS54:    "Diode_SMD:D_SMA-SMB_Universal_Handsoldering",
  L63:     "Inductor_SMD:L_6.3x6.3_H3",
  JST_PH2: "Connector_JST:JST_PH_B2B-PH-K_1x02_P2.00mm_Vertical",
  JST_XH2: "Connector_JST:JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical",
  QWIIC:   "Connector_JST:JST_SH_SM04B-SRSS-TB_1x04-1MP_P1.00mm_Horizontal",
  HDR1x4:  "Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical",
  R0805:   "Resistor_SMD:R_0805_2012Metric_Pad1.20x1.40mm_HandSolder",
  R1206:   "Resistor_SMD:R_1206_3216Metric_Pad1.30x1.75mm_HandSolder",
  C0805:   "Capacitor_SMD:C_0805_2012Metric_Pad1.18x1.45mm_HandSolder",
  C1206:   "Capacitor_SMD:C_1206_3216Metric_Pad1.33x1.80mm_HandSolder",
  LED0805: "LED_SMD:LED_0805_2012Metric_Pad1.15x1.40mm_HandSolder",
};

const components = [
  // Block 1: USB-C 5V Input
  { symbol: "Connector:USB_C_Receptacle_PowerOnly_6P", reference: "J1", value: "USB_C_5V", footprint: FP.USBC6, position: { x: 45, y: 65 } },
  { symbol: "Device:R", reference: "R1", value: "5.1k", footprint: FP.R0805, position: { x: 85, y: 55 } },
  { symbol: "Device:R", reference: "R2", value: "5.1k", footprint: FP.R0805, position: { x: 85, y: 78 } },
  { symbol: "Device:C", reference: "C1", value: "10uF", footprint: FP.C0805, position: { x: 110, y: 65 } },

  // Block 2: TP4056 1A LiPo Charger + LiPo Pack + 0.05R Shunt
  { symbol: "Battery_Management:TP4056-42-ESOP8", reference: "U1", value: "TP4056", footprint: FP.SOIC8EP, position: { x: 155, y: 65 } },
  { symbol: "Device:R", reference: "R3", value: "1.2k", footprint: FP.R0805, position: { x: 135, y: 105 } },
  { symbol: "Device:LED", reference: "D2", value: "RED_CHG", footprint: FP.LED0805, position: { x: 195, y: 45 } },
  { symbol: "Device:R", reference: "R4", value: "1k", footprint: FP.R0805, position: { x: 220, y: 45 } },
  { symbol: "Device:LED", reference: "D3", value: "GRN_FULL", footprint: FP.LED0805, position: { x: 195, y: 65 } },
  { symbol: "Device:R", reference: "R5", value: "1k", footprint: FP.R0805, position: { x: 220, y: 65 } },
  { symbol: "Device:R", reference: "R11", value: "0.05R", footprint: FP.R1206, position: { x: 205, y: 95 } },
  { symbol: "Connector_Generic:Conn_01x02", reference: "J2", value: "J_LIPO_1S", footprint: FP.JST_PH2, position: { x: 245, y: 95 } },

  // Block 3: Hardware Load-Sharing (Power-Path) + Main Power Switch
  { symbol: "Device:D_Schottky", reference: "D1", value: "SS54", footprint: FP.SS54, position: { x: 65, y: 145 } },
  { symbol: "Transistor_FET:AO3401A", reference: "Q1", value: "AO3401A", footprint: FP.SOT23, position: { x: 115, y: 145 } },
  { symbol: "Device:R", reference: "R6", value: "100k", footprint: FP.R0805, position: { x: 115, y: 175 } },
  { symbol: "Connector_Generic:Conn_01x02", reference: "J5", value: "J_PWR_SW", footprint: FP.JST_XH2, position: { x: 160, y: 145 } },
  { symbol: "Device:C", reference: "C2", value: "22uF", footprint: FP.C1206, position: { x: 195, y: 145 } },

  // Block 4: 5V 2A Step-Up Boost (MT3608) -> +5V_OUT
  { symbol: "Regulator_Switching:MT3608", reference: "U2", value: "MT3608", footprint: FP.SOT23_6, position: { x: 255, y: 150 } },
  { symbol: "Device:L", reference: "L1", value: "4.7uH", footprint: FP.L63, position: { x: 225, y: 130 } },
  { symbol: "Device:D_Schottky", reference: "D4", value: "SS54", footprint: FP.SS54, position: { x: 295, y: 135 } },
  { symbol: "Device:C", reference: "C3", value: "22uF", footprint: FP.C1206, position: { x: 325, y: 140 } },
  { symbol: "Device:C", reference: "C4", value: "22uF", footprint: FP.C1206, position: { x: 345, y: 140 } },
  { symbol: "Device:R", reference: "R7", value: "22k", footprint: FP.R0805, position: { x: 295, y: 165 } },
  { symbol: "Device:R", reference: "R8", value: "3.0k", footprint: FP.R0805, position: { x: 295, y: 190 } },
  { symbol: "Connector_Generic:Conn_01x02", reference: "J3", value: "J_5V_OUT", footprint: FP.JST_XH2, position: { x: 375, y: 145 } },

  // Block 5: INA219 I2C Bidirectional Battery Telemetry + Qwiic + ADC/STAT Fallback
  { symbol: "Sensor_Energy:INA219AxD", reference: "U3", value: "INA219", footprint: FP.SOIC8, position: { x: 300, y: 65 } },
  { symbol: "Device:C", reference: "C5", value: "100nF", footprint: FP.C0805, position: { x: 335, y: 45 } },
  { symbol: "Connector_Generic_MountingPin:Conn_01x04_MountingPin", reference: "J4", value: "J_QWIIC", footprint: FP.QWIIC, position: { x: 365, y: 65 } },
  { symbol: "Device:R", reference: "R9", value: "100k", footprint: FP.R0805, position: { x: 300, y: 100 } },
  { symbol: "Device:R", reference: "R10", value: "100k", footprint: FP.R0805, position: { x: 325, y: 100 } },
  { symbol: "Device:C", reference: "C6", value: "100nF", footprint: FP.C0805, position: { x: 350, y: 100 } },
  { symbol: "Connector_Generic:Conn_01x04", reference: "J6", value: "J_STAT_ADC", footprint: FP.HDR1x4, position: { x: 380, y: 100 } },

  // Power Flags for ERC
  { symbol: "power:PWR_FLAG", reference: "#FLG01", value: "PWR_FLAG", position: { x: 45, y: 35 } },
  { symbol: "power:PWR_FLAG", reference: "#FLG02", value: "PWR_FLAG", position: { x: 75, y: 35 } },
  { symbol: "power:PWR_FLAG", reference: "#FLG03", value: "PWR_FLAG", position: { x: 335, y: 25 } },
  { symbol: "power:PWR_FLAG", reference: "#FLG04", value: "PWR_FLAG", position: { x: 245, y: 120 } },
];

const connections = {
  // USB-C 6P
  J1: { A9: "+5V_USB", B9: "+5V_USB", A12: "GND", B12: "GND", S1: "GND", A5: "USB_CC1", B5: "USB_CC2" },
  R1: { "1": "USB_CC1", "2": "GND" },
  R2: { "1": "USB_CC2", "2": "GND" },
  C1: { "1": "+5V_USB", "2": "GND" },

  // TP4056 1A LiPo Charger
  U1: {
    "1": "GND",        // TEMP (tied to GND when no NTC)
    "2": "TP_PROG",    // PROG -> 1.2k -> GND (1.0 A)
    "3": "GND",
    "4": "+5V_USB",    // VCC
    "5": "VBAT_SENSE", // BAT -> shunt -> LiPo+
    "6": "STAT_STDBY", // ~STDBY
    "7": "STAT_CHRG",  // ~CHRG
    "8": "+5V_USB",    // CE
    "9": "GND",        // EPAD
  },
  R3:  { "1": "TP_PROG", "2": "GND" },
  D2:  { "2": "+5V_USB", "1": "LED_CHG_K" },  // LED Pin 2=A, Pin 1=K
  R4:  { "1": "LED_CHG_K", "2": "STAT_CHRG" },
  D3:  { "2": "+5V_USB", "1": "LED_FULL_K" },
  R5:  { "1": "LED_FULL_K", "2": "STAT_STDBY" },
  R11: { "1": "VBAT_SENSE", "2": "VBAT_PACK" }, // 0.05R shunt (+current = charging, -current = discharging)
  J2:  { "1": "VBAT_PACK", "2": "GND" },

  // Hardware Load-Sharing (Power-Path): D1 blocks back-feed; Q1 (D=VBAT_SENSE, S=V_SYS, G=+5V_USB) isolates battery on USB
  D1: { "2": "+5V_USB", "1": "V_SYS" },
  Q1: { "1": "+5V_USB", "2": "V_SYS", "3": "VBAT_SENSE" },
  R6: { "1": "+5V_USB", "2": "GND" },
  J5: { "1": "V_SYS", "2": "V_SYS_SW" },
  C2: { "1": "V_SYS_SW", "2": "GND" },

  // MT3608 5V 2A Boost (Vout = 0.6 * (1 + 22k/3.0k) = 5.00V)
  L1: { "1": "V_SYS_SW", "2": "BOOST_SW" },
  U2: { "1": "BOOST_SW", "2": "GND", "3": "BOOST_FB", "4": "V_SYS_SW", "5": "V_SYS_SW" },
  D4: { "2": "BOOST_SW", "1": "+5V_OUT" },
  C3: { "1": "+5V_OUT", "2": "GND" },
  C4: { "1": "+5V_OUT", "2": "GND" },
  R7: { "1": "+5V_OUT", "2": "BOOST_FB" },
  R8: { "1": "BOOST_FB", "2": "GND" },
  J3: { "1": "+5V_OUT", "2": "GND" },

  // INA219 Bidirectional I2C Battery Monitor (addr 0x40: A0=GND, A1=GND) + Qwiic + Fallback ADC/STAT
  U3: { "1": "GND", "2": "GND", "3": "I2C_SDA", "4": "I2C_SCL", "5": "+3V3", "6": "GND", "7": "VBAT_PACK", "8": "VBAT_SENSE" },
  C5: { "1": "+3V3", "2": "GND" },
  J4: { "1": "GND", "2": "+3V3", "3": "I2C_SDA", "4": "I2C_SCL", MP: "GND" },
  R9: { "1": "VBAT_PACK", "2": "VBAT_ADC" },
  R10: { "1": "VBAT_ADC", "2": "GND" },
  C6: { "1": "VBAT_ADC", "2": "GND" },
  J6: { "1": "STAT_CHRG", "2": "STAT_STDBY", "3": "VBAT_ADC", "4": "GND" },

  // Power flags
  "#FLG01": { "1": "+5V_USB" },
  "#FLG02": { "1": "GND" },
  "#FLG03": { "1": "+3V3" },
  "#FLG04": { "1": "V_SYS_SW" },
};

const noConnects = [{ componentRef: "U2", pinName: "6" }];

const props = {
  J1:  { MPN: "USB4125-GF-A",     Manufacturer: "GCT",       Description: "6-Pin Power-Only USB Type-C Receptacle (Hand-Solderable)" },
  U1:  { MPN: "TP4056-42-ESOP8",  Manufacturer: "NanJing",   Description: "1A Standalone 1S LiPo Linear Charger (SOP-8-EP)" },
  Q1:  { MPN: "AO3401A",          Manufacturer: "AOS",       Description: "30V 4A P-Channel MOSFET (SOT-23, Load-Sharing Power-Path)" },
  D1:  { MPN: "SS54",             Manufacturer: "Vishay",    Description: "40V 5A Schottky Diode (SMA/SMB, USB Load-Sharing Path)" },
  U2:  { MPN: "MT3608",           Manufacturer: "Aerosemi",  Description: "1.2MHz 2A Step-Up Boost Converter (SOT-23-6, 5.00V Output)" },
  L1:  { MPN: "SRN6045-4R7M",     Manufacturer: "Bourns",    Description: "4.7uH 3.5A Shielded SMD Power Inductor (6.3x6.3mm)" },
  D4:  { MPN: "SS54",             Manufacturer: "Vishay",    Description: "40V 5A Schottky Catch Diode (SMA/SMB, Boost Output)" },
  U3:  { MPN: "INA219AIDR",       Manufacturer: "TI",        Description: "Bidirectional I2C Current/Voltage/Power Monitor (SOIC-8, 0x40)" },
  R11: { MPN: "CSR1206FKR050",    Manufacturer: "Stackpole", Description: "0.05 Ohm 1% 0.5W 1206 Current-Sense Shunt Resistor" },
  J2:  { MPN: "B2B-PH-K-S",       Manufacturer: "JST",       Description: "2-Pin JST-PH 2.0mm Vertical 1S LiPo Battery Connector" },
  J3:  { MPN: "B2B-XH-A",         Manufacturer: "JST",       Description: "2-Pin JST-XH 2.5mm +5V Output (-> P4-WAVESHARE-HAT J3)" },
  J4:  { MPN: "SM04B-SRSS-TB",    Manufacturer: "JST",       Description: "4-Pin JST-SH 1.0mm Qwiic I2C (-> P4-WAVESHARE-HAT J4)" },
  J5:  { MPN: "B2B-XH-A",         Manufacturer: "JST",       Description: "2-Pin JST-XH 2.5mm Main Power Slide Switch Header" },
  J6:  { MPN: "22-28-4040",       Manufacturer: "Molex",     Description: "4-Pin 2.54mm Optional CHRG#/STDBY#/VBAT_ADC/GND Header" },
  R1:  { MPN: "RC0805FR-075K1L",  Manufacturer: "Yageo",     Description: "5.1k 1% 0805 USB-C CC1 Pull-Down" },
  R2:  { MPN: "RC0805FR-075K1L",  Manufacturer: "Yageo",     Description: "5.1k 1% 0805 USB-C CC2 Pull-Down" },
  R3:  { MPN: "RC0805FR-071K2L",  Manufacturer: "Yageo",     Description: "1.2k 1% 0805 TP4056 PROG (1.0A Charge Current)" },
  R4:  { MPN: "RC0805FR-071KL",   Manufacturer: "Yageo",     Description: "1k 1% 0805 CHRG LED Current Limit" },
  R5:  { MPN: "RC0805FR-071KL",   Manufacturer: "Yageo",     Description: "1k 1% 0805 STDBY LED Current Limit" },
  R6:  { MPN: "RC0805FR-07100KL", Manufacturer: "Yageo",     Description: "100k 1% 0805 Q1 Gate Pull-Down" },
  R7:  { MPN: "RC0805FR-0722KL",  Manufacturer: "Yageo",     Description: "22k 1% 0805 MT3608 Feedback Top (5.00V)" },
  R8:  { MPN: "RC0805FR-073KL",   Manufacturer: "Yageo",     Description: "3.0k 1% 0805 MT3608 Feedback Bottom (5.00V)" },
  R9:  { MPN: "RC0805FR-07100KL", Manufacturer: "Yageo",     Description: "100k 1% 0805 VBAT ADC Divider Top" },
  R10: { MPN: "RC0805FR-07100KL", Manufacturer: "Yageo",     Description: "100k 1% 0805 VBAT ADC Divider Bottom" },
  C1:  { MPN: "CL21A106KAYNNNE",  Manufacturer: "Samsung",   Description: "10uF 25V X5R 0805 USB Input Bulk Cap" },
  C2:  { MPN: "CL31A226KAHNNNE",  Manufacturer: "Samsung",   Description: "22uF 25V X5R 1206 Boost Input Bulk Cap" },
  C3:  { MPN: "CL31A226KAHNNNE",  Manufacturer: "Samsung",   Description: "22uF 25V X5R 1206 +5V Output Bulk Cap" },
  C4:  { MPN: "CL31A226KAHNNNE",  Manufacturer: "Samsung",   Description: "22uF 25V X5R 1206 +5V Output Bulk Cap" },
  C5:  { MPN: "CL21B104KBCNNNC",  Manufacturer: "Samsung",   Description: "100nF 50V X7R 0805 INA219 +3V3 Decoupling" },
  C6:  { MPN: "CL21B104KBCNNNC",  Manufacturer: "Samsung",   Description: "100nF 50V X7R 0805 VBAT_ADC RC Filter Cap" },
  D2:  { MPN: "LTST-C170CKT",     Manufacturer: "Lite-On",   Description: "0805 Red LED (Charging Indicator)" },
  D3:  { MPN: "LTST-C170KGKT",    Manufacturer: "Lite-On",   Description: "0805 Green LED (Charge Complete Indicator)" },
};

const nets = {};
for (const [ref, pmap] of Object.entries(connections)) {
  for (const [pin, net] of Object.entries(pmap)) {
    (nets[net] ||= []).push(`${ref}.${pin}`);
  }
}
writeFileSync(join(DIR, "build", "design.json"), JSON.stringify({ nets, noConnects }, null, 2));

if (existsSync(SCH)) rmSync(SCH);

const calls = [
  { name: "create_project", arguments: { path: DIR, name: PROJ_NAME, paper: "A3" } },
  { name: "batch_add_components", arguments: { schematicPath: SCH, components } },
  { name: "batch_connect", arguments: { schematicPath: SCH, connections, labelType: "label", wireStub: 2.54 } },
  { name: "batch_add_no_connects", arguments: { schematicPath: SCH, pins: noConnects } },
  ...Object.entries(props).map(([reference, properties]) => ({
    name: "edit_schematic_component",
    arguments: { schematicPath: SCH, reference, properties },
  })),
  { name: "autoplace_schematic_fields", arguments: { schematicPath: SCH } },
  { name: "add_schematic_text", arguments: { schematicPath: SCH, text: "P4-POWER-BMS: 1S LiPo Charger (TP4056) + Load-Sharing (AO3401A/SS54) + 5V Boost (MT3608) + INA219 I2C Telemetry", position: [25, 16], fontSize: 2.6, bold: true } },
  { name: "add_schematic_text", arguments: { schematicPath: SCH, text: "J3 (+5V_OUT) -> P4-WAVESHARE-HAT J3 | J4 (Qwiic I2C 0x40) -> P4-WAVESHARE-HAT J4 | J5 = Main Power Switch", position: [25, 23], fontSize: 1.5 } },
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
      params: { x: 100, y: 80, width: 58.0, height: 36.0, cornerRadius: 2.0, unit: "mm" },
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
console.log("Wrote p4_power_bms calls/10_schematic.json, calls/30_board.json, and build/design.json");
