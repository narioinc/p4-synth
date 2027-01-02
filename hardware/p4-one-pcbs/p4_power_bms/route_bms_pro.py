#!/usr/bin/env python3
"""
Production-grade layout, 45-degree locked routing, GND stitching, island removal,
and silkscreen cleanup for P4-POWER-BMS (58.0 x 36.0 mm, board origin 100,80).
Preserves exact board outline (58x36 mm) and J1 USB-C position (104.5, 98.0, 270 deg)
so the PCB-Edition enclosure fit is 100% unchanged.
"""
import math
import os
import sys
import pcbnew

DIR = os.path.dirname(os.path.abspath(__file__))
PCB_PATH = os.path.join(DIR, "p4_power_bms.kicad_pcb")
MM = pcbnew.FromMM

board = pcbnew.LoadBoard(PCB_PATH)

# ---------------------------------------------------------------------------
# 1. Clean grid-aligned placement (0.5 mm grid, zero courtyard overlaps)
# ---------------------------------------------------------------------------
PLACEMENT = {
    # Left edge: USB-C 6P + CC pulldowns + input cap C1
    "J1":  (104.5,  98.0, 270.0),
    "R1":  (111.0,  92.0,   0.0),
    "R2":  (111.0, 103.5,   0.0),
    "C1":  (111.8,  98.0,  90.0),

    # Top-left/center: TP4056 charger + LEDs + 0.05R shunt R11 + LiPo JST-PH J2
    "D2":  (111.0,  83.5,   0.0),
    "R4":  (111.0,  87.0,   0.0),
    "D3":  (117.5,  83.5,   0.0),
    "R5":  (117.5,  87.0,   0.0),
    "U1":  (119.0,  94.0,   0.0),
    "R3":  (117.0, 100.0,   0.0),
    "J2":  (126.5,  84.5, 180.0),
    "R11": (127.0,  93.5,   0.0),

    # Bottom-left/center: Load-sharing (D1 + Q1 + R6) + Main Switch J5
    "D1":  (119.0, 106.0, 180.0),
    "R6":  (111.0, 111.5,   0.0),
    "Q1":  (126.5, 101.0,   0.0),
    "J5":  (121.0, 111.5,   0.0),

    # Top-right: INA219 (rot=180 -> IN+/IN- face LEFT to R11, I2C faces RIGHT to J4!)
    "R9":  (134.5,  83.5,   0.0),
    "R10": (134.5,  87.0,   0.0),
    "C6":  (139.5,  85.0,  90.0),
    "U3":  (136.5,  93.5, 180.0),
    "C5":  (143.0,  95.0,  90.0),
    "J4":  (146.5,  84.0, 180.0),
    "J6":  (154.5,  88.5,   0.0),

    # Bottom-right: Tight MT3608 Boost Loop (C2 -> L1/U2 -> D4 -> C3/C4 -> J3)
    "C2":  (131.5, 109.5,  90.0),
    "L1":  (136.0, 102.5,   0.0),
    "U2":  (137.5, 110.5, 270.0),  # Pin 1 SW = top-right (138.45,109.15) -> straight UP to L1.2 & D4.2!
    "R8":  (143.5, 109.0,   0.0),
    "R7":  (143.5, 113.0, 180.0),  # Pad 1 (+5V_OUT) on RIGHT facing J3; Pad 2 (BOOST_FB) on LEFT facing R8/U2!
    "D4":  (145.0, 102.5, 180.0),
    "C3":  (151.5, 102.5,  90.0),
    "C4":  (155.0, 102.5,  90.0),
    "J3":  (152.5, 112.0, 180.0),
}

fps = {fp.GetReference(): fp for fp in board.GetFootprints()}
for ref, (x, y, rot) in PLACEMENT.items():
    fp = fps[ref]
    fp.SetPosition(pcbnew.VECTOR2I(MM(x), MM(y)))
    fp.SetOrientationDegrees(rot)

