"""
P4-One Lite — Compact Single-Piece 7-inch Angled Desktop Synth Enclosure
Drops the left-half 6x EC11 matrix, 2x 92 mm faders, and 2x MCP23017 boards to create an
ultra-compact 204 x 165 x 44 mm single-piece enclosure that fits directly on 220x220 mm beds!

Authored strictly to cad-skill FDM DFM/DFA invariants (0.4 mm nozzle, unified M2.5x10 mm SHCS
+ heat-set inserts, 100% support-free, zero collisions, manifold STLs, full .FCStd assembly).

Layout (Front View, X = [-102 .. +102], Y = [-82.5 .. +82.5], Z = [0 .. 44]):
  - Front Panel (Z = 0..8):
      * 7" DSI LCD Type A w/ Touch (189.32 x 120.24 mm, R8) centered at (0.0, +11.5)
        with smooth 45-to-0 deg chamfered viewport & 0.85 mm/side drop-in glass pocket
      * 4x EC11 Rotary Encoders aligned symmetrically under screen (X = -51, -17, +17, +51, Y = -65.5)
      * Subtle engraved "P4-One Lite" badge centered on top bezel header (0.0, +69.0)
      * 2x 3D-printable Display Retention Bars locking the 7" LCD onto FrontBezel anchor bosses
  - Rear Console (Z = 8..44):
      * Waveshare ESP32-P4-WIFI6-DEV-KIT in Top-Right corner:
          -> Right Outer Wall (+X = +102): 4x USB-A Host + RJ45 Ethernet chunky-cable bay
          -> Top-Rear Wall    (+Y = +82.5): Unified Dual USB-C flared stadium + 3.5 mm Audio Jack
      * 835156 5000 mAh LiPo Battery in smooth puncture-free 64 x 53 mm bay (Left-Center)
      * TP4056 USB-C Charger in 6-DOF snug cradle on Left Outer Wall (-X = -102, Y = -34.0)
        with chunky-cable flared USB-C cutout + 2x 45-deg teardrop LED pinholes
      * M19 Push Button Power Switch on Top-Rear Wall (+Y = +82.5, X = -52.0)
      * Bulkhead SMA Wi-Fi Antenna on Top-Rear Wall (+Y = +82.5, X = -22.0) with D-flat + wrench pocket
      * 2x Symmetrical Detachable 25-degree Desktop Wedge Feet (X = +/-56.0, M2.5 bolt-on)

Run headlessly:
  freecad.cmd enclosure/build_p4_one_lite_enclosure.py
"""

import os
import math
import FreeCAD as App
import Part
import Mesh
import MeshPart

# ==============================================================================
# 1. PARAMETRIC CONSTANTS (FDM 0.4 mm Nozzle Multiples)
# ==============================================================================
NOZZLE = 0.4
WALL = 2.4                  # 6 perimeters
FLOOR_T = 2.4               # Rear floor
BEZEL_FACE_T = 2.0          # Front panel face thickness
XY_TOL = 0.3                # Global per-side clearance
TILT_DEG = 25.0             # Ergonomic desktop tilt

# Single-Piece Compact Envelope: 204.0 x 165.0 x 44.0 mm (fits 220x220 mm print bed directly!)
X_MIN = -102.0
X_MAX = 102.0
Y_MIN = -82.5
Y_MAX = 82.5
OUTER_W = X_MAX - X_MIN     # 204.0 mm
OUTER_H = Y_MAX - Y_MIN     # 165.0 mm
OUTER_CX = 0.0
OUTER_R = 10.0

SPLIT_Z = 8.0               # FrontBezel Z=[0..8], RearConsole Z=[8..44]
CAVITY_DEPTH = 44.0         # Z=0..44 mm (rear interior floor at Z = 41.6 mm)

# 7" DSI LCD Type A centered at X = 0.0, Y = +9.0 (clears dual-purpose Waveshare/Bezel pillar at Y=+74.2!)
DISP_CX = 0.0
DISP_CY = 9.0
DISP_W = 189.32
DISP_H = 120.24
DISP_R = 8.0
DISP_FIT_TOL = 0.85         # 191.02 x 121.94 mm, R8.85 glass pocket
DISP_ACTIVE_W = 155.00
DISP_ACTIVE_H = 88.00
DISP_GLASS_T = 1.70
DISP_FRAME_W = 168.50
DISP_FRAME_H = 93.25
DISP_FRAME_Z1 = 5.90
DISP_PCB_Z1 = 9.30
DISP_STANDOFF_Z1 = 14.80

# 7" Display Rear Retention Bars (2x identical bars at X = +/-70.0 mm; top anchor offset -11 mm X to clear P4 dual pillar!)
DISP_BAR_X = [-70.0, 70.0]
DISP_BAR_TOP_DX = -11.0
DISP_BAR_MNT_Y = [DISP_CY - 35.355, DISP_CY + 35.355]   # [-26.355, +44.355]
DISP_BAR_ANCHOR_Y = [-57.0, 76.4]
DISP_BAR_Z0 = BEZEL_FACE_T + DISP_STANDOFF_Z1           # 16.80 mm
DISP_BAR_T = 3.2                                        # Z = 16.8..20.0 mm
DISP_BAR_W = 10.0

# 4x EC11 Encoders aligned symmetrically beneath the 7" screen (strictly between the 2 display bars!)
EC11_HOLE_DIA = 7.4
EC11_BOT_XY = [(-51.0, -65.5), (-17.0, -65.5), (17.0, -65.5), (51.0, -65.5)]

# Unified M2.5 x 10 mm SHCS + Heat-Set Insert Hardware across ALL enclosure & foot screws!
M25_CLR_DIA = 2.7
M25_CB_DIA = 5.4
M25_PERIM_CLAMP_T = 5.5     # 5.5 mm clamp + 4.5 mm thread into insert = EXACT M2.5x10 mm SHCS
M25_CB_DEPTH = CAVITY_DEPTH - SPLIT_Z - M25_PERIM_CLAMP_T  # 30.5 mm counterbore
M25_INS_DIA = 3.6
M25_INS_DEPTH = 5.5
M25_BOSS_OD = 8.6           # 1.6 mm (4x 0.4 mm perimeters) radial wall around Ø5.4 mm tunnel

# 4x Standard Perimeter Bosses + 1x Dual-Purpose Waveshare/Bezel Clamping Pillar = 5x M2.5x10 mm SHCS total!
ALL_BOSS_XY = [
    (-94.2, -74.7),   # Bottom-Left corner
    ( 94.2, -74.7),   # Bottom-Right corner
    (-94.5,  75.0),   # Top-Left corner (0.67 mm clear of R8.85 glass pocket, 2.16 mm solid R10 outer skin!)
    ( -2.0,  76.8),   # Top-Center (between M19/SMA and Waveshare Dual USB-C)
]

# Waveshare ESP32-P4-WIFI6-DEV-KIT in TOP-RIGHT CORNER of RearConsole
P4_X0 = 11.5                # USB-A face at 11.5 + 86.65 = +98.15 (1.45 mm clear of Right Inner Wall +99.6)
P4_Y0 = 77.7                # Audio/USB-C edge at +78.65 (1.45 mm clear of Top Inner Wall +80.1)
P4_Z0 = 35.5                # PCB bottom at Z = 37.1; 4.5 mm standoffs to rear floor Z = 41.6
P4_DUAL_XY = (P4_X0 + 61.5, P4_Y0 - 3.5)   # (+73.0, +74.2) — dual-purpose Waveshare + FrontBezel M2.5x10 SHCS!

# 835156 5000 mAh LiPo Battery (56 x 51 x 8.3 mm, smooth bay 64 x 53 mm) in Left-Center
LIPO_CX = -60.0             # Bay X = [-92.0 .. -28.0] (39.5 mm clear of Waveshare P4!)
LIPO_CY = 20.0              # Bay Y = [-6.5 .. +46.5] (4.5 mm clear of M19, 9.5 mm clear of BMS!)
LIPO_Z_BOT = 41.2
LIPO_CELL_L = 56.0
LIPO_CELL_W = 51.0
LIPO_CELL_T = 8.3
LIPO_BAY_L = 64.0
LIPO_BAY_W = 53.0

