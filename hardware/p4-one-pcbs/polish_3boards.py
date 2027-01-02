#!/usr/bin/env python3
"""
Production-grade 45-degree locked routing, wide power trunks, GND stitching,
island removal, and silkscreen cleanup for:
  1. p4_enc_bot
  2. p4_fader_dual
  3. p4_waveshare_hat
"""
import math
import os
import sys
import pcbnew

ROOT = os.path.dirname(os.path.abspath(__file__))
MM = pcbnew.FromMM
F = pcbnew.F_Cu
B = pcbnew.B_Cu


def pad_xy(fps, ref, num):
    for p in fps[ref].Pads():
        if p.GetNumber() == str(num):
            pos = p.GetPosition()
            return (pcbnew.ToMM(pos.x), pcbnew.ToMM(pos.y))
    raise KeyError(f"{ref}.{num} not found")


def add_seg(board, nets, netname, p1, p2, width_mm, layer=F):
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


def add_via(board, nets, netname, pt, od=0.6, drill=0.3):
    v = pcbnew.PCB_VIA(board)
    v.SetNet(nets[netname])
    v.SetPosition(pcbnew.VECTOR2I(MM(pt[0]), MM(pt[1])))
    v.SetWidth(MM(od))
    v.SetDrill(MM(drill))
    v.SetViaType(pcbnew.VIATYPE_THROUGH)
    board.Add(v)


def route_45(board, nets, netname, pts, width_mm, layer=F, chamfer=0.45):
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
        dot = (v1[0] * v2[0] + v1[1] * v2[1]) / (l1 * l2)
        if abs(dot) < 0.05:
            c = min(chamfer, l1 * 0.4, l2 * 0.4)
            if c >= 0.15:
                q1 = (p_curr[0] - v1[0] / l1 * c, p_curr[1] - v1[1] / l1 * c)
                q2 = (p_curr[0] + v2[0] / l2 * c, p_curr[1] + v2[1] / l2 * c)
                final_pts.append(q1)
                final_pts.append(q2)
                continue
        final_pts.append(p_curr)
    final_pts.append(expanded[-1])

    for a, b in zip(final_pts, final_pts[1:]):
        add_seg(board, nets, netname, a, b, width_mm, layer)


def clean_zones_and_silk(board, ref_offsets, labels):
    for z in board.Zones():
        z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
        z.SetMinThickness(MM(0.25))
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())

    for drw in list(board.GetDrawings()):
        if isinstance(drw, pcbnew.PCB_TEXT):
            board.Delete(drw)

    for fp in board.GetFootprints():
        ref = fp.GetReference()
        val = fp.Value()
        val.SetLayer(pcbnew.F_Fab)
        val.SetVisible(False)
        rf = fp.Reference()
        rf.SetLayer(pcbnew.F_SilkS)
        rf.SetMirrored(False)
        if ref.startswith("H"):
            rf.SetVisible(False)
            continue
        rf.SetVisible(True)
        rf.SetTextSize(pcbnew.VECTOR2I(MM(0.8), MM(0.8)))
        rf.SetTextThickness(MM(0.15))
        rf.SetTextAngleDegrees(0.0)
        if ref in ref_offsets:
            dx, dy = ref_offsets[ref]
            pos = fp.GetPosition()
            rf.SetPosition(pcbnew.VECTOR2I(pos.x + MM(dx), pos.y + MM(dy)))

    for txt, (x, y), sz in labels:
        t = pcbnew.PCB_TEXT(board)
        t.SetText(txt)
        t.SetLayer(pcbnew.F_SilkS)
        t.SetPosition(pcbnew.VECTOR2I(MM(x), MM(y)))
        t.SetTextSize(pcbnew.VECTOR2I(MM(sz), MM(sz)))
        t.SetTextThickness(MM(0.15))
        board.Add(t)