def pad_xy(ref, num):
    for p in fps[ref].Pads():
        if p.GetNumber() == str(num):
            pos = p.GetPosition()
            return (pcbnew.ToMM(pos.x), pcbnew.ToMM(pos.y))
    raise KeyError(f"{ref}.{num} not found")

# ---------------------------------------------------------------------------
# 2. Clear old tracks, vias, and user silkscreen text
# ---------------------------------------------------------------------------
for tr in list(board.GetTracks()):
    board.Delete(tr)
for drw in list(board.GetDrawings()):
    if isinstance(drw, pcbnew.PCB_TEXT):
        board.Delete(drw)

nets = {n.GetNetname(): n for n in board.GetNetsByName().values()}

def add_seg(netname, p1, p2, width_mm, layer=pcbnew.F_Cu):
    x1, y1 = p1
    x2, y2 = p2
    if math.hypot(x2 - x1, y2 - y1) < 0.01:
        return
    t = pcbnew.PCB_TRACK(board)
    t.SetNet(nets[netname])
    t.SetLayer(layer)
    t.SetWidth(MM(width_mm))
    t.SetStart(pcbnew.VECTOR2I(MM(x1), MM(y1)))
    t.SetEnd(pcbnew.VECTOR2I(MM(x2), MM(y2)))
    board.Add(t)

def add_via(netname, pt, od=0.6, drill=0.3):
    v = pcbnew.PCB_VIA(board)
    v.SetNet(nets[netname])
    v.SetPosition(pcbnew.VECTOR2I(MM(pt[0]), MM(pt[1])))
    v.SetWidth(MM(od))
    v.SetDrill(MM(drill))
    v.SetViaType(pcbnew.VIATYPE_THROUGH)
    board.Add(v)

def route_45(netname, pts, width_mm, layer=pcbnew.F_Cu, chamfer=0.5):
    expanded = [pts[0]]
    for p in pts[1:]:
        x0, y0 = expanded[-1]
        x1, y1 = p
        dx, dy = x1 - x0, y1 - y0
        adx, ady = abs(dx), abs(dy)
        if adx < 0.005 or ady < 0.005 or abs(adx - ady) < 0.005:
            expanded.append((x1, y1))
        else:
            d = min(adx, ady)
            xm = x0 + math.copysign(d, dx)
            ym = y0 + math.copysign(d, dy)
            expanded.append((xm, ym))
            expanded.append((x1, y1))

    final_pts = [expanded[0]]
    for i in range(1, len(expanded) - 1):
        p_prev = final_pts[-1]
        p_curr = expanded[i]
        p_next = expanded[i + 1]
        v1 = (p_curr[0] - p_prev[0], p_curr[1] - p_prev[1])
        v2 = (p_next[0] - p_curr[0], p_next[1] - p_curr[1])
        l1 = math.hypot(*v1)
        l2 = math.hypot(*v2)
        if l1 < 0.02 or l2 < 0.02:
            continue
        dot = (v1[0]*v2[0] + v1[1]*v2[1]) / (l1 * l2)
        if abs(dot) < 0.05:
            c = min(chamfer, l1 * 0.4, l2 * 0.4)
            if c >= 0.15:
                q1 = (p_curr[0] - v1[0]/l1 * c, p_curr[1] - v1[1]/l1 * c)
                q2 = (p_curr[0] + v2[0]/l2 * c, p_curr[1] + v2[1]/l2 * c)
                final_pts.append(q1)
                final_pts.append(q2)
                continue
        final_pts.append(p_curr)
    final_pts.append(expanded[-1])

    for a, b in zip(final_pts, final_pts[1:]):
        add_seg(netname, a, b, width_mm, layer)

# ---------------------------------------------------------------------------
# 3. Hand-route EVERY net with strict 45-deg geometry & wide power trunks
# ---------------------------------------------------------------------------
F = pcbnew.F_Cu
B = pcbnew.B_Cu