# P4-POWER-BMS (58.0 x 36.0 x 1.6 mm) on Left Outer Wall (-X = -102.0), Y = -34.0 (0.4 mm clear of Left Inner Wall -99.6)
BMS_W = 58.0
BMS_H = 36.0
BMS_T = 1.6
TP_CX = -70.2                       # PCB X = [-99.2 .. -41.2]
TP_CY = -34.0                       # PCB Y = [-52.0 .. -16.0] (9.5 mm clear of LiPo bay!)
TP_Z_PCB = 34.0                     # 1.6 mm PCB Z = [34.0 .. 35.6], clears Z=36.0 Wedge Foot pad by 0.4 mm!
# P4-POWER-BMS Screwed Bridge Retainer + 2x M2.5 Brass Heat-Set Insert Pillars (straddling +/-Y of 36 mm PCB)
TP_PILLAR_DX = -10.0                # X = -80.2 (clears Left Foot X=-56 & Display Bar X=-70!)
TP_PILLAR_DY = 22.2                 # Y = -56.2, -11.8 -> 0.4 mm clear of 36.0 mm PCB
TP_PILLAR_OD = 7.6
TP_PILLAR_Z0 = 25.2                 # Clears tall 8.5 mm JST/inductor components on BMS PCB
TP_RET_T = 3.2
TP_RET_Z0 = TP_PILLAR_Z0 - TP_RET_T # 22.0 mm flat top face (prints upside-down on Z=0, 100% support-free!)
TP_RET_PAD_Z1 = TP_Z_PCB - 0.15     # 33.85 mm edge-clamp pads

# 1x DFRobot Gravity MCP23017 (DFR0626, 44.0 x 32.0 x 1.0 mm, R3.5, 2x Ø3.0 holes @ 25.0 mm pitch, 3.5 mm from +X edge)
# Centered cleanly at bottom-center (0.0, -53.0) between the 2 Wedge Feet (+/-48 mm), right beneath the 4x EC11 encoders!
MCP_W = 44.0
MCP_H = 32.0
MCP_R = 3.5
MCP_PCB_T = 1.0
MCP_HOLE_X = 18.5           # 44/2 - 3.5 = +18.5 mm (Gravity/IIC edge facing +X toward Waveshare P4)
MCP_HOLE_Y = 12.5           # 25.0 / 2 = +/-12.5 mm
MCP_Z_BOT = 37.1            # 4.5 mm standoffs off interior floor (Z = 41.6); 10.0 mm vertical clearance to 4x EC11s!
MCP_CX = 0.0
MCP_CY = -53.0              # Y = [-69.0 .. -37.0] (11 mm below speaker grille -26.0, 11.1 mm above bottom wall -80.1!)

# 2x Symmetrical Detachable 25-degree Desktop Wedge Feet (X = +/-56.0 mm -> 112 mm stance, ONE print part x2!)
FOOT_X = [-56.0, 56.0]      # Left pad X=[-64..-48] clears TP4056 backstop (-68.5) by 4.5 mm!
FOOT_W = 28.0
FOOT_Y0 = -75.0
FOOT_Y1 = 25.0
FOOT_Z_FRONT = CAVITY_DEPTH + 5.0           # 49.0 mm
FOOT_KEY_CY = -48.0
FOOT_KEY_W = 12.0
FOOT_KEY_L = 52.0
FOOT_KEY_DEPTH = 1.5
FOOT_BOLT_Y = [-68.0, -28.0]                # 2x M2.5x10 SHCS per foot

# M19 Push Button Power Switch on Top-Rear Wall (+Y = +82.5, X = -52.0)
BTN_M19_X = -52.0           # Body extends -Y to +51.0 (8.5 mm clear of LiPo bay wall +42.5)
BTN_M19_Y = Y_MAX
BTN_M19_Z = 28.0
BTN_M19_HOLE_DIA = 19.4

# Bulkhead SMA Wi-Fi Antenna Connector on Top-Rear Wall (+Y = +82.5, X = -22.0)
SMA_X = -22.0               # 30 mm from M19, 37+ mm from Waveshare Dual USB-C
SMA_Y = Y_MAX
SMA_Z = 26.0
SMA_HOLE_DIA = 6.65
SMA_DFLAT_W = 5.80
SMA_POCKET_DIA = 14.0
SMA_POCKET_DEPTH = 0.9

BASE_DIR = os.path.join(os.getcwd(), "enclosure")
OUT_DIR = os.path.join(BASE_DIR, "output", "p4-one-lite-pcb")
os.makedirs(OUT_DIR, exist_ok=True)
FONT_PATH = os.path.join(BASE_DIR, "fonts", "URWGothic-Demi.otf")

# Subtle Front-Panel Engraved Badge ("P4-One Lite") centered on Top Bezel Header (above 7" screen)
BADGE_TEXT = "P4-One Lite"
BADGE_CX = 0.0
BADGE_CY = 69.0             # Centered between top of active viewport (+56.0) and outer top edge (+82.5)
BADGE_DEPTH = 0.5


# ==============================================================================
# 2. GEOMETRY HELPERS
# ==============================================================================
def make_rounded_rect_wire(w, h, r, z0, cx=0.0, cy=0.0):
    hw, hh = w / 2.0, h / 2.0
    r = min(r, hw - 0.1, hh - 0.1)
    pts = [
        App.Vector(cx - hw + r, cy - hh, z0),
        App.Vector(cx + hw - r, cy - hh, z0),
        App.Vector(cx + hw,     cy - hh + r, z0),
        App.Vector(cx + hw,     cy + hh - r, z0),
        App.Vector(cx + hw - r, cy + hh, z0),
        App.Vector(cx - hw + r, cy + hh, z0),
        App.Vector(cx - hw,     cy + hh - r, z0),
        App.Vector(cx - hw,     cy - hh + r, z0),
    ]
    c_arcs = [
        App.Vector(cx + hw - r + r * 0.70710678, cy - hh + r - r * 0.70710678, z0),
        App.Vector(cx + hw - r + r * 0.70710678, cy + hh - r + r * 0.70710678, z0),
        App.Vector(cx - hw + r - r * 0.70710678, cy + hh - r + r * 0.70710678, z0),
        App.Vector(cx - hw + r - r * 0.70710678, cy - hh + r - r * 0.70710678, z0),
    ]
    edges = [
        Part.makeLine(pts[0], pts[1]),
        Part.Arc(pts[1], c_arcs[0], pts[2]).toShape(),
        Part.makeLine(pts[2], pts[3]),
        Part.Arc(pts[3], c_arcs[1], pts[4]).toShape(),
        Part.makeLine(pts[4], pts[5]),
        Part.Arc(pts[5], c_arcs[2], pts[6]).toShape(),
        Part.makeLine(pts[6], pts[7]),
        Part.Arc(pts[7], c_arcs[3], pts[0]).toShape(),
    ]
    return Part.Wire(edges)


def make_rounded_rect_prism(w, h, r, z0, dz, cx=0.0, cy=0.0):
    return Part.Face(make_rounded_rect_wire(w, h, r, z0, cx, cy)).extrude(App.Vector(0, 0, dz))


def make_chamfered_screen_cutout(w, h, r, cx, cy):
    """Smooth rounded-corner 45-to-0 deg chamfered screen window cutout (100% support-free face-down on Z=0)."""
    profile = [
        (-0.20, 1.40),
        (0.00,  1.20),
        (0.45,  0.75),
        (0.80,  0.43),
        (1.10,  0.20),
        (1.35,  0.06),
        (1.55,  0.00),
    ]
    wires = [make_rounded_rect_wire(w + 2.0 * off, h + 2.0 * off, r + off, z, cx, cy) for z, off in profile]
    loft = Part.makeLoft(wires, True, False)
    land = make_rounded_rect_prism(w, h, r, 1.45, BEZEL_FACE_T + 1.0, cx, cy)
    return loft.fuse(land)


def make_teardrop_x(radius, length, x0, cy, cz):
    cyl = Part.makeCylinder(radius, length, App.Vector(x0, cy, cz), App.Vector(1, 0, 0))
    k = radius * 0.70710678
    p1 = App.Vector(x0, cy - k, cz - k)
    p2 = App.Vector(x0, cy + k, cz - k)
    p3 = App.Vector(x0, cy, cz - radius * 1.41421356)
    tri = Part.Face(Part.makePolygon([p1, p2, p3, p1])).extrude(App.Vector(length, 0, 0))
    return cyl.fuse(tri)


def make_teardrop_y(radius, length, cx, y0, cz):
    cyl = Part.makeCylinder(radius, length, App.Vector(cx, y0, cz), App.Vector(0, 1, 0))
    k = radius * 0.70710678
    p1 = App.Vector(cx - k, y0, cz - k)
    p2 = App.Vector(cx + k, y0, cz - k)
    p3 = App.Vector(cx, y0, cz - radius * 1.41421356)
    tri = Part.Face(Part.makePolygon([p1, p2, p3, p1])).extrude(App.Vector(0, length, 0))
    return cyl.fuse(tri)