def audit_board(board, name):
    segs = [t for t in board.GetTracks() if not isinstance(t, pcbnew.PCB_VIA)]
    vias = [t for t in board.GetTracks() if isinstance(t, pcbnew.PCB_VIA)]
    bad = 0
    for tr in segs:
        s, e = tr.GetStart(), tr.GetEnd()
        dx, dy = pcbnew.ToMM(e.x - s.x), pcbnew.ToMM(e.y - s.y)
        if math.hypot(dx, dy) < 0.01:
            continue
        ang = (math.degrees(math.atan2(dy, dx)) + 360.0) % 45.0
        if min(ang, 45.0 - ang) > 0.5:
            bad += 1
    print(f"[{name:16s}] segs={len(segs):3d} | non-45={bad:2d} | vias={len(vias):2d}")


# ===========================================================================
# 1. p4_enc_bot: widen +3V3, clean GND stitching vias, remove islands, silk
# ===========================================================================
def polish_enc_bot():
    path = os.path.join(ROOT, "p4_enc_bot", "p4_enc_bot.kicad_pcb")
    board = pcbnew.LoadBoard(path)
    nets = {n.GetNetname(): n for n in board.GetNetsByName().values()}
    # Remove any previously added stitching vias so re-runs are idempotent
    for tr in list(board.GetTracks()):
        if isinstance(tr, pcbnew.PCB_VIA):
            p = tr.GetPosition()
            x, y = pcbnew.ToMM(p.x), pcbnew.ToMM(p.y)
            if tr.GetNetname() == "/GND" or (abs(y - 104.5) < 0.2 and x in (120.0, 145.0, 178.0)):
                board.Delete(tr)
    for tr in board.GetTracks():
        if not isinstance(tr, pcbnew.PCB_VIA) and tr.GetNetname() == "/+3V3":
            if pcbnew.ToMM(tr.GetWidth()) < 0.6:
                tr.SetWidth(MM(0.6))
    # GND stitching vias cleanly in open spaces (clear of B.Cu buses & +3V3 Y=104.5!)
    for pt in [(92.0, 92.0), (105.0, 92.0), (145.0, 100.2),
               (178.0, 100.2), (207.5, 92.0), (207.5, 100.2)]:
        add_via(board, nets, "/GND", pt, 0.6, 0.3)

    ref_off = {
        "C1": (0.0, -1.6),
        "J1": (5.0, -4.0),
        "J2": (5.0, -4.0),
        "J3": (5.0, -4.0),
        "J4": (5.0, -4.0),
        "J5": (0.0, -3.4),
    }
    labels = [("P4-ENC-BOT", (150.0, 92.0), 0.9)]
    clean_zones_and_silk(board, ref_off, labels)
    audit_board(board, "p4_enc_bot")
    board.Save(path)