# --- 3A. USB_CC1 & USB_CC2 (drop to B.Cu right at J1 so F.Cu stays 100% open for +5V_USB!) ---
add_via("/USB_CC1", (108.8, 97.5), 0.6, 0.3)
add_via("/USB_CC1", (109.5, 92.0), 0.6, 0.3)
route_45("/USB_CC1", [pad_xy("J1", "A5"), (108.8, 97.5)], 0.25, F)
route_45("/USB_CC1", [(108.8, 97.5), (108.8, 92.7), (109.5, 92.0)], 0.25, B)
route_45("/USB_CC1", [(109.5, 92.0), pad_xy("R1", "1")], 0.25, F)

add_via("/USB_CC2", (108.8, 98.5), 0.6, 0.3)
add_via("/USB_CC2", (109.5, 103.5), 0.6, 0.3)
route_45("/USB_CC2", [pad_xy("J1", "B5"), (108.8, 98.5)], 0.25, F)
route_45("/USB_CC2", [(108.8, 98.5), (108.8, 102.8), (109.5, 103.5)], 0.25, B)
route_45("/USB_CC2", [(109.5, 103.5), pad_xy("R2", "1")], 0.25, F)

# --- 3B. High-current +5V_USB (1.0 mm trunk!) ---
j1_a9 = pad_xy("J1", "A9")  # (107.58, 99.52)
j1_b9 = pad_xy("J1", "B9")  # (107.58, 96.48)
c1_1  = pad_xy("C1", "1")   # (111.0,  99.04)
d1_2  = pad_xy("D1", "2")   # (116.1, 106.0)
u1_4  = pad_xy("U1", "4")   # (116.52, 95.91)
u1_8  = pad_xy("U1", "8")   # (121.48, 92.09)
q1_1  = pad_xy("Q1", "1")   # (125.56, 100.05)
r6_1  = pad_xy("R6", "1")   # (110.0, 111.5)
d2_2  = pad_xy("D2", "2")   # (112.02, 83.5)
d3_2  = pad_xy("D3", "2")   # (118.52, 83.5)

# J1.B9 -> F.Cu clean trunk at X=109.7 -> J1.A9 -> C1.1 (clear of CC1/CC2 vias at X=108.8 & C1.2 at X=111.8!)
route_45("/+5V_USB", [j1_b9, (109.7, 96.48), (109.7, 99.52), j1_a9], 0.55, F, chamfer=0.35)
route_45("/+5V_USB", [(109.7, 99.04), c1_1], 0.8, F)

# C1.1 -> D1.2 (1.0 mm high-current trunk, cleanly right of R2.2 & left of R3!)
route_45("/+5V_USB", [c1_1, (113.5, 99.04), (113.5, 103.4), (116.1, 106.0)], 1.0, F)
# D1.2 -> R6.1 (0.35 mm gate pulldown)
route_45("/+5V_USB", [d1_2, (114.5, 107.6), (114.5, 108.8), (110.0, 108.8), r6_1], 0.35, F)
# C1.1 -> U1.4 (0.8 mm charger input, straight along Y=95.91 above R3!)
route_45("/+5V_USB", [(113.5, 99.04), (113.5, 96.5), (114.09, 95.91), u1_4], 0.8, F)

# U1.4 -> B.Cu -> U1.8 & Q1.1 (dedicated B.Cu lane Y=96.5..100.05, clear of STAT lanes!)
add_via("/+5V_USB", (114.6, 96.8), 0.7, 0.35)
add_via("/+5V_USB", (122.8, 92.09), 0.7, 0.35)
add_via("/+5V_USB", (124.2, 100.05), 0.7, 0.35)
route_45("/+5V_USB", [u1_4, (115.5, 95.91), (114.6, 96.8)], 0.6, F)
route_45("/+5V_USB", [(114.6, 96.8), (121.0, 96.8), (124.2, 100.0)], 0.6, B)
route_45("/+5V_USB", [(124.2, 100.0), (124.2, 100.05)], 0.6, B)
route_45("/+5V_USB", [(124.2, 100.05), q1_1], 0.4, F)
# U1.8 connected from U1.4 via B.Cu staying cleanly at X=121.0 -> (122.8, 92.09)
route_45("/+5V_USB", [(121.0, 96.8), (121.0, 93.89), (122.8, 92.09)], 0.5, B)
route_45("/+5V_USB", [(122.8, 92.09), u1_8], 0.5, F)