def make_engraved_label(text, cx, cy, z_face, depth=0.5, size=2.6, into_plus_z=True, mirror_x=False, rot_deg=0.0):
    """Crisp FDM-legible debossed text solid using discretized URWGothic-Demi.otf polygons (zero STL self-intersections)."""
    glyph_wires = Part.makeWireString(text, FONT_PATH, size, 0.45)
    solids = []
    ext_h = depth + 0.2
    for wlist in glyph_wires:
        if not wlist:
            continue
        faces = []
        for w in wlist:
            pts = w.discretize(Deflection=0.04)
            if len(pts) < 3:
                continue
            if (pts[0] - pts[-1]).Length > 1e-4:
                pts.append(pts[0])
            faces.append(Part.Face(Part.makePolygon(pts)))
        if not faces:
            continue
        faces.sort(key=lambda f: f.Area, reverse=True)
        g_face = faces[0]
        for hole_f in faces[1:]:
            g_face = g_face.cut(hole_f)
        solids.append(g_face.extrude(App.Vector(0, 0, ext_h)))

    comp = Part.makeCompound(solids)
    bb = comp.BoundBox
    sh = comp.copy()
    sh.translate(App.Vector(-bb.Center.x, -bb.Center.y, -bb.ZMin))
    if rot_deg != 0.0:
        sh.rotate(App.Vector(0, 0, 0), App.Vector(0, 0, 1), rot_deg)
    if mirror_x:
        sh = sh.mirror(App.Vector(0, 0, 0), App.Vector(1, 0, 0))
    z_start = (z_face - 0.2) if into_plus_z else (z_face - depth)
    sh.translate(App.Vector(cx, cy, z_start))
    return sh


# ==============================================================================
# 3. REFERENCE COMPONENT SOLIDS & KEEP-OUT ENVELOPES
# ==============================================================================
def build_display_reference():
    z0 = BEZEL_FACE_T
    glass = make_rounded_rect_prism(DISP_W, DISP_H, DISP_R, z0, DISP_GLASS_T, DISP_CX, DISP_CY)
    frame = Part.makeBox(DISP_FRAME_W, DISP_FRAME_H, DISP_FRAME_Z1 - DISP_GLASS_T,
                         App.Vector(DISP_CX - 3.49 - DISP_FRAME_W / 2.0, DISP_CY - DISP_FRAME_H / 2.0, z0 + DISP_GLASS_T))
    pcb = Part.makeBox(115.0, 56.0, DISP_PCB_Z1 - DISP_FRAME_Z1,
                       App.Vector(DISP_CX - 57.5, DISP_CY - 28.0, z0 + DISP_FRAME_Z1))
    sh = glass.fuse(frame).fuse(pcb)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            sh = sh.fuse(Part.makeCylinder(2.5, DISP_STANDOFF_Z1 - DISP_FRAME_Z1,
                                           App.Vector(DISP_CX + sx * 70.0, DISP_CY + sy * 35.355, z0 + DISP_FRAME_Z1)))
    return sh


def build_display_bars():
    """2x Identical 3D-printable Rear Retention Bridge Bars locking 7" display onto FrontBezel.
    Top anchor offsets -11.0 mm in X to clear the dual-purpose Waveshare/Bezel clamping pillar at (+73.0, +74.2)."""
    bars = []
    y_min_b = DISP_BAR_ANCHOR_Y[0] - 4.5
    y_jog = 63.0
    y_max_b = DISP_BAR_ANCHOR_Y[1] + 3.6
    for bx in DISP_BAR_X:
        top_x = bx + DISP_BAR_TOP_DX
        main_bar = Part.makeBox(DISP_BAR_W, y_jog - y_min_b, DISP_BAR_T,
                                App.Vector(bx - DISP_BAR_W / 2.0, y_min_b, DISP_BAR_Z0))
        jog_bridge = Part.makeBox(abs(DISP_BAR_TOP_DX) + DISP_BAR_W, 8.0, DISP_BAR_T,
                                  App.Vector(min(bx, top_x) - DISP_BAR_W / 2.0, y_jog - 8.0, DISP_BAR_Z0))
        top_arm = Part.makeBox(DISP_BAR_W, y_max_b - (y_jog - 8.0), DISP_BAR_T,
                               App.Vector(top_x - DISP_BAR_W / 2.0, y_jog - 8.0, DISP_BAR_Z0))
        bar = main_bar.fuse(jog_bridge).fuse(top_arm)
        for hy in [DISP_BAR_ANCHOR_Y[0]] + DISP_BAR_MNT_Y:
            bar = bar.cut(Part.makeCylinder(M25_CLR_DIA / 2.0, DISP_BAR_T + 2.0,
                                            App.Vector(bx, hy, DISP_BAR_Z0 - 1.0)))
        bar = bar.cut(Part.makeCylinder(M25_CLR_DIA / 2.0, DISP_BAR_T + 2.0,
                                        App.Vector(top_x, DISP_BAR_ANCHOR_Y[1], DISP_BAR_Z0 - 1.0)))
        bar = bar.cut(make_engraved_label("DISP BAR", bx, DISP_CY,
                                          DISP_BAR_Z0 + DISP_BAR_T, depth=0.5, size=2.3,
                                          into_plus_z=False, mirror_x=False, rot_deg=90.0))
        bars.append(bar.removeSplitter())
    return bars


def build_wedge_feet():
    """2x Symmetrical Detachable 25-degree Desktop Wedge Feet (M2.5 bolt-on + alignment key + silicone pads)."""
    rad = math.radians(TILT_DEG)
    z_rear = FOOT_Z_FRONT + (FOOT_Y1 - FOOT_Y0) * math.tan(rad)
    t_vec = App.Vector(0, math.cos(rad), math.sin(rad))
    feet = []
    for fx in FOOT_X:
        xs = fx - FOOT_W / 2.0
        poly = Part.makePolygon([
            App.Vector(xs, FOOT_Y0, CAVITY_DEPTH),
            App.Vector(xs, FOOT_Y0, FOOT_Z_FRONT),
            App.Vector(xs, FOOT_Y1, z_rear),
            App.Vector(xs, FOOT_Y1, CAVITY_DEPTH),
            App.Vector(xs, FOOT_Y0, CAVITY_DEPTH),
        ])
        foot = Part.Face(poly).extrude(App.Vector(FOOT_W, 0, 0))

        key = make_rounded_rect_prism(FOOT_KEY_W, FOOT_KEY_L, 1.7,
                                      CAVITY_DEPTH - (FOOT_KEY_DEPTH - 0.2), FOOT_KEY_DEPTH + 0.4, fx, FOOT_KEY_CY)
        foot = foot.fuse(key)

        for s_pos in (28.0, 92.0):
            p_base = App.Vector(fx, FOOT_Y0, FOOT_Z_FRONT) + t_vec * s_pos
            pad = Part.makeBox(20.0, 12.0, 2.0, App.Vector(-10.0, -6.0, -1.0))
            pad.Placement = App.Placement(p_base, App.Rotation(App.Vector(1, 0, 0), TILT_DEG))
            foot = foot.cut(pad)

        for by in FOOT_BOLT_Y:
            foot = foot.cut(Part.makeCylinder(M25_CLR_DIA / 2.0, 10.0,
                                              App.Vector(fx, by, CAVITY_DEPTH - FOOT_KEY_DEPTH - 1.0)))
            foot = foot.cut(Part.makeCylinder(2.8, z_rear - CAVITY_DEPTH + 5.0,
                                              App.Vector(fx, by, CAVITY_DEPTH + 4.0)))

        feet.append(foot.removeSplitter())
    return feet


def build_ec11_bodies_keepout():
    solids = [
        Part.makeBox(13.2, 15.4, 10.0, App.Vector(ex - 6.6, ey - 7.7, BEZEL_FACE_T + 0.1))
        for ex, ey in EC11_BOT_XY
    ]
    return Part.makeCompound(solids)


def build_tp4056_keepout():
    """Stepped P4-POWER-BMS PCB + component envelope (58.0 x 36.0 x 1.6 mm at Z=35.6..37.2,
    central USB-C + JST/Inductor components 58.0 x 31.0 x 8.0 mm at Z=27.6..35.6)."""
    pcb = Part.makeBox(BMS_W, BMS_H, BMS_T, App.Vector(TP_CX - BMS_W / 2.0, TP_CY - BMS_H / 2.0, TP_Z_PCB))
    comp = Part.makeBox(BMS_W, BMS_H - 5.0, 8.0, App.Vector(TP_CX - BMS_W / 2.0, TP_CY - (BMS_H - 5.0) / 2.0, TP_Z_PCB - 8.0))
    return pcb.fuse(comp)