# ===========================================================================
# 2. p4_fader_dual: complete hand-route (3 nets!), 0.6 mm +3V3, GND stitching
# ===========================================================================
def polish_fader_dual():
    path = os.path.join(ROOT, "p4_fader_dual", "p4_fader_dual.kicad_pcb")
    board = pcbnew.LoadBoard(path)
    fps = {fp.GetReference(): fp for fp in board.GetFootprints()}
    nets = {n.GetNetname(): n for n in board.GetNetsByName().values()}

    for tr in list(board.GetTracks()):
        board.Delete(tr)

    rv1_3 = pad_xy(fps, "RV1", "3")  # (117.35, 68.5)
    rv2_3 = pad_xy(fps, "RV2", "3")  # (143.35, 68.5)
    c1_1  = pad_xy(fps, "C1", "1")   # (126.46, 78.0)
    j1_1  = pad_xy(fps, "J1", "1")   # (127.5,  88.0)
    j3_1  = pad_xy(fps, "J3", "1")   # (103.5, 101.44)
    j2_1  = pad_xy(fps, "J2", "1")   # (127.5, 118.0)
    c2_1  = pad_xy(fps, "C2", "1")   # (126.46, 132.0)

    # /+3V3 (0.6 mm spine on F.Cu along X=124.5)
    route_45(board, nets, "/+3V3", [rv1_3, rv2_3], 0.6, F)
    route_45(board, nets, "/+3V3", [(124.5, 68.5), (124.5, 78.0), c1_1], 0.6, F)
    route_45(board, nets, "/+3V3", [(124.5, 78.0), (124.5, 88.0), j1_1], 0.6, F)
    route_45(board, nets, "/+3V3", [(124.5, 88.0), (124.5, 101.44), j3_1], 0.6, F)
    route_45(board, nets, "/+3V3", [(124.5, 101.44), (124.5, 118.0), j2_1], 0.6, F)
    route_45(board, nets, "/+3V3", [(124.5, 118.0), (124.5, 132.0), c2_1], 0.6, F)

    # /FADER1_WIPER (0.35 mm on F.Cu west of +3V3 spine: J3.2 -> RV1.2, + B.Cu to J1.2 -> ZERO crossing!)
    j1_2  = pad_xy(fps, "J1", "2")   # (127.5,  86.0)
    j3_2  = pad_xy(fps, "J3", "2")   # (103.5, 103.98)
    rv1_2 = pad_xy(fps, "RV1", "2")  # (113.85, 142.0)
    route_45(board, nets, "/FADER1_WIPER", [j3_2, (113.85, 103.98), rv1_2], 0.35, F)
    route_45(board, nets, "/FADER1_WIPER", [j1_2, (113.85, 86.0), (113.85, 103.98)], 0.35, B)
    add_via(board, nets, "/FADER1_WIPER", (113.85, 103.98), 0.6, 0.3)

    # /FADER2_WIPER (0.35 mm strictly on B.Cu: J3.3 -> J2.2 -> RV2.2, stays south of Y=106.5 -> ZERO crossing!)
    j2_2  = pad_xy(fps, "J2", "2")   # (127.5, 116.0)
    j3_3  = pad_xy(fps, "J3", "3")   # (103.5, 106.52)
    rv2_2 = pad_xy(fps, "RV2", "2")  # (139.85, 142.0)
    route_45(board, nets, "/FADER2_WIPER", [j3_3, (120.0, 106.52), (120.0, 116.0), j2_2], 0.35, B)
    route_45(board, nets, "/FADER2_WIPER", [j2_2, (139.85, 116.0), rv2_2], 0.35, B)

    # Dedicated GND stitching vias beside C1, C2, J1, J2, J3, RV1, RV2 & perimeter
    for pt in [(130.5, 78.0), (130.5, 132.0), (130.5, 84.0), (130.5, 114.0),
               (106.5, 109.1), (109.0, 142.0), (135.0, 142.0),
               (104.0, 75.0), (145.0, 75.0), (104.0, 132.0), (145.0, 132.0)]:
        add_via(board, nets, "/GND", pt, 0.6, 0.3)

    ref_off = {
        "C1":  (0.0, -1.8),
        "C2":  (0.0,  1.8),
        "J1":  (3.8, -2.0),
        "J2":  (3.8, -2.0),
        "J3":  (0.0, -3.6),
        "RV1": (-3.0, -37.0),
        "RV2": (-3.0, -37.0),
    }
    labels = [("P4-FADER-DUAL", (124.75, 65.5), 0.9)]
    clean_zones_and_silk(board, ref_off, labels)
    audit_board(board, "p4_fader_dual")
    board.Save(path)