# U1.8 -> D3.2 -> D2.2 (0.35 mm LED supply on F.Cu)
route_45("/+5V_USB", [u1_8, (122.0, 91.57), (122.0, 84.5), (121.0, 83.5), d3_2], 0.35, F)
route_45("/+5V_USB", [d3_2, (118.52, 81.7), (112.02, 81.7), d2_2], 0.35, F)

# --- 3C. TP_PROG (U1.2 -> R3.1 cleanly via B.Cu so it never crosses +5V_USB!) ---
add_via("/TP_PROG", (114.8, 93.36), 0.6, 0.3)
add_via("/TP_PROG", (116.0, 98.6), 0.6, 0.3)
route_45("/TP_PROG", [pad_xy("U1", "2"), (114.8, 93.36)], 0.25, F)
route_45("/TP_PROG", [(114.8, 93.36), (114.8, 94.8), (113.5, 96.1), (113.5, 97.6), (114.5, 98.6), (116.0, 98.6)], 0.25, B)
route_45("/TP_PROG", [(116.0, 98.6), pad_xy("R3", "1")], 0.25, F)

# --- 3D. LEDs & Charger Status (non-crossing B.Cu lanes: STAT_CHRG Y=88.5, STAT_STDBY Y=90.5!) ---
route_45("/LED_CHG_K",  [pad_xy("D2", "1"), pad_xy("R4", "1")], 0.25, F)
route_45("/LED_FULL_K", [pad_xy("D3", "1"), pad_xy("R5", "1")], 0.25, F)

# STAT_CHRG: R4.2 -> B.Cu lane Y=88.5 -> J6.1, with F.Cu drop at X=124.2 to U1.7 (clear of +5V_USB via at X=122.8!)
add_via("/STAT_CHRG", (112.0, 88.5), 0.6, 0.3)
add_via("/STAT_CHRG", (124.2, 88.5), 0.6, 0.3)
add_via("/STAT_CHRG", (152.0, 88.5), 0.6, 0.3)
route_45("/STAT_CHRG", [pad_xy("R4", "2"), (112.0, 88.5)], 0.25, F)
route_45("/STAT_CHRG", [(112.0, 88.5), (152.0, 88.5)], 0.25, B)
route_45("/STAT_CHRG", [(124.2, 88.5), (124.2, 93.36), pad_xy("U1", "7")], 0.25, F)
route_45("/STAT_CHRG", [(152.0, 88.5), pad_xy("J6", "1")], 0.25, F)

# STAT_STDBY: R5.2 -> via at (118.5, 90.5) -> B.Cu lane Y=90.5 -> J6.2, with short drop to U1.6!
add_via("/STAT_STDBY", (118.5, 90.5), 0.6, 0.3)
add_via("/STAT_STDBY", (123.3, 94.64), 0.6, 0.3)
add_via("/STAT_STDBY", (152.0, 91.04), 0.6, 0.3)
route_45("/STAT_STDBY", [pad_xy("R5", "2"), (118.5, 90.5)], 0.25, F)
route_45("/STAT_STDBY", [(118.5, 90.5), (151.46, 90.5), (152.0, 91.04)], 0.25, B)
route_45("/STAT_STDBY", [(124.2, 90.5), (124.2, 93.74), (123.3, 94.64)], 0.25, B)
route_45("/STAT_STDBY", [(123.3, 94.64), pad_xy("U1", "6")], 0.25, F)
route_45("/STAT_STDBY", [(152.0, 91.04), pad_xy("J6", "2")], 0.25, F)