def build_tp4056_retainer():
    """1-Piece Screwed Bridge Retainer for TP4056 (2x M2.5x8 mm SHCS into brass heat-set insert pillars).
    Prints flat-face-down (Z=TP_RET_Z0 on build plate Z=0) — 100% support-free!"""
    px = TP_CX + TP_PILLAR_DX
    bar_w = 8.0
    bar_l = 2.0 * TP_PILLAR_DY + TP_PILLAR_OD
    bar = make_rounded_rect_prism(bar_w, bar_l, TP_PILLAR_OD / 2.0, TP_RET_Z0, TP_RET_T, px, TP_CY)

    # 2x pad-free edge-clamp pads descending onto the bare +/-Y PCB margins (clears SMDs & solder pads)
    pad_h = (TP_RET_PAD_Z1 - TP_PILLAR_Z0) + 0.4
    for sign in (-1.0, 1.0):
        py0 = (TP_CY + BMS_H / 2.0 - 1.5) if sign > 0 else (TP_CY - BMS_H / 2.0)
        bar = bar.fuse(Part.makeBox(5.0, 1.5, pad_h, App.Vector(px - 2.5, py0, TP_PILLAR_Z0 - 0.4)))

    # 2x M2.5 SHCS clearance holes (Ø2.7 mm)
    for sy in (-TP_PILLAR_DY, TP_PILLAR_DY):
        bar = bar.cut(Part.makeCylinder(M25_CLR_DIA / 2.0, TP_RET_T + 2.0,
                                        App.Vector(px, TP_CY + sy, TP_RET_Z0 - 1.0)))

    # Engraved "TP" label on flat top face (Z = TP_RET_Z0 = 30.2 mm)
    bar = bar.cut(make_engraved_label("BMS", px, TP_CY, TP_RET_Z0, depth=0.4, size=2.2,
                                      into_plus_z=True, mirror_x=True))
    return bar.removeSplitter()


def build_mcp23017_reference():
    return Part.makeBox(0.1, 0.1, 0.1, App.Vector(0, 0, -50))

def _unused_mcp():
    """DFRobot Gravity MCP23017 (DFR0626, 44 x 32 x 1.0 mm) visual reference solid for .FCStd assembly."""
    pcb = make_rounded_rect_prism(MCP_W, MCP_H, MCP_R, MCP_Z_BOT - MCP_PCB_T, MCP_PCB_T, MCP_CX, MCP_CY)
    for sy in (-MCP_HOLE_Y, MCP_HOLE_Y):
        pcb = pcb.cut(Part.makeCylinder(1.5, MCP_PCB_T + 1.0,
                                        App.Vector(MCP_CX + MCP_HOLE_X, MCP_CY + sy, MCP_Z_BOT - MCP_PCB_T - 0.5)))
    hdr_top = Part.makeBox(20.4, 7.6, 8.5, App.Vector(MCP_CX - 11.5, MCP_CY + 8.0, MCP_Z_BOT - MCP_PCB_T - 8.5))
    hdr_bot = Part.makeBox(20.4, 7.6, 8.5, App.Vector(MCP_CX - 11.5, MCP_CY - 15.6, MCP_Z_BOT - MCP_PCB_T - 8.5))
    jst_ph = Part.makeBox(6.0, 11.0, 5.0, App.Vector(MCP_CX + 15.0, MCP_CY - 5.5, MCP_Z_BOT - MCP_PCB_T - 5.0))
    dip_sw = Part.makeBox(7.0, 6.5, 3.5, App.Vector(MCP_CX - 12.0, MCP_CY - 2.0, MCP_Z_BOT - MCP_PCB_T - 3.5))
    return pcb.fuse(hdr_top).fuse(hdr_bot).fuse(jst_ph).fuse(dip_sw)


def build_mcp23017_keepout():
    """Full PCB + vertical pin header + plugged DuPont wire keep-out (44 x 32 x 15 mm, Z=22.1..37.0)."""
    return make_rounded_rect_prism(MCP_W, MCP_H, MCP_R, MCP_Z_BOT - 15.0, 14.9, MCP_CX, MCP_CY)


def build_display_insertion_sweep():
    return make_rounded_rect_prism(DISP_W, DISP_H, DISP_R, BEZEL_FACE_T, 32.0, DISP_CX, DISP_CY)


def build_lipo_reference():
    cell = Part.makeBox(LIPO_CELL_L, LIPO_CELL_W, LIPO_CELL_T,
                        App.Vector(LIPO_CX - LIPO_CELL_L / 2.0, LIPO_CY - LIPO_CELL_W / 2.0, LIPO_Z_BOT - LIPO_CELL_T))
    pcm = Part.makeBox(4.0, 32.0, 4.0,
                       App.Vector(LIPO_CX + LIPO_CELL_L / 2.0, LIPO_CY - 16.0, LIPO_Z_BOT - 6.0))
    return cell.fuse(pcm)


def build_m19_keepout():
    nut = Part.makeCylinder(12.8, 4.0, App.Vector(BTN_M19_X, BTN_M19_Y - WALL - 0.5, BTN_M19_Z), App.Vector(0, -1, 0))
    body = Part.makeCylinder(8.0, 29.0, App.Vector(BTN_M19_X, BTN_M19_Y - WALL - 0.5, BTN_M19_Z), App.Vector(0, -1, 0))
    return nut.fuse(body)


def build_sma_coax_keepout():
    return Part.makeSphere(9.0, App.Vector(SMA_X, SMA_Y - WALL - 9.5, SMA_Z))


def make_sma_dflat_hole_y():
    cyl = Part.makeCylinder(SMA_HOLE_DIA / 2.0, WALL + 6.0,
                            App.Vector(SMA_X, SMA_Y - WALL - 2.0, SMA_Z), App.Vector(0, 1, 0))
    flat_cut = Part.makeBox(12.0, WALL + 8.0, 4.0,
                            App.Vector(SMA_X - 6.0, SMA_Y - WALL - 3.0, SMA_Z + (SMA_DFLAT_W - SMA_HOLE_DIA / 2.0)))
    return cyl.cut(flat_cut)


def build_p4_keepout():
    pcb = Part.makeBox(85.0, 56.5, 1.6, App.Vector(P4_X0, P4_Y0 - 56.5, P4_Z0))
    tall = Part.makeBox(18.0, 52.5, 16.0, App.Vector(P4_X0 + 68.5, P4_Y0 - 54.0, P4_Z0 - 16.0))
    return pcb.fuse(tall)