# ===========================================================================
# 3. p4_waveshare_hat: clean non-crossing 45-deg channel router for all 16 nets!
#    J1 top row = Y=97.06, bottom row = Y=99.60 (pitch 2.54 mm).
#    ALL horizontal buses stay strictly in Y=[87.0..95.8] or Y=[101.2..103.2]
#    so NO track ever cuts across J1 PTH pads!
# ===========================================================================
def polish_waveshare_hat():
    path = os.path.join(ROOT, "p4_waveshare_hat", "p4_waveshare_hat.kicad_pcb")
    board = pcbnew.LoadBoard(path)
    fps = {fp.GetReference(): fp for fp in board.GetFootprints()}
    nets = {n.GetNetname(): n for n in board.GetNetsByName().values()}

    for tr in list(board.GetTracks()):
        board.Delete(tr)

    # 1. High-current +5V_EXT & +5V_HAT (1.2 mm on F.Cu!)
    j3_1 = pad_xy(fps, "J3", "1")   # (104.2,  84.5)
    d1_2 = pad_xy(fps, "D1", "2")   # (104.3,  92.2)
    d1_1 = pad_xy(fps, "D1", "1")   # (110.1,  92.2)
    j1_2 = pad_xy(fps, "J1", "2")   # (102.37, 97.06)
    j1_4 = pad_xy(fps, "J1", "4")   # (104.91, 97.06)
    route_45(board, nets, "/+5V_EXT", [j3_1, (104.3, 84.6), d1_2], 1.2, F)
    route_45(board, nets, "/+5V_HAT", [d1_1, (110.1, 94.8), (104.91, 94.8), j1_4], 1.2, F)
    route_45(board, nets, "/+5V_HAT", [j1_4, j1_2], 1.0, F)

    # 2. +3V3 (0.6 mm: B.Cu bottom bus Y=103.0 from J1.1 to J1.17, up at X=113.8 to NORTH EDGE Y=81.4 -> J2.14 & J4.2!)
    #    Keeping +3V3 at Y=81.4 (above J2/J4) means ZERO J2 signal lines ever cross +3V3!
    j1_1  = pad_xy(fps, "J1", "1")   # (102.37, 99.6)
    j1_17 = pad_xy(fps, "J1", "17")  # (122.69, 99.6)
    c3_1  = pad_xy(fps, "C3", "1")   # (114.46, 92.2)
    j2_14 = pad_xy(fps, "J2", "14")  # (119.0,  86.25)
    j4_2  = pad_xy(fps, "J4", "2")   # (142.0,  85.6)

    # X=113.80 is exact midpoint between J1.10 (112.53) and J1.12 (115.07), use 0.4 mm between pins, 0.6 mm elsewhere!
    add_via(board, nets, "/+3V3", (113.8, 92.2), 0.7, 0.35)
    add_via(board, nets, "/+3V3", (118.4, 87.6), 0.7, 0.35)
    add_via(board, nets, "/+3V3", (142.0, 87.4), 0.7, 0.35)
    route_45(board, nets, "/+3V3", [j1_1, (102.37, 103.0), (122.69, 103.0), j1_17], 0.6, B)
    route_45(board, nets, "/+3V3", [(113.8, 103.0), (113.8, 95.5)], 0.35, B)
    route_45(board, nets, "/+3V3", [(113.8, 95.5), (113.8, 81.4)], 0.45, B)
    route_45(board, nets, "/+3V3", [(113.8, 81.4), (145.5, 81.4), (145.5, 87.4), (142.0, 87.4)], 0.6, B)
    route_45(board, nets, "/+3V3", [(113.8, 92.2), c3_1], 0.6, F)
    route_45(board, nets, "/+3V3", [(118.4, 81.4), (118.4, 87.6)], 0.5, B)
    route_45(board, nets, "/+3V3", [(118.4, 87.6), (119.0, 87.0), j2_14], 0.5, F)
    route_45(board, nets, "/+3V3", [(142.0, 87.4), j4_2], 0.5, F)

    # 3. I2C_SDA (J1.3 -> J2.12 -> J4.3) & I2C_SCL (J1.5 -> J2.11 -> J4.4)
    #    - J1.3/J1.5 -> J2.12/J2.11 cleanly on F.Cu (SDA inner Y=101.4/X=111.26, SCL outer Y=102.2/X=113.8 -> ZERO crossing!)
    #    - J2.12/J2.11 -> J4.3/J4.4 cleanly on B.Cu along NORTH edge Y=82.2/Y=83.0 (north of J2 pins -> ZERO crossing with FADER/HTTM!)
    j1_3  = pad_xy(fps, "J1", "3")   # (104.91, 99.6)
    j1_5  = pad_xy(fps, "J1", "5")   # (107.45, 99.6)
    j2_12 = pad_xy(fps, "J2", "12")  # (121.0,  86.25)
    j2_11 = pad_xy(fps, "J2", "11")  # (122.0,  86.25)
    j4_3  = pad_xy(fps, "J4", "3")   # (141.0,  85.6)
    j4_4  = pad_xy(fps, "J4", "4")   # (140.0,  85.6)

    add_via(board, nets, "/I2C_SDA", (120.2, 89.2), 0.6, 0.3)
    add_via(board, nets, "/I2C_SDA", (121.0, 87.4), 0.6, 0.3)
    add_via(board, nets, "/I2C_SDA", (141.0, 87.4), 0.6, 0.3)
    route_45(board, nets, "/I2C_SDA", [j1_3, (104.91, 102.2), (113.8, 102.2), (113.8, 93.4), (117.6, 93.4), (117.6, 89.2), (120.2, 89.2)], 0.25, F)
    route_45(board, nets, "/I2C_SDA", [(120.2, 89.2), (120.2, 88.2), (121.0, 87.4), (121.0, 82.3), (141.0, 82.3), (141.0, 87.4)], 0.25, B)
    route_45(board, nets, "/I2C_SDA", [(121.0, 87.4), j2_12], 0.25, F)
    route_45(board, nets, "/I2C_SDA", [(141.0, 87.4), j4_3], 0.25, F)

    add_via(board, nets, "/I2C_SCL", (122.0, 87.6), 0.6, 0.3)
    add_via(board, nets, "/I2C_SCL", (140.0, 87.4), 0.6, 0.3)
    route_45(board, nets, "/I2C_SCL", [j1_5, (107.45, 101.4), (111.26, 101.4), (111.26, 95.8), (112.3, 94.76), (112.3, 88.4), (121.2, 88.4), (122.0, 87.6), j2_11], 0.25, F)
    route_45(board, nets, "/I2C_SCL", [(122.0, 87.6), (122.0, 83.1), (140.0, 83.1), (140.0, 87.4)], 0.25, B)
    route_45(board, nets, "/I2C_SCL", [(140.0, 87.4), j4_4], 0.25, F)

    # 4. FADER1 RC filter: J2.9 -> F.Cu Y=89.9 -> R1.1, R1.2 -> C1.1 -> F.Cu Y=94.5 -> B.Cu at X=116.34 -> J1.11
    route_45(board, nets, "/FADER1_RAW", [pad_xy(fps, "J2", "9"), (124.0, 89.9), (120.0, 89.9), pad_xy(fps, "R1", "1")], 0.25, F)
    route_45(board, nets, "/FADER1_ADC", [pad_xy(fps, "R1", "2"), pad_xy(fps, "C1", "1")], 0.25, F)
    add_via(board, nets, "/FADER1_ADC", (116.34, 94.5), 0.6, 0.3)
    route_45(board, nets, "/FADER1_ADC", [pad_xy(fps, "C1", "1"), (124.46, 94.5), (116.34, 94.5)], 0.25, F)
    route_45(board, nets, "/FADER1_ADC", [(116.34, 94.5), (116.34, 101.4), (115.07, 101.4), pad_xy(fps, "J1", "11")], 0.25, B)

    # 5. FADER2 RC filter: J2.8 -> F.Cu Y=89.9 -> R2.1, R2.2 -> C2.1 -> F.Cu Y=95.3 -> J1.12 (ZERO B.Cu use!)
    route_45(board, nets, "/FADER2_RAW", [pad_xy(fps, "J2", "8"), (125.0, 89.9), (129.5, 89.9), pad_xy(fps, "R2", "1")], 0.25, F)
    route_45(board, nets, "/FADER2_ADC", [pad_xy(fps, "R2", "2"), pad_xy(fps, "C2", "1")], 0.25, F)
    route_45(board, nets, "/FADER2_ADC", [pad_xy(fps, "C2", "1"), (133.96, 95.3), (115.07, 95.3), pad_xy(fps, "J1", "12")], 0.25, F)

    # 6. HTTM & MCP INT signals: ALL 7 drop to B.Cu immediately at Y=87.6 -> 7 strictly non-crossing parallel B.Cu lanes!
    # HTTM_SHIFT (J2.7 -> J1.7): B.Cu (126,87.6) -> (115.5,90.3) -> short F.Cu bridge over +3V3 to (113.0,90.3) -> B.Cu -> J1.7
    add_via(board, nets, "/HTTM_SHIFT", (126.0, 87.6), 0.6, 0.3)
    add_via(board, nets, "/HTTM_SHIFT", (115.5, 90.3), 0.6, 0.3)
    add_via(board, nets, "/HTTM_SHIFT", (113.0, 90.3), 0.6, 0.3)
    route_45(board, nets, "/HTTM_SHIFT", [pad_xy(fps, "J2", "7"), (126.0, 87.6)], 0.25, F)
    route_45(board, nets, "/HTTM_SHIFT", [(126.0, 87.6), (126.0, 90.3), (115.5, 90.3)], 0.25, B)
    route_45(board, nets, "/HTTM_SHIFT", [(115.5, 90.3), (113.0, 90.3)], 0.25, F)
    route_45(board, nets, "/HTTM_SHIFT", [(113.0, 90.3), (113.0, 91.4), (108.72, 95.68), (108.72, 101.2), (109.99, 101.2), pad_xy(fps, "J1", "7")], 0.25, B)

    # HTTM_MUTE (J2.6 -> J1.13 at 117.61, 99.6): B.Cu lane Y=91.3 -> X=118.88 -> Y=101.4 -> J1.13
    add_via(board, nets, "/HTTM_MUTE", (127.0, 87.6), 0.6, 0.3)
    route_45(board, nets, "/HTTM_MUTE", [pad_xy(fps, "J2", "6"), (127.0, 87.6)], 0.25, F)
    route_45(board, nets, "/HTTM_MUTE", [(127.0, 87.6), (127.0, 91.3), (118.88, 91.3), (118.88, 101.4), (117.61, 101.4), pad_xy(fps, "J1", "13")], 0.25, B)

    # HTTM_REC (J2.5 -> J1.15 at 120.15, 99.6): B.Cu lane Y=92.2 -> X=121.42 -> Y=101.4 -> J1.15
    add_via(board, nets, "/HTTM_REC", (128.0, 87.6), 0.6, 0.3)
    route_45(board, nets, "/HTTM_REC", [pad_xy(fps, "J2", "5"), (128.0, 87.6)], 0.25, F)
    route_45(board, nets, "/HTTM_REC", [(128.0, 87.6), (128.0, 92.2), (121.42, 92.2), (121.42, 101.4), (120.15, 101.4), pad_xy(fps, "J1", "15")], 0.25, B)

    # HTTM_PAUSE (J2.4 -> J1.16 at 120.15, 97.06): B.Cu lane Y=93.1 -> short F.Cu hop over HTTM_REC at X=121.42 -> B.Cu -> J1.16!
    add_via(board, nets, "/HTTM_PAUSE", (129.0, 87.6), 0.6, 0.3)
    add_via(board, nets, "/HTTM_PAUSE", (122.6, 93.4), 0.6, 0.3)
    add_via(board, nets, "/HTTM_PAUSE", (120.15, 93.4), 0.6, 0.3)
    route_45(board, nets, "/HTTM_PAUSE", [pad_xy(fps, "J2", "4"), (129.0, 87.6)], 0.25, F)
    route_45(board, nets, "/HTTM_PAUSE", [(129.0, 87.6), (129.0, 93.4), (122.6, 93.4)], 0.25, B)
    route_45(board, nets, "/HTTM_PAUSE", [(122.6, 93.4), (120.15, 93.4)], 0.25, F)
    route_45(board, nets, "/HTTM_PAUSE", [(120.15, 93.4), pad_xy(fps, "J1", "16")], 0.25, B)

    # HTTM_PLAY (J2.3 -> J1.18 at 122.69, 97.06): B.Cu lane Y=94.0 -> X=122.69 -> J1.18
    add_via(board, nets, "/HTTM_PLAY", (130.0, 87.6), 0.6, 0.3)
    route_45(board, nets, "/HTTM_PLAY", [pad_xy(fps, "J2", "3"), (130.0, 87.6)], 0.25, F)
    route_45(board, nets, "/HTTM_PLAY", [(130.0, 87.6), (130.0, 94.0), (122.69, 94.0), pad_xy(fps, "J1", "18")], 0.25, B)

    # INT_MCP2 (J2.2 -> J1.19 at 125.23, 99.6): B.Cu lane Y=94.8 -> X=126.5 -> Y=101.4 -> J1.19
    add_via(board, nets, "/INT_MCP2", (131.0, 87.6), 0.6, 0.3)
    route_45(board, nets, "/INT_MCP2", [pad_xy(fps, "J2", "2"), (131.0, 87.6)], 0.25, F)
    route_45(board, nets, "/INT_MCP2", [(131.0, 87.6), (131.0, 94.8), (126.5, 94.8), (126.5, 101.4), (125.23, 101.4), pad_xy(fps, "J1", "19")], 0.25, B)

    # INT_MCP1 (J2.1 -> J1.21 at 127.77, 99.6): B.Cu lane Y=95.6 -> X=129.04 -> Y=101.4 -> J1.21
    add_via(board, nets, "/INT_MCP1", (132.0, 87.6), 0.6, 0.3)
    route_45(board, nets, "/INT_MCP1", [pad_xy(fps, "J2", "1"), (132.0, 87.6)], 0.25, F)
    route_45(board, nets, "/INT_MCP1", [(132.0, 87.6), (132.0, 95.6), (129.04, 95.6), (129.04, 101.4), (127.77, 101.4), pad_xy(fps, "J1", "21")], 0.25, B)

    # Tie J1.14 (GND) directly into the main right-side F.Cu + B.Cu GND plane!
    route_45(board, nets, "/GND", [pad_xy(fps, "J1", "14"), (118.88, 98.33), (118.88, 102.3), (131.5, 102.3)], 0.35, F)

    # Dedicated GND stitching vias cleanly in open spots (ties every GND island solidly!)
    for pt in [(116.6, 91.5), (116.6, 85.0), (124.8, 96.1), (136.8, 92.2), (108.5, 84.5),
               (143.5, 86.2), (148.5, 92.0), (150.5, 83.0), (102.0, 89.0), (131.5, 102.3)]:
        add_via(board, nets, "/GND", pt, 0.6, 0.3)

    ref_off = {
        "C1": (0.0, -1.7),
        "C2": (0.0, -1.7),
        "C3": (0.0, -1.7),
        "R1": (0.0, -1.7),
        "R2": (0.0, -1.7),
        "D1": (0.0, -2.8),
        "J1": (0.0, -4.5),
        "J2": (0.0, -3.5),
        "J3": (0.0, -3.0),
        "J4": (0.0,  3.8),
    }
    labels = [("P4-WAVESHARE-HAT", (143.5, 91.5), 0.85)]
    clean_zones_and_silk(board, ref_off, labels)
    audit_board(board, "p4_waveshare_hat")
    board.Save(path)


if __name__ == "__main__":
    polish_enc_bot()
    polish_fader_dual()
    polish_waveshare_hat()
    sys.stdout.flush()
    os._exit(0)