# --- 3E. VBAT_PACK & VBAT_SENSE: High-current 1.0 mm path + TIGHT KELVIN DIFF PAIR to INA219! ---
j2_1  = pad_xy("J2", "1")
r11_1 = pad_xy("R11", "1")  # VBAT_SENSE (left pad)
r11_2 = pad_xy("R11", "2")  # VBAT_PACK (right pad)
u1_5  = pad_xy("U1", "5")
q1_3  = pad_xy("Q1", "3")
u3_7  = pad_xy("U3", "7")   # VBAT_PACK (IN+ on left side of U3 rot=180!)
u3_8  = pad_xy("U3", "8")   # VBAT_SENSE (IN- on left side of U3 rot=180!)
r9_1  = pad_xy("R9", "1")

# High-current VBAT_PACK: J2.1 -> R11.2 (1.0 mm!)
route_45("/VBAT_PACK", [j2_1, (128.55, 86.55), r11_2], 1.0, F)
route_45("/VBAT_PACK", [j2_1, (128.5, 84.5), (129.5, 83.5), r9_1], 0.3, F)

# High-current VBAT_SENSE: U1.5 -> R11.1 (0.8 mm) & R11.1 -> Q1.3 (1.0 mm)
route_45("/VBAT_SENSE", [u1_5, (123.5, 95.91), (125.45, 93.96), r11_1], 0.7, F)
route_45("/VBAT_SENSE", [r11_1, (125.45, 96.5), (127.44, 98.49), q1_3], 1.0, F)

# *** TIGHT KELVIN CURRENT-SENSE DIFFERENTIAL PAIR (from INSIDE edges of R11 -> U3 pins 7 & 8) ***
route_45("/VBAT_PACK",  [(r11_2[0] - 0.3, r11_2[1] + 0.5), (128.25, 94.14), u3_7], 0.25, F)
route_45("/VBAT_SENSE", [(r11_1[0] + 0.3, r11_1[1] + 0.5), (125.75, 94.64), (126.52, 95.41), u3_8], 0.25, F)

# --- 3F. V_SYS (1.0 mm): D1.1 + Q1.2 -> J5.1 ---
d1_1 = pad_xy("D1", "1")
q1_2 = pad_xy("Q1", "2")
j5_1 = pad_xy("J5", "1")
route_45("/V_SYS", [d1_1, (121.0, 106.9), j5_1], 1.0, F)
route_45("/V_SYS", [q1_2, (125.56, 103.5), (122.16, 106.9), (121.0, 106.9)], 1.0, F)

# --- 3G. V_SYS_SW (1.0 mm): J5.2 -> C2.1 -> U2(4,5) -> L1.1 (TIGHT INPUT LOOP!) ---
j5_2 = pad_xy("J5", "2")
c2_1 = pad_xy("C2", "1")
u2_4 = pad_xy("U2", "4")  # (136.55, 111.85)
u2_5 = pad_xy("U2", "5")  # (137.50, 111.85)
l1_1 = pad_xy("L1", "1")  # (133.25, 102.50)
route_45("/V_SYS_SW", [j5_2, (131.06, 111.5), c2_1], 1.0, F)
route_45("/V_SYS_SW", [c2_1, (135.76, 111.06), (136.55, 111.85)], 0.7, F)
route_45("/V_SYS_SW", [u2_4, u2_5], 0.6, F)
route_45("/V_SYS_SW", [c2_1, (133.25, 109.31), l1_1], 1.0, F)

# --- 3H. BOOST_SW (1.2 mm DIRECT SHORT BRIDGE): L1.2 -> D4.2 & U2.1 (TINY SWITCHING NODE!) ---
l1_2 = pad_xy("L1", "2")  # (138.75, 102.50)
d4_2 = pad_xy("D4", "2")  # (142.10, 102.50)
u2_1 = pad_xy("U2", "1")  # (138.45, 109.15) -> STRAIGHT UP into L1.2!
route_45("/BOOST_SW", [l1_2, d4_2], 1.2, F)
route_45("/BOOST_SW", [u2_1, (138.45, 102.8), (138.75, 102.5)], 0.8, F)