# ==============================================================================
# 4. BUILD SINGLE-PIECE FRONT BEZEL (7" DISPLAY + 4x EC11)
# ==============================================================================
def build_front_bezel():
    outer = make_rounded_rect_prism(OUTER_W, OUTER_H, OUTER_R, 0.0, SPLIT_Z, OUTER_CX, 0.0)
    inner_bounds = make_rounded_rect_prism(OUTER_W - 2 * WALL, OUTER_H - 2 * WALL, OUTER_R - WALL,
                                           BEZEL_FACE_T, SPLIT_Z - BEZEL_FACE_T + 1.0, OUTER_CX, 0.0)

    view_cut = make_chamfered_screen_cutout(DISP_ACTIVE_W + 1.0, DISP_ACTIVE_H + 1.0, 2.5, DISP_CX, DISP_CY)
    glass_pocket = make_rounded_rect_prism(DISP_W + 2 * DISP_FIT_TOL, DISP_H + 2 * DISP_FIT_TOL, DISP_R + DISP_FIT_TOL,
                                           BEZEL_FACE_T, SPLIT_Z - BEZEL_FACE_T + 1.0, DISP_CX, DISP_CY)
    bot_cav = Part.makeBox(OUTER_W - 2 * WALL, 31.0, SPLIT_Z - BEZEL_FACE_T + 1.0,
                           App.Vector(X_MIN + WALL, Y_MIN + WALL, BEZEL_FACE_T)).common(inner_bounds)

    bezel = outer.cut(view_cut).cut(glass_pocket).cut(bot_cav)

    # Stepped perimeter alignment lip (0.4 mm overlap for clean manifold fuse)
    lip = make_rounded_rect_prism(OUTER_W - 2 * WALL, OUTER_H - 2 * WALL, OUTER_R - WALL, SPLIT_Z - 0.4, 2.4, OUTER_CX, 0.0)
    lip = lip.cut(make_rounded_rect_prism(OUTER_W - 2 * (WALL + 1.2), OUTER_H - 2 * (WALL + 1.2),
                                          OUTER_R - WALL - 1.2, SPLIT_Z - 0.6, 3.2, OUTER_CX, 0.0))
    for bx, by in ALL_BOSS_XY:
        lip = lip.cut(Part.makeCylinder(M25_BOSS_OD / 2.0 + 1.0, 4.0, App.Vector(bx, by, SPLIT_Z - 0.6)))
    bezel = bezel.fuse(lip)

    # 6x Perimeter M2.5 Heat-Set Insert Bosses
    for bx, by in ALL_BOSS_XY:
        bezel = bezel.fuse(Part.makeCylinder(M25_BOSS_OD / 2.0, SPLIT_Z - BEZEL_FACE_T + 0.4,
                                             App.Vector(bx, by, BEZEL_FACE_T - 0.4)))

    # 4x M2.5 Display Retention Anchor Bosses (Z -> DISP_BAR_Z0 = 16.8 mm)
    for bx in DISP_BAR_X:
        top_x = bx + DISP_BAR_TOP_DX
        b_bot = Part.makeCylinder(M25_BOSS_OD / 2.0, DISP_BAR_Z0 - BEZEL_FACE_T + 0.4,
                                  App.Vector(bx, DISP_BAR_ANCHOR_Y[0], BEZEL_FACE_T - 0.4))
        b_top = Part.makeCylinder(3.6, DISP_BAR_Z0 - BEZEL_FACE_T + 0.4,
                                  App.Vector(top_x, DISP_BAR_ANCHOR_Y[1], BEZEL_FACE_T - 0.4))
        bezel = bezel.fuse(b_bot).fuse(b_top)

    # Dual-Purpose Waveshare ESP32-P4 / FrontBezel Top-Right Clamping Pillar at P4_DUAL_XY = (+73.0, +74.2)
    dx_p4, dy_p4 = P4_DUAL_XY
    p4_pillar = Part.makeCylinder(3.6, (P4_Z0 - 0.1) - BEZEL_FACE_T + 0.4,
                                  App.Vector(dx_p4, dy_p4, BEZEL_FACE_T - 0.4))
    p4_gus = Part.makeCone(5.0, 3.6, 2.5, App.Vector(dx_p4, dy_p4, BEZEL_FACE_T - 0.2))
    bezel = bezel.fuse(p4_pillar).fuse(p4_gus.common(inner_bounds))

    # ---- SUBTRACT ALL PANEL CUTOUTS & HOLES LAST ----
    for ex, ey in EC11_BOT_XY:
        bezel = bezel.cut(Part.makeCylinder(EC11_HOLE_DIA / 2.0, BEZEL_FACE_T + 2.0,
                                            App.Vector(ex, ey, -0.5)))

    for bx, by in ALL_BOSS_XY:
        bezel = bezel.cut(Part.makeCylinder(M25_INS_DIA / 2.0, M25_INS_DEPTH,
                                            App.Vector(bx, by, SPLIT_Z - M25_INS_DEPTH)))

    for bx in DISP_BAR_X:
        bezel = bezel.cut(Part.makeCylinder(M25_INS_DIA / 2.0, M25_INS_DEPTH,
                                            App.Vector(bx, DISP_BAR_ANCHOR_Y[0], DISP_BAR_Z0 - M25_INS_DEPTH)))
        bezel = bezel.cut(Part.makeCylinder(M25_INS_DIA / 2.0, M25_INS_DEPTH,
                                            App.Vector(bx + DISP_BAR_TOP_DX, DISP_BAR_ANCHOR_Y[1], DISP_BAR_Z0 - M25_INS_DEPTH)))

    bezel = bezel.cut(Part.makeCylinder(M25_INS_DIA / 2.0, M25_INS_DEPTH,
                                        App.Vector(P4_DUAL_XY[0], P4_DUAL_XY[1], (P4_Z0 - 0.1) - M25_INS_DEPTH)))

    # Subtle front-face "P4-One Lite" engraved badge on top bezel header (Z = 0.0, mirror_x=True for front view)
    badge = make_engraved_label(BADGE_TEXT, BADGE_CX, BADGE_CY, 0.0, depth=BADGE_DEPTH, size=3.4,
                                into_plus_z=True, mirror_x=True)
    bezel = bezel.cut(badge)

    # Interior Component Labels on FrontBezel back face (Z = BEZEL_FACE_T = 2.0)
    bezel_labels = [
        ("7IN DSI LCD", 0.0, -41.5, 2.6),
        ("EC11 x4",     0.0, -76.0, 2.2),
    ]
    bezel = bezel.cut(Part.makeCompound([
        make_engraved_label(txt, lx, ly, BEZEL_FACE_T, depth=0.5, size=lsz,
                            into_plus_z=False, mirror_x=False)
        for txt, lx, ly, lsz in bezel_labels
    ]))

    return bezel.removeSplitter()