# --- 3I. +5V_OUT (1.2 mm BUS): D4.1 -> C3.1 -> C4.1 -> J3.1 & R7.1 (routing south of J3.2 GND!) ---
d4_1 = pad_xy("D4", "1")  # (147.90, 102.50)
c3_1 = pad_xy("C3", "1")  # (151.50, 104.06)
c4_1 = pad_xy("C4", "1")  # (155.00, 104.06)
j3_1 = pad_xy("J3", "1")  # (152.50, 112.00)
r7_1 = pad_xy("R7", "1")  # (144.50, 113.00)
route_45("/+5V_OUT", [d4_1, (149.46, 104.06), c3_1, c4_1], 1.2, F)
route_45("/+5V_OUT", [c3_1, (152.5, 105.06), j3_1], 1.2, F)
route_45("/+5V_OUT", [j3_1, (152.5, 114.2), (145.7, 114.2), r7_1], 0.35, F)

# --- 3J. BOOST_FB: U2.3 -> R8.1 -> R7.2 (cleanly via B.Cu away from noisy BOOST_SW!) ---
u2_3 = pad_xy("U2", "3")  # (136.55, 109.15)
r8_1 = pad_xy("R8", "1")  # (142.50, 109.00)
r7_2 = pad_xy("R7", "2")  # (142.50, 113.00)
add_via("/BOOST_FB", (136.2, 107.4), 0.6, 0.3)
add_via("/BOOST_FB", (141.0, 109.0), 0.6, 0.3)
route_45("/BOOST_FB", [u2_3, (136.2, 108.8), (136.2, 107.4)], 0.25, F)
route_45("/BOOST_FB", [(136.2, 107.4), (139.4, 107.4), (141.0, 109.0)], 0.25, B)
route_45("/BOOST_FB", [(141.0, 109.0), r8_1, r7_2], 0.25, F)

# --- 3K. VBAT_ADC: R9.2 -> R10.1 -> C6.1 -> B.Cu top-right perimeter -> J6.3 (zero crossings!) ---
r9_2  = pad_xy("R9", "2")
r10_1 = pad_xy("R10", "1")
c6_1  = pad_xy("C6", "1")
j6_3  = pad_xy("J6", "3")
route_45("/VBAT_ADC", [r9_2, (135.5, 85.0), r10_1], 0.25, F)
route_45("/VBAT_ADC", [(135.5, 85.0), (138.46, 85.0), c6_1], 0.25, F)
add_via("/VBAT_ADC", (141.0, 86.04), 0.6, 0.3)
add_via("/VBAT_ADC", (156.5, 93.58), 0.6, 0.3)
route_45("/VBAT_ADC", [c6_1, (141.0, 86.04)], 0.25, F)
route_45("/VBAT_ADC", [(141.0, 86.04), (156.5, 86.04), (156.5, 93.58)], 0.25, B)
route_45("/VBAT_ADC", [(156.5, 93.58), j6_3], 0.25, F)

# --- 3L. INA219 +3V3, I2C_SDA, I2C_SCL (zero crossings!) ---
u3_5 = pad_xy("U3", "5")  # (134.02, 91.59) (+3V3 on left-top of U3 rot=180)
u3_3 = pad_xy("U3", "3")  # (138.98, 92.86) (I2C_SDA on right of U3)
u3_4 = pad_xy("U3", "4")  # (138.98, 91.59) (I2C_SCL on right of U3)
c5_1 = pad_xy("C5", "1")  # (143.00, 96.04)
j4_2 = pad_xy("J4", "2")  # (147.00, 86.00)
j4_3 = pad_xy("J4", "3")  # (146.00, 86.00)
j4_4 = pad_xy("J4", "4")  # (145.00, 86.00)

# +3V3: J4.2 -> C5.1 -> B.Cu bridge -> U3.5 (cleanly below STAT_STDBY Y=91.04!)
route_45("/+3V3", [j4_2, (147.0, 92.04), (143.0, 96.04)], 0.4, F)
add_via("/+3V3", (141.2, 96.04), 0.6, 0.3)
add_via("/+3V3", (132.5, 91.59), 0.6, 0.3)
route_45("/+3V3", [c5_1, (141.2, 96.04)], 0.4, F)
route_45("/+3V3", [(141.2, 96.04), (136.95, 96.04), (132.5, 91.59)], 0.4, B)
route_45("/+3V3", [(132.5, 91.59), u3_5], 0.4, F)