# ==============================================================================
# 5. BUILD SINGLE-PIECE REAR CONSOLE (ALL PORTS + BATTERY + TP4056 + M19 + SMA)
# ==============================================================================
def build_rear_console():
    outer = make_rounded_rect_prism(OUTER_W, OUTER_H, OUTER_R, SPLIT_Z, CAVITY_DEPTH - SPLIT_Z, OUTER_CX, 0.0)
    inner = make_rounded_rect_prism(OUTER_W - 2 * WALL, OUTER_H - 2 * WALL, OUTER_R - WALL,
                                    SPLIT_Z - 0.5, CAVITY_DEPTH - FLOOR_T - SPLIT_Z + 0.5, OUTER_CX, 0.0)
    shell = outer.cut(inner)

    # Rabbet relief for FrontBezel alignment lip
    rabbet = make_rounded_rect_prism(OUTER_W - 2 * (WALL - XY_TOL), OUTER_H - 2 * (WALL - XY_TOL),
                                     OUTER_R - WALL + XY_TOL, SPLIT_Z - 0.1, 2.5, OUTER_CX, 0.0)
    shell = shell.cut(rabbet)

    # 2x Interior Reinforcement Pads for Detachable 25-degree Wedge Feet (X = +/-56.0)
    for fx in FOOT_X:
        shell = shell.fuse(Part.makeBox(16.0, 54.0, (CAVITY_DEPTH - FLOOR_T) - 36.0 + 0.4,
                                        App.Vector(fx - 8.0, FOOT_KEY_CY - 27.0, 36.0)))

    # 6x Perimeter M2.5 Screw Bosses + 1.5 mm base gussets (clipped strictly inside outer R10 skin!)
    bosses_all = None
    for bx, by in ALL_BOSS_XY:
        b = Part.makeCylinder(M25_BOSS_OD / 2.0, CAVITY_DEPTH - SPLIT_Z,
                              App.Vector(bx, by, SPLIT_Z)).fuse(
            Part.makeCone(M25_BOSS_OD / 2.0 + 1.5, M25_BOSS_OD / 2.0, 2.4,
                          App.Vector(bx, by, CAVITY_DEPTH - FLOOR_T - 2.0)))
        bosses_all = b if bosses_all is None else bosses_all.fuse(b)
    shell = shell.fuse(bosses_all.common(outer))

    # 4x Waveshare ESP32-P4 M2.5 Standoffs (top-right hole (61.5, 3.5) is wider Ø7.6 for rear counterbore dual-purpose bolt!)
    p4_holes = [(3.5, 3.5), (61.5, 3.5), (3.5, 52.5), (61.5, 52.5)]
    p4_z_bot = P4_Z0 + 1.6
    st_h = (CAVITY_DEPTH - FLOOR_T) - p4_z_bot
    for lx, ly in p4_holes:
        gx, gy = P4_X0 + lx, P4_Y0 - ly
        rad_st = 3.8 if (lx == 61.5 and ly == 3.5) else 3.2
        shell = shell.fuse(Part.makeCylinder(rad_st, st_h + 0.4, App.Vector(gx, gy, p4_z_bot)))

    # Smooth Puncture-Free 835156 LiPo Battery Bay (64 x 53 mm, open +X toward Waveshare P4)
    bw = 2.0
    bz0 = CAVITY_DEPTH - FLOOR_T - 9.0
    shell = shell.fuse(Part.makeBox(LIPO_BAY_L + 2 * bw, bw, 9.4,
                                    App.Vector(LIPO_CX - LIPO_BAY_L / 2.0 - bw, LIPO_CY + LIPO_BAY_W / 2.0, bz0)))
    shell = shell.fuse(Part.makeBox(LIPO_BAY_L + 2 * bw, bw, 9.4,
                                    App.Vector(LIPO_CX - LIPO_BAY_L / 2.0 - bw, LIPO_CY - LIPO_BAY_W / 2.0 - bw, bz0)))
    shell = shell.fuse(Part.makeBox(bw, LIPO_BAY_W, 9.4,
                                    App.Vector(LIPO_CX - LIPO_BAY_L / 2.0 - bw, LIPO_CY - LIPO_BAY_W / 2.0, bz0)))

    # TP4056 6-DOF Snug Cradle + 2x M2.5 Brass Heat-Set Insert Retainer Pillars (Left Outer Wall, Y = -34.0)
    shell = shell.fuse(Part.makeBox(BMS_W + 0.4, BMS_H + 0.4, (CAVITY_DEPTH - FLOOR_T) - (TP_Z_PCB + BMS_T) + 0.4,
                                    App.Vector(TP_CX - BMS_W / 2.0 - 0.2, TP_CY - BMS_H / 2.0 - 0.2, TP_Z_PCB + BMS_T)))
    shell = shell.fuse(Part.makeBox(2.0, BMS_H + 0.4, 5.4,
                                    App.Vector(TP_CX + BMS_W / 2.0 + XY_TOL, TP_CY - BMS_H / 2.0 - 0.2, TP_Z_PCB - 2.0)))
    tp_px = TP_CX + TP_PILLAR_DX
    tp_ph = (CAVITY_DEPTH - FLOOR_T) - TP_PILLAR_Z0 + 0.4
    for sy in (-TP_PILLAR_DY, TP_PILLAR_DY):
        shell = shell.fuse(Part.makeCylinder(TP_PILLAR_OD / 2.0, tp_ph,
                                             App.Vector(tp_px, TP_CY + sy, TP_PILLAR_Z0)))
        shell = shell.fuse(Part.makeCone(TP_PILLAR_OD / 2.0, TP_PILLAR_OD / 2.0 + 1.5, 2.0,
                                         App.Vector(tp_px, TP_CY + sy, CAVITY_DEPTH - FLOOR_T - 2.0)))

    # PCB Edition: obsolete DFRobot MCP23017 floor standoffs removed

    # ==========================================================================
    # BOOLEAN ORDER RULE: SUBTRACT ALL PORT TUNNELS & SCREW HOLES LAST!
    # ==========================================================================
    port_tunnels = {}
    cutouts = []

    # 1. 6x Perimeter M2.5 SHCS Through-Holes + Flat Counterbores (0.2 mm sacrificial bridge)
    for bx, by in ALL_BOSS_XY:
        cutouts.append(Part.makeCylinder(M25_CLR_DIA / 2.0, CAVITY_DEPTH - SPLIT_Z - M25_CB_DEPTH - 0.2 + 1.0,
                                         App.Vector(bx, by, SPLIT_Z - 1.0)))
        cutouts.append(Part.makeCylinder(M25_CB_DIA / 2.0, M25_CB_DEPTH + 0.5,
                                         App.Vector(bx, by, CAVITY_DEPTH - M25_CB_DEPTH)))

    # 2. 3x Standard Waveshare M2.5 Insert Holes + 1x Dual-Purpose Through-Bolt Counterbore at (61.5, 3.5)!
    for lx, ly in p4_holes:
        gx, gy = P4_X0 + lx, P4_Y0 - ly
        if lx == 61.5 and ly == 3.5:
            cutouts.append(Part.makeCylinder(M25_CLR_DIA / 2.0, (41.2 - p4_z_bot) + 0.5,
                                             App.Vector(gx, gy, p4_z_bot - 0.5)))
            cutouts.append(Part.makeCylinder(M25_CB_DIA / 2.0, 2.6 + 0.5,
                                             App.Vector(gx, gy, CAVITY_DEPTH - 2.6)))
        else:
            cutouts.append(Part.makeCylinder(M25_INS_DIA / 2.0, st_h + 0.5, App.Vector(gx, gy, p4_z_bot - 0.1)))

    # PCB Edition: no DFRobot MCP23017 floor holes

    # 2c. 2x TP4056 Retainer Pillar M2.5 Heat-Set Insert Holes (Ø3.6 x 5.5 mm deep, 5.2 mm solid plastic beneath!)
    for sy in (-TP_PILLAR_DY, TP_PILLAR_DY):
        cutouts.append(Part.makeCylinder(M25_INS_DIA / 2.0, M25_INS_DEPTH,
                                         App.Vector(TP_CX + TP_PILLAR_DX, TP_CY + sy, TP_PILLAR_Z0 - 0.1)))

    # 3. Detachable Wedge Foot Exterior Alignment Sockets + 4x Flush M2.5 Heat-Set Insert Bores
    for fx in FOOT_X:
        cutouts.append(make_rounded_rect_prism(FOOT_KEY_W + 2 * XY_TOL, FOOT_KEY_L + 2 * XY_TOL, 2.0,
                                               CAVITY_DEPTH - FOOT_KEY_DEPTH, FOOT_KEY_DEPTH + 0.5, fx, FOOT_KEY_CY))
        for by in FOOT_BOLT_Y:
            cutouts.append(Part.makeCylinder(M25_INS_DIA / 2.0, M25_INS_DEPTH,
                                             App.Vector(fx, by, CAVITY_DEPTH - FOOT_KEY_DEPTH - M25_INS_DEPTH + 0.1)))

    # 4. RIGHT OUTER WALL (+X = +102.0): Waveshare 4x USB-A Host + RJ45 Ethernet Bay
    t_usba = Part.makeBox(WALL + 6.0, 54.4, 17.8,
                          App.Vector(X_MAX - WALL - 2.0, P4_Y0 - 54.9, P4_Z0 - 16.9))
    port_tunnels["Right_USB_A_and_RJ45"] = t_usba
    cutouts.append(t_usba)

    # 5. TOP-REAR OUTER WALL (+Y = +82.5): Waveshare Unified Dual USB-C Flared Stadium + 3.5 mm Audio Jack
    t_usbc_p4 = Part.makeBox(29.8, WALL + 6.0, 8.6,
                             App.Vector(P4_X0 + 11.41 - 7.0, Y_MAX - WALL - 2.0, P4_Z0 - 1.2 - 4.3))
    f_usbc_p4 = Part.makeBox(31.8, 1.4, 10.6,
                             App.Vector(P4_X0 + 11.41 - 8.0, Y_MAX - 1.2, P4_Z0 - 1.2 - 5.3))
    port_tunnels["Top_Waveshare_Dual_USBC"] = t_usbc_p4
    cutouts.extend([t_usbc_p4, f_usbc_p4])

    t_audio = make_teardrop_y(5.2, WALL + 6.0, P4_X0 + 53.62, Y_MAX - WALL - 2.0, P4_Z0 - 2.4)
    port_tunnels["Top_Waveshare_35mm_Audio"] = t_audio
    cutouts.append(t_audio)

    # 6. REAR FLOOR: Speaker Sound Grille & Convection Vents (6 support-free slots, strictly between the 2 feet!)
    for i in range(6):
        cutouts.append(Part.makeBox(2.4, 24.0, FLOOR_T + 2.0,
                                    App.Vector(2.0 + i * 7.5, -26.0, CAVITY_DEPTH - FLOOR_T - 1.0)))

    # 7. LEFT OUTER WALL (-X = -102.0): TP4056 Chunky-Cable Flared USB-C + 2x 45 deg Teardrop LED Pinholes
    t_tp = Part.makeBox(WALL + 6.0, 14.0, 8.5,
                        App.Vector(X_MIN - 3.0, TP_CY - 7.0, TP_Z_PCB - 5.25))
    f_tp = Part.makeBox(1.2, 16.0, 10.5,
                        App.Vector(X_MIN - 0.2, TP_CY - 8.0, TP_Z_PCB - 6.25))
    led1 = make_teardrop_x(1.0, WALL + 6.0, X_MIN - 3.0, TP_CY - 5.5, TP_Z_PCB - 1.0)
    led2 = make_teardrop_x(1.0, WALL + 6.0, X_MIN - 3.0, TP_CY + 5.5, TP_Z_PCB - 1.0)
    port_tunnels["Left_TP4056_USBC"] = t_tp
    cutouts.extend([t_tp, f_tp, led1, led2])

    # 8. TOP-REAR OUTER WALL (+Y = +82.5): M19 Push Button Power Switch (Ø19.4 mm 45 deg teardrop)
    t_m19 = make_teardrop_y(BTN_M19_HOLE_DIA / 2.0, WALL + 6.0, BTN_M19_X, Y_MAX - WALL - 2.0, BTN_M19_Z)
    port_tunnels["Top_M19_PushButton"] = t_m19
    cutouts.append(t_m19)

    # 9. TOP-REAR OUTER WALL (+Y = +82.5): Bulkhead SMA Wi-Fi Antenna (D-flat + Ø14 mm x 0.9 mm outer wrench pocket)
    t_sma = make_sma_dflat_hole_y()
    p_sma = Part.makeCylinder(SMA_POCKET_DIA / 2.0, SMA_POCKET_DEPTH + 0.5,
                              App.Vector(SMA_X, SMA_Y - SMA_POCKET_DEPTH, SMA_Z), App.Vector(0, 1, 0))
    port_tunnels["Top_Bulkhead_SMA_WiFi"] = t_sma
    cutouts.extend([t_sma, p_sma])

    # 10. Interior Electronic Component Labels on RearConsole Floor (Z = 41.6 mm)
    floor_z = CAVITY_DEPTH - FLOOR_T
    interior_labels = [
        ("WAVESHARE",    44.0,  53.0, 3.2),
        ("ESP32-P4",     44.0,  44.5, 3.2),
        ("LIPO 835156", -60.0,  19.0, 3.0),
        ("5000mAh",     -60.0,   9.5, 3.0),
        # ("MCP23017",      0.0, -49.0, 2.5),
        # ("I2C 0x20",      0.0, -57.0, 2.4),
        ("M19",         -52.0,  69.5, 2.4),
        ("PWR",         -52.0,  62.5, 2.4),
        ("SMA",         -22.0,  69.5, 2.4),
        ("ANT",         -22.0,  62.5, 2.4),
    ]
    label_solids = [
        make_engraved_label(txt, lx, ly, floor_z, depth=0.5, size=lsz,
                            into_plus_z=True, mirror_x=True)
        for txt, lx, ly, lsz in interior_labels
    ]
    label_solids.append(make_engraved_label("P4-BMS", TP_CX, TP_CY, TP_Z_PCB + BMS_T, depth=0.5, size=2.5,
                                            into_plus_z=True, mirror_x=True))
    # Assert zero pairwise bounding-box overlap between any two interior labels
    for i in range(len(label_solids)):
        bi = label_solids[i].BoundBox
        for j in range(i + 1, len(label_solids)):
            bj = label_solids[j].BoundBox
            assert not bi.intersect(bj), f"Interior label overlap detected between label {i} and {j}!"
    cutouts.append(Part.makeCompound(label_solids))

    for c in cutouts:
        shell = shell.cut(c)

    return shell.removeSplitter(), port_tunnels


# ==============================================================================
# 6. GATE 4 FULL VERIFICATION & MULTI-FORMAT EXPORT
# ==============================================================================
def export_print_part(shape, name, flip_rear=False, lay_on_side=False):
    sh = shape.copy()
    if flip_rear:
        sh.rotate(App.Vector(0, 0, 0), App.Vector(1, 0, 0), 180.0)
        sh.translate(App.Vector(0, 0, CAVITY_DEPTH))
    elif lay_on_side:
        sh.rotate(App.Vector(0, 0, 0), App.Vector(0, 1, 0), 90.0)
    bb = sh.BoundBox
    sh.translate(App.Vector(-bb.Center.x, -bb.Center.y, -bb.ZMin))
    bb2 = sh.BoundBox
    step_p = os.path.join(OUT_DIR, f"{name}.step")
    stl_p = os.path.join(OUT_DIR, f"{name}.stl")
    sh.exportStep(step_p)
    mesh = MeshPart.meshFromShape(Shape=sh, LinearDeflection=0.05, AngularDeflection=math.radians(5.0))
    mesh.write(stl_p)
    assert sh.isValid() and sh.isClosed(), f"{name} B-Rep invalid/open!"
    assert not mesh.hasNonManifolds(), f"{name} STL non-manifold!"
    assert not mesh.hasSelfIntersections(), f"{name} STL self-intersections!"
    assert bb2.XLength <= 215.0 and bb2.YLength <= 215.0, f"{name} exceeds 220x220 bed!"
    print(f"[EXPORT] {name:28s}: {bb2.XLength:5.1f} x {bb2.YLength:5.1f} x {bb2.ZLength:4.1f} mm | "
          f"facets={mesh.CountFacets} | closed+manifold+noSelfInt=OK | 220mm-bed=OK")