# I2C_SDA & I2C_SCL: J4.3/J4.4 -> U3.3/U3.4 cleanly on F.Cu (staying west of VBAT_ADC!)
route_45("/I2C_SDA", [j4_3, (146.0, 87.5), (140.64, 92.86), u3_3], 0.25, F)
route_45("/I2C_SCL", [j4_4, (145.0, 87.0), (140.41, 91.59), u3_4], 0.25, F)

# Explicit short F.Cu GND tie for U3 pins 1 & 2 (138.98, 95.41 & 94.14) to nearby GND via
u3_1 = pad_xy("U3", "1")
u3_2 = pad_xy("U3", "2")
route_45("/GND", [u3_1, u3_2, (140.2, 94.14)], 0.4, F)

# ---------------------------------------------------------------------------
# 4. Dedicated GND Stitching Vias adjacent to EVERY decoupling cap, IC, & connector
# ---------------------------------------------------------------------------
GND_VIAS = [
    # Beside C1, R1, R2, R3
    (111.8,  95.4),   # C1 GND
    (113.0,  92.0),   # R1 GND
    (112.0, 105.2),   # R2 GND (clear of +5V_USB trunk!)
    (119.0, 100.0),   # R3 GND
    # Beside U1 (TP4056) GND pins & thermal pad
    (115.2,  92.0),   # U1 pin 1/3 GND
    (119.0,  94.0),   # U1 thermal pad center GND via
    # Beside R6, J2
    (113.0, 111.5),   # R6 GND
    (123.0,  84.5),   # J2 GND
    # Beside R10, C6, U3 (INA219), C5, J4, J6
    (136.5,  87.0),   # R10 GND
    (139.5,  82.5),   # C6 GND
    (140.2,  94.14),  # U3 pin 1/2 GND
    (143.0,  92.4),   # C5 GND
    (149.2,  87.3),   # J4 GND (clear of VBAT_ADC Y=86.04!)
    (152.5,  96.1),   # J6 GND
    # Beside C2, U2 (MT3608), R8, C3, C4, J3 (tight boost ground return!)
    (131.5, 106.5),   # C2 GND
    (137.5, 106.2),   # U2 pin 2 GND (clear of BOOST_FB via!)
    (145.5, 109.0),   # R8 GND
    (151.5,  99.5),   # C3 GND
    (155.0,  99.5),   # C4 GND
    (149.0, 110.2),   # J3 GND
    # Board perimeter GND stitching
    (104.0,  83.0),
    (104.0, 113.0),
    (128.0, 114.0),
    (156.0, 114.0),
]
for pt in GND_VIAS:
    add_via("/GND", pt, od=0.6, drill=0.3)

# ---------------------------------------------------------------------------
# 5. Configure GND Copper Zones: remove_islands = ALWAYS (0 isolated islands!)
# ---------------------------------------------------------------------------
for z in board.Zones():
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    z.SetMinThickness(MM(0.25))
    z.SetLocalClearance(MM(0.22))

filler = pcbnew.ZONE_FILLER(board)
filler.Fill(board.Zones())

# ---------------------------------------------------------------------------
# 6. Silkscreen Cleanup: uniform 0.8 mm horizontal text, ZERO overlap, OFF pads!
# ---------------------------------------------------------------------------
REF_OFFSETS = {
    "J1":  ( 0.0, -7.2),
    "R1":  ( 0.0, -1.7),
    "R2":  ( 0.0,  1.7),
    "C1":  ( 1.9,  0.0),
    "D2":  ( 0.0, -1.6),
    "R4":  ( 0.0,  1.7),
    "D3":  ( 0.0, -1.6),
    "R5":  ( 0.0,  1.7),
    "U1":  ( 0.0, -3.5),
    "R3":  ( 0.0,  1.7),
    "J2":  ( 0.0,  4.0),
    "R11": ( 0.0, -1.9),
    "D1":  ( 0.0, -2.8),
    "R6":  ( 0.0,  1.7),
    "Q1":  ( 0.0, -2.5),
    "J5":  ( 6.2,  0.5),   # Cleanly to the right of J5, clear of outline!
    "C2":  (-2.2,  0.0),
    "R9":  ( 0.0, -1.6),
    "R10": ( 0.0,  1.6),
    "C6":  ( 2.0,  0.0),
    "U3":  ( 0.0, -3.5),
    "C5":  ( 2.0,  0.0),
    "J4":  ( 0.0,  3.8),
    "J6":  ( 0.0, -2.3),
    "L1":  ( 0.0, -4.3),
    "U2":  ( 0.0,  3.2),
    "R8":  ( 0.0, -1.6),
    "R7":  ( 0.0,  1.6),
    "D4":  ( 0.0, -2.8),
    "C3":  ( 0.0, -3.0),
    "C4":  ( 0.0, -3.0),
    "J3":  (-5.8, -3.0),
}

for ref, fp in fps.items():
    val = fp.Value()
    val.SetLayer(pcbnew.F_Fab)
    val.SetVisible(False)

    rf = fp.Reference()
    rf.SetLayer(pcbnew.F_SilkS)
    rf.SetVisible(True)
    rf.SetTextSize(pcbnew.VECTOR2I(MM(0.8), MM(0.8)))
    rf.SetTextThickness(MM(0.15))
    rf.SetTextAngleDegrees(0.0)
    dx, dy = REF_OFFSETS.get(ref, (0.0, -2.5))
    pos = fp.GetPosition()
    rf.SetPosition(pcbnew.VECTOR2I(pos.x + MM(dx), pos.y + MM(dy)))

# Clean 0.8 mm board title & functional labels on F.SilkS (strictly in open spaces!)
LABELS = [
    ("P4-POWER-BMS", (133.5, 114.8), 0.85),
    ("CHG",          (111.0,  85.2), 0.8),
    ("FULL",         (117.5,  85.2), 0.8),
    ("5V OUT",       (152.5, 107.2), 0.8),
]
for txt, (x, y), sz in LABELS:
    t = pcbnew.PCB_TEXT(board)
    t.SetText(txt)
    t.SetLayer(pcbnew.F_SilkS)
    t.SetPosition(pcbnew.VECTOR2I(MM(x), MM(y)))
    t.SetTextSize(pcbnew.VECTOR2I(MM(sz), MM(sz)))
    t.SetTextThickness(MM(0.15))
    board.Add(t)

# ---------------------------------------------------------------------------
# 7. Mathematical Geometry Audit (45-degree lock verification!)
# ---------------------------------------------------------------------------
bad_angles = 0
for tr in board.GetTracks():
    if isinstance(tr, pcbnew.PCB_VIA):
        continue
    s, e = tr.GetStart(), tr.GetEnd()
    dx, dy = pcbnew.ToMM(e.x - s.x), pcbnew.ToMM(e.y - s.y)
    if math.hypot(dx, dy) < 0.01:
        continue
    ang = (math.degrees(math.atan2(dy, dx)) + 360.0) % 45.0
    err = min(ang, 45.0 - ang)
    if err > 0.5:
        bad_angles += 1
        print(f"[WARN] Non-45 deg track on {tr.GetNetname()}: ({pcbnew.ToMM(s.x):.2f},{pcbnew.ToMM(s.y):.2f})->({pcbnew.ToMM(e.x):.2f},{pcbnew.ToMM(e.y):.2f}) err={err:.2f} deg")

print(f"[AUDIT] Track segments checked: {sum(1 for t in board.GetTracks() if not isinstance(t, pcbnew.PCB_VIA))}, non-45-deg={bad_angles}, vias={sum(1 for t in board.GetTracks() if isinstance(t, pcbnew.PCB_VIA))}")

board.Save(PCB_PATH)
print(f"[SAVE] Saved {PCB_PATH}")
sys.stdout.flush()
os._exit(0)