def main():
    print("=== Building P4-One Lite Compact Single-Piece 7-inch Synth Enclosure ===")
    bezel = build_front_bezel()
    rear, port_tunnels = build_rear_console()
    disp_bars = build_display_bars()
    wedge_feet = build_wedge_feet()
    disp_ref = build_display_reference()
    lipo_ref = build_lipo_reference()
    p4_keepout = build_p4_keepout()
    m19_keepout = build_m19_keepout()
    sma_coax_ko = build_sma_coax_keepout()
    ec11_ko = build_ec11_bodies_keepout()
    tp_ko = build_tp4056_keepout()
    tp_retainer = build_tp4056_retainer()
    tp_driver_ko = Part.makeCompound([
        Part.makeCylinder(4.0, TP_RET_Z0 - SPLIT_Z, App.Vector(TP_CX + TP_PILLAR_DX, TP_CY + sy, SPLIT_Z))
        for sy in (-TP_PILLAR_DY, TP_PILLAR_DY)
    ])
    mcp_ref = build_mcp23017_reference()
    mcp_ko = build_mcp23017_keepout()
    disp_sweep = build_display_insertion_sweep()
    bars_all = disp_bars[0].fuse(disp_bars[1])
    feet_all = wedge_feet[0].fuse(wedge_feet[1])

    # Verify all 4 outer R10 rounded corners of FrontBezel are 100% intact (0.0000 mm^3 breach)
    outer_skin = make_rounded_rect_prism(OUTER_W, OUTER_H, OUTER_R, 0.0, SPLIT_Z, OUTER_CX, 0.0).cut(
        make_rounded_rect_prism(OUTER_W - 2.0, OUTER_H - 2.0, OUTER_R - 1.0, -0.5, SPLIT_Z + 1.0, OUTER_CX, 0.0)
    )

    checks = [
        ("FrontBezel Outer R10 Wall Breach",        outer_skin.cut(bezel).Volume),
        ("FrontBezel        ∩ RearConsole",         bezel.common(rear).Volume),
        ("WedgeFeet (2x)    ∩ RearConsole",         feet_all.common(rear).Volume),
        ("7\" Display       ∩ FrontBezel",          disp_ref.common(bezel).Volume),
        ("7\" Display Sweep ∩ FrontBezel",          disp_sweep.common(bezel).Volume),
        ("7\" Display       ∩ RearConsole",         disp_ref.common(rear).Volume),
        ("DisplayBars (2x)  ∩ 7\" Display",         bars_all.common(disp_ref).Volume),
        ("DisplayBars (2x)  ∩ RearConsole",         bars_all.common(rear).Volume),
        ("DisplayBars (2x)  ∩ Waveshare P4 Env",    bars_all.common(p4_keepout).Volume),
        ("DisplayBars (2x)  ∩ LiPo 835156",         bars_all.common(lipo_ref).Volume),
        ("4x EC11 Bodies    ∩ FrontBezel",          ec11_ko.common(bezel).Volume),
        ("4x EC11 Bodies    ∩ RearConsole",         ec11_ko.common(rear).Volume),
        ("4x EC11 Bodies    ∩ DisplayBars (2x)",    ec11_ko.common(bars_all).Volume),
        ("4x EC11 Bodies    ∩ 7\" Display",         ec11_ko.common(disp_ref).Volume),
        ("TP4056 Env        ∩ RearConsole",         tp_ko.common(rear).Volume),
        ("TP4056 Env        ∩ FrontBezel",          tp_ko.common(bezel).Volume),
        ("TP4056 Env        ∩ 4x EC11 Bodies",      tp_ko.common(ec11_ko).Volume),
        ("TP4056 Env        ∩ LiPo 835156",         tp_ko.common(lipo_ref).Volume),
        ("TP4056 Env        ∩ DisplayBars (2x)",    tp_ko.common(bars_all).Volume),
        ("TP4056 Retainer   ∩ RearConsole",         tp_retainer.common(rear).Volume),
        ("TP4056 Retainer   ∩ FrontBezel",          tp_retainer.common(bezel).Volume),
        ("TP4056 Retainer   ∩ TP4056 Env",          tp_retainer.common(tp_ko).Volume),
        ("TP4056 Retainer   ∩ 4x EC11 Bodies",      tp_retainer.common(ec11_ko).Volume),
        ("TP4056 Retainer   ∩ LiPo 835156",         tp_retainer.common(lipo_ref).Volume),
        ("TP4056 Retainer   ∩ DisplayBars (2x)",    tp_retainer.common(bars_all).Volume),
        ("TP4056 Retainer   ∩ MCP23017 Env",        tp_retainer.common(mcp_ko).Volume),
        ("TP4056 Driver KO  ∩ RearConsole",         tp_driver_ko.common(rear).Volume),
        ("MCP23017 Env      ∩ RearConsole",         mcp_ko.common(rear).Volume),
        ("MCP23017 Env      ∩ FrontBezel",          mcp_ko.common(bezel).Volume),
        ("MCP23017 Env      ∩ 4x EC11 Bodies",      mcp_ko.common(ec11_ko).Volume),
        ("MCP23017 Env      ∩ LiPo 835156",         mcp_ko.common(lipo_ref).Volume),
        ("MCP23017 Env      ∩ TP4056 Env",          mcp_ko.common(tp_ko).Volume),
        ("MCP23017 Env      ∩ Waveshare P4 Env",    mcp_ko.common(p4_keepout).Volume),
        ("MCP23017 Env      ∩ DisplayBars (2x)",    mcp_ko.common(bars_all).Volume),
        ("LiPo 835156       ∩ RearConsole",         lipo_ref.common(rear).Volume),
        ("Waveshare P4 Env  ∩ RearConsole",         p4_keepout.common(rear).Volume),
        ("Waveshare P4 Env  ∩ FrontBezel",          p4_keepout.common(bezel).Volume),
        ("M19 PushBtn Body  ∩ RearConsole",         m19_keepout.common(rear).Volume),
        ("M19 PushBtn Body  ∩ LiPo 835156",         m19_keepout.common(lipo_ref).Volume),
        ("SMA Coax Bend KO  ∩ RearConsole",         sma_coax_ko.common(rear).Volume),
    ]
    for pname, ptun in port_tunnels.items():
        checks.append((f"PortTunnel[{pname}] ∩ RearConsole", ptun.common(rear).Volume))

    for label, vol in checks:
        print(f"[CHECK] {label:46s} = {vol:.4f} mm^3")
        assert vol < 0.05, f"Gate 4 check failed: {label} ({vol:.2f} mm^3)"

    # ---- Export 5 Print-Oriented STEP + Fine Manifold STL Parts (Single-Piece!) ----
    export_print_part(bezel,         "P4_One_Lite_PCB_FrontBezel",       flip_rear=False)
    export_print_part(rear,          "P4_One_Lite_PCB_RearConsole",      flip_rear=True)
    export_print_part(disp_bars[0],  "P4_One_Lite_PCB_DisplayBar_x2",    flip_rear=False)
    export_print_part(wedge_feet[0], "P4_One_Lite_PCB_WedgeFoot_x2",     lay_on_side=True)
    export_print_part(tp_retainer,   "P4_One_Lite_PCB_BMS_Retainer",  flip_rear=False)

    # ---- Export Full Assembled FreeCAD Project (.FCStd) with ALL Reference Components ----
    doc = App.newDocument("P4_One_Lite_PCB_Assembly")
    tilt_rot = App.Rotation(App.Vector(1, 0, 0), 90.0 - TILT_DEG)
    asm_pl = App.Placement(App.Vector(0, 0, 85.0), tilt_rot)

    for nm, sh in [("FrontBezel", bezel), ("RearConsole", rear),
                   ("DisplayBar_Left", disp_bars[0]), ("DisplayBar_Right", disp_bars[1]),
                   ("WedgeFoot_Left", wedge_feet[0]), ("WedgeFoot_Right", wedge_feet[1]),
                   ("BMS_Retainer", tp_retainer)]:
        o = doc.addObject("Part::Feature", nm)
        o.Shape = sh
        o.Placement = asm_pl

    # 4x Modern Fluted 3D-Printable EC11 Rotary Knobs (mounted 0.8 mm proud of FrontBezel, hiding M7 nut)
    knob_step = os.path.join(OUT_DIR, "P4_One_Lite_PCB_EC11_Knob_x4.step")
    if os.path.exists(knob_step):
        knob_sh = Part.read(knob_step)
        knob_rot = App.Rotation(App.Vector(1, 0, 0), 180)
        for idx, (ex, ey) in enumerate(EC11_BOT_XY):
            o_kn = doc.addObject("Part::Feature", f"EC11_Knob_{idx+1:02d}")
            o_kn.Shape = knob_sh.copy()
            o_kn.Placement = asm_pl.multiply(App.Placement(App.Vector(ex, ey, -0.8), knob_rot))

    grp = doc.addObject("App::DocumentObjectGroup", "Reference_Components")

    for nm, sh in [("Ref_7in_DSI_LCD_TypeA", disp_ref), ("Ref_LiPo_835156_5000mAh", lipo_ref)]:
        o = doc.addObject("Part::Feature", nm)
        o.Shape = sh
        o.Placement = asm_pl
        grp.addObject(o)

    # Real 3D STEP models of the 3 P4-One Lite PCBs (exported from KiCad hardware/p4-one-pcbs/*/3d/*.step)
    pcb_grp = doc.addObject("App::DocumentObjectGroup", "P4_One_Lite_PCBs")
    pcb_root = os.path.abspath(os.path.join(BASE_DIR, "..", "hardware", "p4-one-pcbs"))

    def add_pcb_step(label, board_name, cx_src, cy_src, target_pos, rot_mat=None):
        step_p = os.path.join(pcb_root, board_name, "3d", f"{board_name}.step")
        if not os.path.exists(step_p):
            print(f"[WARN] PCB STEP not found: {step_p}")
            return
        sh = Part.read(step_p)
        sh.translate(App.Vector(-cx_src, -cy_src, 0.0))
        if rot_mat is not None:
            sh.rotate(App.Vector(0, 0, 0), rot_mat[0], rot_mat[1])
        o_pcb = doc.addObject("Part::Feature", label)
        o_pcb.Shape = sh
        o_pcb.Placement = asm_pl.multiply(App.Placement(App.Vector(*target_pos), App.Rotation()))
        pcb_grp.addObject(o_pcb)

    # 1. p4_power_bms (58x36 mm): F.Cu faces interior (-Z), B.Cu rests on cradle floor Z=35.6, USB-C faces Left Wall (-X)
    add_pcb_step("PCB_p4_power_bms",     "p4_power_bms",     129.00, -98.00, (TP_CX, TP_CY, TP_Z_PCB), (App.Vector(1, 0, 0), 180))
    # 2. p4_enc_bot (120x16 mm): mounts behind 4x bottom EC11 encoders at center (0.0, -65.5)
    add_pcb_step("PCB_p4_enc_bot",       "p4_enc_bot",       150.00, -98.00, (0.0, -65.5, 16.5))
    # 3. p4_waveshare_hat (53x24 mm): plugs onto Waveshare ESP32-P4 40-pin GPIO header
    add_pcb_step("PCB_p4_waveshare_hat", "p4_waveshare_hat", 126.50, -92.00, (P4_X0 + 32.5, P4_Y0 - 46.0, P4_Z0 - 11.5), (App.Vector(1, 0, 0), 180))

    p4_sh = Part.read(os.path.join(BASE_DIR, "ESP32-P4-WIFI6-DEV-KIT_3d-20251112.stp"))
    o_p4 = doc.addObject("Part::Feature", "Ref_Waveshare_ESP32_P4")
    o_p4.Shape = p4_sh
    o_p4.Placement = asm_pl.multiply(App.Placement(App.Vector(P4_X0, P4_Y0, P4_Z0), App.Rotation(App.Vector(1, 0, 0), 180)))
    grp.addObject(o_p4)

    btn_sh = Part.read(os.path.join(BASE_DIR, "Push Button M19.step"))
    btn_rot = App.Rotation(App.Vector(1, 0, 0), -90)
    o_btn = doc.addObject("Part::Feature", "Ref_PushButton_M19")
    o_btn.Shape = btn_sh
    o_btn.Placement = asm_pl.multiply(App.Placement(App.Vector(BTN_M19_X, BTN_M19_Y, BTN_M19_Z), btn_rot))
    grp.addObject(o_btn)

    ec11_sh = Part.read(os.path.join(BASE_DIR, "EC11_Rotary_Encoder_Switched.step"))
    ec11_rot = App.Rotation(App.Vector(1, 0, 0), 180)
    for idx, (ex, ey) in enumerate(EC11_BOT_XY):
        o_ec = doc.addObject("Part::Feature", f"Ref_EC11_Encoder_{idx+1:02d}")
        o_ec.Shape = ec11_sh
        o_ec.Placement = asm_pl.multiply(App.Placement(App.Vector(ex, ey, BEZEL_FACE_T + 6.46), ec11_rot))
        grp.addObject(o_ec)

    doc.recompute()
    fcstd_path = os.path.join(OUT_DIR, "P4_One_Lite_PCB_Assembly.FCStd")
    doc.saveAs(fcstd_path)
    print(f"[EXPORT] FreeCAD Assembly -> {fcstd_path} ({os.path.getsize(fcstd_path)} bytes)")
    print("[DONE] All Gate 4 assertions passed with 0.0000 mm^3 interference!")


main()
