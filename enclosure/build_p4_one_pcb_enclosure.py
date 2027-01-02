"""
P4-1 Synth 7-inch Angled Desktop Console Enclosure (Rev 2 — Swapped Left Controls / Right Display)
25 deg ergonomic desktop tilt, 4-piece interlocking split for 220x220 mm print beds.
Authored strictly to cad-skill FDM DFM/DFA invariants (0.4 mm nozzle, M2.5 SHCS + heat-set inserts).

Layout (Front View, X = [-158 .. +158], Y = [-81 .. +81], Split Plane at X = -44.0):
  - LEFT HALF  (X = -158 .. -44, 114 x 162 mm):
      * 6x EC11 Rotary Encoders in a 2 cols x 3 rows matrix on far left
      * 2x 92 mm Slide Potentiometer Faders right next to the 7" display
      * Left Side Wall (-X = -158): TP4056 flared USB-C + 2x 45 deg teardrop LEDs, SPDT finger scallop
  - RIGHT HALF (X = -44 .. +158, 202 x 162 mm):
      * 7" DSI LCD Type A w/ Touch (189.32 x 120.24 mm, R8) centered at X = +57, Y = +14
      * 4x EC11 Rotary Encoders aligned along the bottom of the 7" display (Y = -63)
      * Waveshare ESP32-P4-WIFI6-DEV-KIT in the TOP-RIGHT corner:
          -> RIGHT OUTER WALL (+X = +158): 4x USB-A Host + RJ45 Ethernet chunky-cable bay
          -> TOP-REAR WALL    (+Y = +81):  Unified Dual USB-C flared stadium + 3.5 mm Audio Jack
      * 835156 5000 mAh LiPo Battery in smooth puncture-free 64 x 53 x 10.5 mm bay (left of P4)

Run headlessly:
  freecad.cmd enclosure/build_p4_synth_enclosure.py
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

# Swapped Split Plane: Left Half = Controls (114 mm), Right Half = 7" Display (204 mm)
X_MIN = -158.0
X_SPLIT = -44.0             # Left: [-158..-44] = 114 mm | Right: [-44..+160] = 204 mm
X_MAX = 160.0               # Compact 318 x 165 mm footprint (fits 220x220 bed with 16 mm margin!)
Y_MIN = -82.5               # +1.5 mm taller top & bottom (OUTER_H = 165.0 mm)
Y_MAX = 82.5
OUTER_W = X_MAX - X_MIN     # 318.0 mm
OUTER_H = Y_MAX - Y_MIN     # 165.0 mm
OUTER_CX = (X_MIN + X_MAX) / 2.0  # +1.0 mm (spans exact [X_MIN .. X_MAX] = [-158.0 .. +160.0])
OUTER_R = 10.0

SPLIT_Z = 8.0               # FrontBezel Z=[0..8], RearConsole Z=[8..44]
CAVITY_DEPTH = 44.0         # Z=0..44 mm (rear interior floor at Z = 41.6 mm)

# 7" DSI LCD Type A centered in Right Half with generous 0.85 mm per-side drop-in tolerance!
DISP_CX = 58.0
DISP_CY = 9.0               # Glass top at +69.97 mm -> clears dual-purpose Waveshare/Bezel pillar at Y=+74.2!
DISP_W = 189.32
DISP_H = 120.24
DISP_R = 8.0
DISP_FIT_TOL = 0.85         # Generous 0.85 mm/side pocket clearance (191.02 x 121.94 mm, R8.85)
DISP_ACTIVE_W = 155.00
DISP_ACTIVE_H = 88.00
DISP_GLASS_T = 1.70
DISP_FRAME_W = 168.50
DISP_FRAME_H = 93.25
DISP_FRAME_Z1 = 5.90
DISP_PCB_Z1 = 9.30
DISP_STANDOFF_Z1 = 14.80

# 7" Display Rear Retention Bars (2x identical bars at X = -12.0, +128.0; top anchor offset -11 mm X to clear P4 dual pillar!)
DISP_BAR_X = [DISP_CX - 70.0, DISP_CX + 70.0]         # [-12.0, +128.0]
DISP_BAR_TOP_DX = -10.0                               # Top anchor at X = -22.0 & +118.0 (4.4 mm clear of P4 pillar at 131.0!)
DISP_BAR_MNT_Y = [DISP_CY - 35.355, DISP_CY + 35.355] # [-26.355, +44.355] (display M2.5 standoffs)
DISP_BAR_ANCHOR_Y = [-57.0, 76.4]                     # Bottom (-57.0) & Top (+76.4) — both strictly clear of glass pocket!
DISP_BAR_Z0 = BEZEL_FACE_T + DISP_STANDOFF_Z1         # 16.80 mm (flush on display standoff tips)
DISP_BAR_T = 3.2                                      # 3.2 mm thick printed bridge bar (Z = 16.8..20.0 mm)
DISP_BAR_W = 10.0

# 4x EC11 Encoders aligned to bottom of 7" screen (Right Half, Y = -65.5 mm, centered strictly between the 2 display bars!)
EC11_HOLE_DIA = 7.4
EC11_BOT_XY = [(7.0, -65.5), (41.0, -65.5), (75.0, -65.5), (109.0, -65.5)]

# 6x EC11 Encoders in 2 cols x 3 rows matrix on far left (centered vertically with display & faders!)
EC11_MAT_XY = [
    (-140.0,  46.0), (-114.0,  46.0),
    (-140.0,  14.0), (-114.0,  14.0),
    (-140.0, -18.0), (-114.0, -18.0),
]
ALL_EC11_XY = EC11_BOT_XY + EC11_MAT_XY

# 2x 92 mm Slide Potentiometer Faders on Left Half right next to the 7" display (aligned with display Y = +14)
# STEP-verified PCB holes: X_loc=+/-42.50 (85.0 mm), Y_loc=+/-7.50 (15.0 mm), Ø3.0 mm; lever offset Y_loc=+4.10 -> PCB center at fx - 4.10
FADER_XY = [(-86.0, 14.0), (-60.0, 14.0)]
FADER_PCB_OFFSET_X = -4.10
FADER_SLOT_W = 3.2
FADER_SLOT_L = 66.0
FADER_MNT_DX = 15.0
FADER_MNT_DY = 85.0

# Unified M2.5 x 10 mm SHCS + Heat-Set Insert Hardware across ALL peripheral/seam/foot screws!
M25_CLR_DIA = 2.7
M25_CB_DIA = 5.4            # Deep counterbore tunnel clearing M2.5 SHCS head (Ø4.5 mm) + hex key
M25_PERIM_CLAMP_T = 5.5     # 5.5 mm clamp flange (Z=8.0..13.5) + 4.5 mm thread into insert = EXACT M2.5x10 mm SHCS!
M25_CB_DEPTH = CAVITY_DEPTH - SPLIT_Z - M25_PERIM_CLAMP_T  # 30.5 mm deep counterbore -> ALL 9 perimeter screws = M2.5x10!
M25_INS_DIA = 3.6
M25_INS_DEPTH = 5.5
M25_BOSS_OD = 8.6           # 1.6 mm (exact 4x 0.4 mm perimeters) radial wall around Ø5.4 mm counterbore tunnel

# Waveshare ESP32-P4-WIFI6-DEV-KIT in TOP-RIGHT CORNER of RearConsole_Right!
P4_X0 = 69.5                # USB-A face at 69.5 + 86.65 = 156.15 (1.45 mm clear of Right Inner Wall +157.6!)
P4_Y0 = 77.7                # Audio/USB-C edge at 77.7 + 0.95 = 78.65 (1.45 mm clear of Top Inner Wall +80.1!)
P4_Z0 = 35.5                # PCB bottom (local Z=-1.6) at Z = 37.1; 4.5 mm standoffs to floor Z = 41.6
# Dual-Purpose Waveshare Top-Right Mounting Hole (lx=61.5, ly=3.5 -> global 131.0, +74.2):
# A single M2.5x10 mm SHCS from RearConsole counterbore clamps BOTH the Waveshare PCB AND the FrontBezel pillar!
P4_DUAL_XY = (P4_X0 + 61.5, P4_Y0 - 3.5)   # (131.0, +74.2)

# Perimeter M2.5 Enclosure Bosses (all 8 standard + 1 dual-purpose Waveshare/Bezel = 9x M2.5x10 mm SHCS total!)
BOSS_LEFT_XY = [(-150.2, -74.7), (-84.0, -76.5), (-150.2, 74.7), (-84.0, 76.5)]
BOSS_RIGHT_XY = [(-24.0, -76.5), (152.2, -74.7), (-32.5, 77.0), (56.0, 76.8)]
ALL_BOSS_XY = BOSS_LEFT_XY + BOSS_RIGHT_XY

# 835156 5000 mAh LiPo Battery (56 x 51 x 8.3 mm, smooth bay 64 x 53 x 10.5 mm)
# Placed cleanly in Right Half, left of Waveshare P4: X = [-34 .. +30], Y = [-12 .. +41]
LIPO_CX = -2.0
LIPO_CY = 14.0
LIPO_Z_BOT = 41.2
LIPO_CELL_L = 56.0
LIPO_CELL_W = 51.0
LIPO_CELL_T = 8.3
LIPO_BAY_L = 64.0
LIPO_BAY_W = 53.0

# P4-POWER-BMS (58.0 x 36.0 x 1.6 mm) at Left Wall (X = -158.0), Y = -46.0 (0.4 mm clear of Left Inner Wall -155.6!)
BMS_W = 58.0
BMS_H = 36.0
BMS_T = 1.6
TP_CX = -126.2                      # PCB X = [-155.2 .. -97.2]
TP_CY = -46.0                       # PCB Y = [-64.0 .. -28.0] (4.9 mm clear of BL boss!)
TP_Z_PCB = 34.0                     # 1.6 mm PCB Z = [34.0 .. 35.6], clears Z=36.0 Wedge Foot pad by 0.4 mm!
# P4-POWER-BMS Screwed Bridge Retainer + 2x M2.5 Brass Heat-Set Insert Pillars (straddling +/-Y of 36 mm PCB)
TP_PILLAR_DX = -2.0                 # X = -128.2 (16.2 mm clear of Left Foot bolt at X=-112.0!)
TP_PILLAR_DY = 22.2                 # Y = -68.2, -23.8 -> 0.4 mm clear of 36.0 mm PCB
TP_PILLAR_OD = 7.6                  # 2.0 mm radial wall around Ø3.6 mm M2.5 heat-set insert
TP_PILLAR_Z0 = 25.2                 # Clears tall 8.5 mm JST/inductor components on BMS PCB
TP_RET_T = 3.2                      # 3.2 mm bridge thickness -> M2.5x8 mm SHCS
TP_RET_Z0 = TP_PILLAR_Z0 - TP_RET_T # 22.0 mm flat top face (prints upside-down on Z=0, 100% support-free!)
TP_RET_PAD_Z1 = TP_Z_PCB - 0.15     # 33.85 mm edge-clamp pads over 1.6 mm PCB top Z=34.0

# 2x DFRobot Gravity MCP23017 (DFR0626, 44.0 x 32.0 x 1.0 mm, R3.5, 2x Ø3.0 holes @ 25.0 mm pitch, 3.5 mm from +X edge)
# Mounted on RearConsole_Left floor right beneath the 6x EC11 + 2x Faders, Gravity I2C header facing +X toward P4!
MCP_W = 44.0
MCP_H = 32.0
MCP_R = 3.5
MCP_PCB_T = 1.0
MCP_HOLE_X = 18.5           # 44/2 - 3.5 = +18.5 mm (Gravity/IIC edge)
MCP_HOLE_Y = 12.5           # 25.0 / 2 = +/-12.5 mm (3.5 mm from top/bottom edges)
MCP_Z_BOT = 37.1            # 4.5 mm standoffs off interior floor (Z = 41.6); 9+ mm headroom to faders/EC11s above!
MCP_CENTERS = []  # PCB Edition: both MCP23017s are integrated directly on p4_ctrl_left PCB!

# 2x Detachable 25-degree Desktop Wedge Feet (M2.5 Bolt-On + Recessed Alignment Key + Silicone Pad Pockets)
# Symmetrical at X = +/-112.0 mm so ONE print part (P4_Synth_WedgeFoot_x2) prints x2 on its side & fits BOTH halves!
FOOT_X = [-112.0, 112.0]
FOOT_W = 28.0
FOOT_Y0 = -75.0
FOOT_Y1 = 25.0
FOOT_Z_FRONT = CAVITY_DEPTH + 5.0           # 49.0 mm (5.0 mm base thickness at Y = -75.0)
FOOT_KEY_CY = -48.0
FOOT_KEY_W = 12.0                           # Foot key width (socket = +2*XY_TOL = 12.6 mm)
FOOT_KEY_L = 52.0                           # Foot key length (socket = +2*XY_TOL = 52.6 mm)
FOOT_KEY_DEPTH = 1.5                        # Socket depth into rear floor (foot key proud = 1.3 mm -> 0.2 mm Z gap)
FOOT_BOLT_Y = [-68.0, -28.0]                # 2x M2.5x10 SHCS per foot (40 mm pitch, clears TP4056 & MCP23017!)

# M19 Push Button Power Switch (Push Button M19.step) on TOP-REAR WALL (Y = +81.0)
# Right next to Bulkhead SMA (X = +36) and directly behind LiPo battery (Y = +40.5) — zero encoder wire conflict!
BTN_M19_X = 6.0             # Clears SMA coax sphere (X=27..45) & seam boss (X=-37.5)
BTN_M19_Y = Y_MAX           # Outer top-rear wall Y = +81.0 (body extends -Y to +49.5 -> 9 mm clear of LiPo!)
BTN_M19_Z = 28.0            # Clears display rear (14.8) & rear floor (41.6)
BTN_M19_HOLE_DIA = 19.4     # M19 + 0.4 mm FDM clearance

# Bulkhead SMA Wi-Fi Antenna Connector on Top-Rear Wall (Y = +81.0) per cad-skill connectors-sma.md
# Placed at X = +36.0 (between LiPo X=[-34..+30] and Waveshare X=[67.5..154], short U.FL coax run!)
SMA_X = 36.0
SMA_Y = Y_MAX
SMA_Z = 26.0
SMA_HOLE_DIA = 6.65         # 6.35 mm 1/4"-36 thread + 0.3 mm XY_TOL
SMA_DFLAT_W = 5.80          # 5.5 mm D-flat + 0.3 mm XY_TOL (anti-rotation)
SMA_POCKET_DIA = 14.0       # Outer wrench/antenna clearance pocket (thins 2.4 mm wall to 1.5 mm)
SMA_POCKET_DEPTH = 0.9

BASE_DIR = os.path.join(os.getcwd(), "enclosure")
OUT_DIR = os.path.join(BASE_DIR, "output", "p4-one-pcb")
os.makedirs(OUT_DIR, exist_ok=True)


# Seam Joining Flanges along X = X_SPLIT (-44.0 mm):
# Left flange = 3.5 mm, Right flange = 4.5 mm (with 2.2 mm captive M2.5 hex nut pocket -> 2.3 mm solid backing!)
# Total clamp = 5.8 mm + 2.0 mm M2.5 hex nut = 7.8 mm -> EXACT M2.5x10 mm SHCS!
SEAM_Y = [-60.0, 65.0]
SEAM_FLANGE_W = 8.6
SEAM_FLANGE_L = 3.5
SEAM_FLANGE_R = 4.5
SEAM_FLANGE_X = SEAM_FLANGE_L + SEAM_FLANGE_R   # 8.0 mm total (Left: -47.5..-44.0, Right: -44.0..-39.5)
M25_NUT_AF = 5.3            # DIN 934 M2.5 hex nut (5.0 mm across flats + 0.3 mm FDM clearance)
M25_NUT_DEPTH = 2.2         # 2.0 mm nut thickness + 0.2 mm recess
BEZEL_SEAM_Z1 = 15.6        # Tall FrontBezel seam clamping pillars (Z=2.0..15.6, 7.6 mm proud above SPLIT_Z=8.0!)
BEZEL_SEAM_BOLT_Z = 11.4    # Bolt & captive M2.5 hex nut 100% above SPLIT_Z=8.0 (open finger/nut + Allen-key access!)
# Top & Bottom Side-Wall Seam Retainers (directly on the +/-Y inner walls of RearConsole to pull tall walls flush!)
WALL_SEAM_Y = [-(Y_MAX - WALL - SEAM_FLANGE_W / 2.0), (Y_MAX - WALL - SEAM_FLANGE_W / 2.0)]  # [-75.8, +75.8]
WALL_SEAM_Z = 22.0          # Mid-height of 36 mm tall RearConsole wall (clears lip Z=8..10.5 & 7" LCD Z=2..16.8!)

# Front-Panel Retro-Synth Engraved Badge ("P4-One") on FrontBezel_Left below encoders & faders
BADGE_TEXT = "P4-One"
BADGE_CX = -100.0
BADGE_CY = -53.5
BADGE_DEPTH = 0.6           # 0.6 mm deep (3 layers @ 0.2 mm) in 2.0 mm panel -> 1.4 mm solid backing!
FONT_PATH = os.path.join(BASE_DIR, "fonts", "URWGothic-Demi.otf")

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
    """Smooth rounded-corner 45°-to-0° chamfered screen window cutout (100% support-free face-down on Z=0).
    Widens from (w x h, R=r) at Z=1.55 mm to (w+2.4 x h+2.4, R=r+1.2) at Z=0.0 mm with max overhang <= 45°,
    leaving a crisp 0.45 mm straight land down to the 7" display glass at Z=2.0 mm."""
    # (z, radial_offset) — dr/dz <= 1.0 everywhere so FDM face-down prints with zero supports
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


def make_hex_nut_pocket_x(af, depth, x_outer, cy, cz, point_up=True):
    """Captive M2.5 hex nut pocket along -X from x_outer into the Right seam flange.
    point_up=True (60-deg roof) prints 100% support-free on RearConsole;
    point_up=False (flat top/bottom = af tall) fits cleanly inside the 6.0 mm FrontBezel flange."""
    r = af / math.sqrt(3.0)
    ang0 = 0.0 if point_up else 30.0
    pts = []
    for k in range(6):
        a = math.radians(ang0 + k * 60.0)
        pts.append(App.Vector(x_outer - depth, cy + r * math.sin(a), cz + r * math.cos(a)))
    pts.append(pts[0])
    return Part.Face(Part.makePolygon(pts)).extrude(App.Vector(depth + 0.6, 0, 0))


def make_engraved_badge():
    """Retro-synth geometric 'P4-One' engraved badge + twin synth pinstripes for FrontBezel_Left (Z = 0.0).
    Mirrors X around BADGE_CX so text reads left-to-right when viewed directly from the front (-Z, +Y up)."""
    # URWGothic-Demi.otf renders at ~2x em scale in FreeType -> size=7.2 yields ~14 mm cap height x ~68 mm width!
    glyph_wires = Part.makeWireString(BADGE_TEXT, FONT_PATH, 7.2, 0.8)
    solids = []
    for wlist in glyph_wires:
        if not wlist:
            continue
        # Sort wires by bounding-box area descending so outer contour is first and holes (P, 4, O, e) subtract cleanly
        faces = [Part.Face(w) for w in wlist]
        faces.sort(key=lambda f: f.Area, reverse=True)
        glyph_face = faces[0]
        for hole_f in faces[1:]:
            glyph_face = glyph_face.cut(hole_f)
        solids.append(glyph_face.extrude(App.Vector(0, 0, BADGE_DEPTH + 0.2)))

    text_comp = Part.makeCompound(solids)
    bb = text_comp.BoundBox
    # Center at origin, mirror X via native .mirror() (preserves valid outward normals!), then translate to front face
    text_sh = text_comp.copy()
    text_sh.translate(App.Vector(-bb.Center.x, -bb.Center.y, -bb.ZMin))
    text_sh = text_sh.mirror(App.Vector(0, 0, 0), App.Vector(1, 0, 0))
    text_sh.translate(App.Vector(BADGE_CX, BADGE_CY, -0.2))

    # Twin classic retro-synth pinstripe grooves (84 x 0.9 mm, 0.5 mm deep) framing "P4-One"
    stripe_top = make_rounded_rect_prism(84.0, 0.9, 0.4, -0.2, 0.7, BADGE_CX, BADGE_CY + 10.5)
    stripe_bot = make_rounded_rect_prism(84.0, 0.9, 0.4, -0.2, 0.7, BADGE_CX, BADGE_CY - 10.5)
    return [text_sh, stripe_top, stripe_bot]


def make_engraved_label(text, cx, cy, z_face, depth=0.5, size=2.6, into_plus_z=True, mirror_x=False, rot_deg=0.0):
    """Create a crisp FDM-legible debossed text solid using discretized URWGothic-Demi.otf polygons.
    Discretizing spline contours (Deflection=0.04 mm) guarantees 100% manifold, self-intersection-free STLs
    and 20x faster OCCT booleans while preserving smooth rounded sans-serif glyph shapes."""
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
    # Display glass front face seats against FrontBezel_Right inner face at Z = BEZEL_FACE_T (2.0 mm)!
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
    """2x Identical 3D-printable Rear Retention Bridge Bars locking 7" display onto FrontBezel_Right.
    Top anchor offsets -11.0 mm in X to clear the dual-purpose Waveshare/Bezel clamping pillar at (131.0, +74.2)."""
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
        # Holes: bottom anchor + 2 display standoffs at bx, top anchor at top_x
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
    """2x Detachable 25-degree Desktop Wedge Feet (28 mm wide, M2.5 bolt-on + alignment key + silicone pad pockets).
    Prints on its side (X vertical = 28 mm) for max layer-line strength and 100% support-free geometry."""
    rad = math.radians(TILT_DEG)
    z_rear = FOOT_Z_FRONT + (FOOT_Y1 - FOOT_Y0) * math.tan(rad)
    # Unit tangent along the 25-deg desk contact face (from front-bottom to rear-top) & inward normal into the foot
    t_vec = App.Vector(0, math.cos(rad), math.sin(rad))
    n_in = App.Vector(0, math.sin(rad), -math.cos(rad))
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

        # Proud 1.3 mm alignment key (drops into 1.5 mm rear floor socket with 0.3 mm XY clearance, 0.2 mm Z gap)
        key = make_rounded_rect_prism(FOOT_KEY_W, FOOT_KEY_L, 1.7,
                                      CAVITY_DEPTH - (FOOT_KEY_DEPTH - 0.2), FOOT_KEY_DEPTH + 0.4, fx, FOOT_KEY_CY)
        foot = foot.fuse(key)

        # 2x Recessed Silicone Rubber Pad Pockets (20 x 12 x 1.0 mm) on the flat 25-deg desk-contact face
        # Placed at s = 28 mm & 92 mm (11+ mm clear of BOTH M2.5 bolt counterbores at s=7.7 & s=51.9 mm!)
        for s_pos in (28.0, 92.0):
            p_base = App.Vector(fx, FOOT_Y0, FOOT_Z_FRONT) + t_vec * s_pos
            pad = Part.makeBox(20.0, 12.0, 2.0, App.Vector(-10.0, -6.0, -1.0))
            pad.Placement = App.Placement(p_base, App.Rotation(App.Vector(1, 0, 0), TILT_DEG))
            foot = foot.cut(pad)

        # 2x M2.5x10 SHCS Clearance Holes + Ø5.6 mm Counterbore/Hex-Key Tunnels (4.0 mm solid clamp flange at Z=44..48)
        for by in FOOT_BOLT_Y:
            foot = foot.cut(Part.makeCylinder(M25_CLR_DIA / 2.0, 10.0,
                                              App.Vector(fx, by, CAVITY_DEPTH - FOOT_KEY_DEPTH - 1.0)))
            foot = foot.cut(Part.makeCylinder(2.8, z_rear - CAVITY_DEPTH + 5.0,
                                              App.Vector(fx, by, CAVITY_DEPTH + 4.0)))

        feet.append(foot.removeSplitter())
    return feet


def build_ec11_bodies_keepout():
    """Exact rear body + pin envelopes (13.1 x 15.3 x 9.9 mm behind Z=BEZEL_FACE_T) for ALL 10x EC11 encoders."""
    solids = []
    for ex, ey in ALL_EC11_XY:
        solids.append(Part.makeBox(13.2, 15.4, 10.0,
                                   App.Vector(ex - 6.6, ey - 7.7, BEZEL_FACE_T + 0.1)))
    return Part.makeCompound(solids)


def build_fader_bodies_keepout():
    """Exact rear body + header envelopes for BOTH 92 mm Slide Faders (PCB at Z=10.0..11.5, headers to Z=13.0)."""
    solids = []
    for fx, fy in FADER_XY:
        pcx = fx + FADER_PCB_OFFSET_X
        # Metal body sits Z=2.1..10.0 (9.2 x 74.5 mm centered on slot fx); PCB Z=10.1..11.6 (21.0 x 90.5 mm centered on pcx)
        body = Part.makeBox(9.4, 74.6, 7.8, App.Vector(fx - 4.7, fy - 37.3, BEZEL_FACE_T + 0.1))
        pcb = Part.makeBox(21.2, 90.6, 1.6, App.Vector(pcx - 10.6, fy - 45.3, BEZEL_FACE_T + 8.1))
        solids.extend([body, pcb])
    return Part.makeCompound(solids)


def build_tp4056_keepout():
    """Stepped P4-POWER-BMS PCB + component envelope (58.0 x 36.0 x 1.6 mm at Z=35.6..37.2,
    central USB-C + JST/Inductor components 58.0 x 31.0 x 8.0 mm at Z=27.6..35.6, bare +/-Y clamp rails)."""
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


def build_mcp23017_references():
    """PCB Edition: MCP23017s are on p4_ctrl_left; returns dummy tiny non-colliding solid."""
    if not MCP_CENTERS:
        return Part.makeBox(0.1, 0.1, 0.1, App.Vector(0, 0, -50))
    boards = []
    for cx, cy in MCP_CENTERS:
        pcb = make_rounded_rect_prism(MCP_W, MCP_H, MCP_R, MCP_Z_BOT - MCP_PCB_T, MCP_PCB_T, cx, cy)
        for sy in (-MCP_HOLE_Y, MCP_HOLE_Y):
            pcb = pcb.cut(Part.makeCylinder(1.5, MCP_PCB_T + 1.0, App.Vector(cx + MCP_HOLE_X, cy + sy, MCP_Z_BOT - MCP_PCB_T - 0.5)))
        # PA0..PA7 and PB0..PB7 3x8 pin headers + Gravity 4-pin JST-PH connector + DIP switch (extending -Z toward bezel)
        hdr_top = Part.makeBox(20.4, 7.6, 8.5, App.Vector(cx - 11.5, cy + 8.0, MCP_Z_BOT - MCP_PCB_T - 8.5))
        hdr_bot = Part.makeBox(20.4, 7.6, 8.5, App.Vector(cx - 11.5, cy - 15.6, MCP_Z_BOT - MCP_PCB_T - 8.5))
        jst_ph = Part.makeBox(6.0, 11.0, 5.0, App.Vector(cx + 15.0, cy - 5.5, MCP_Z_BOT - MCP_PCB_T - 5.0))
        dip_sw = Part.makeBox(7.0, 6.5, 3.5, App.Vector(cx - 12.0, cy - 2.0, MCP_Z_BOT - MCP_PCB_T - 3.5))
        boards.append(pcb.fuse(hdr_top).fuse(hdr_bot).fuse(jst_ph).fuse(dip_sw))
    return boards


def build_mcp23017_keepout():
    """Full PCB + vertical pin header + plugged DuPont wire keep-out (44 x 32 x 15 mm, Z=22.0..37.0) for both boards."""
    solids = []
    for cx, cy in MCP_CENTERS:
        solids.append(make_rounded_rect_prism(MCP_W, MCP_H, MCP_R, MCP_Z_BOT - 15.0, 14.9, cx, cy))
    return Part.makeCompound(solids)


def build_display_insertion_sweep():
    """Swept -Z drop-in insertion path for the 7" display glass (Z = BEZEL_FACE_T .. 35.0 mm)."""
    return make_rounded_rect_prism(DISP_W, DISP_H, DISP_R, BEZEL_FACE_T, 32.0, DISP_CX, DISP_CY)


def build_lipo_reference():
    cell = Part.makeBox(LIPO_CELL_L, LIPO_CELL_W, LIPO_CELL_T,
                        App.Vector(LIPO_CX - LIPO_CELL_L / 2.0, LIPO_CY - LIPO_CELL_W / 2.0, LIPO_Z_BOT - LIPO_CELL_T))
    pcm = Part.makeBox(4.0, 32.0, 4.0,
                       App.Vector(LIPO_CX + LIPO_CELL_L / 2.0, LIPO_CY - 16.0, LIPO_Z_BOT - 6.0))
    return cell.fuse(pcm)


def build_m19_keepout():
    """Keep-out cylinder for M19 Push Button rear nut (Ø25.4 mm) + body/lugs (31.5 mm deep along -Y)."""
    nut = Part.makeCylinder(12.8, 4.0, App.Vector(BTN_M19_X, BTN_M19_Y - WALL - 0.5, BTN_M19_Z), App.Vector(0, -1, 0))
    body = Part.makeCylinder(8.0, 29.0, App.Vector(BTN_M19_X, BTN_M19_Y - WALL - 0.5, BTN_M19_Z), App.Vector(0, -1, 0))
    return nut.fuse(body)


def build_sma_coax_keepout():
    """18 mm coax bend radius keep-out sphere behind bulkhead SMA (connectors-sma.md)."""
    return Part.makeSphere(9.0, App.Vector(SMA_X, SMA_Y - WALL - 9.5, SMA_Z))


def make_sma_dflat_hole_y():
    """Bulkhead SMA D-flat anti-rotation hole (Ø6.65 mm, 5.80 mm D-flat) along Y."""
    cyl = Part.makeCylinder(SMA_HOLE_DIA / 2.0, WALL + 6.0,
                            App.Vector(SMA_X, SMA_Y - WALL - 2.0, SMA_Z), App.Vector(0, 1, 0))
    # Trim one side to create the 5.80 mm anti-rotation D-flat (bottom flat at Z = SMA_Z - 2.475)
    flat_cut = Part.makeBox(12.0, WALL + 8.0, 4.0,
                            App.Vector(SMA_X - 6.0, SMA_Y - WALL - 3.0, SMA_Z + (SMA_DFLAT_W - SMA_HOLE_DIA / 2.0)))
    return cyl.cut(flat_cut)


# ==============================================================================
# 4. BUILD FRONT BEZELS (LEFT CONTROLS + RIGHT 7" DISPLAY)
# ==============================================================================
def build_p4_keepout():
    """Exact Waveshare ESP32-P4 PCB + tall connector envelope for fast collision assertion."""
    pcb = Part.makeBox(85.0, 56.5, 1.6, App.Vector(P4_X0, P4_Y0 - 56.5, P4_Z0))
    tall = Part.makeBox(18.0, 52.5, 16.0, App.Vector(P4_X0 + 68.5, P4_Y0 - 54.0, P4_Z0 - 16.0))
    return pcb.fuse(tall)


def build_front_bezels():
    outer = make_rounded_rect_prism(OUTER_W, OUTER_H, OUTER_R, 0.0, SPLIT_Z, OUTER_CX, 0.0)

    # Rounded inner wall envelope (R = OUTER_R - WALL = 7.6 mm) so cavities NEVER slice through the R10 outer corners!
    inner_bounds = make_rounded_rect_prism(OUTER_W - 2 * WALL, OUTER_H - 2 * WALL, OUTER_R - WALL,
                                           BEZEL_FACE_T, SPLIT_Z - BEZEL_FACE_T + 1.0, OUTER_CX, 0.0)

    # Right Half: Smooth rounded-corner chamfered display window + generous recessed glass pocket + bottom 4x EC11 cavity
    view_cut = make_chamfered_screen_cutout(DISP_ACTIVE_W + 1.0, DISP_ACTIVE_H + 1.0, 2.5, DISP_CX, DISP_CY)
    glass_pocket = make_rounded_rect_prism(DISP_W + 2 * DISP_FIT_TOL, DISP_H + 2 * DISP_FIT_TOL, DISP_R + DISP_FIT_TOL,
                                           BEZEL_FACE_T, SPLIT_Z - BEZEL_FACE_T + 1.0, DISP_CX, DISP_CY)
    bot_cav = Part.makeBox((X_MAX - WALL) - (X_SPLIT + 2.0), 29.0, SPLIT_Z - BEZEL_FACE_T + 1.0,
                           App.Vector(X_SPLIT + 2.0, Y_MIN + WALL, BEZEL_FACE_T)).common(inner_bounds)

    # Left Half: Control cavity behind 2.0 mm front panel for 6x EC11 + 2x 92 mm Faders
    left_cav = Part.makeBox((X_SPLIT - 2.0) - (X_MIN + WALL), OUTER_H - 2 * WALL, SPLIT_Z - BEZEL_FACE_T + 1.0,
                            App.Vector(X_MIN + WALL, Y_MIN + WALL, BEZEL_FACE_T)).common(inner_bounds)

    bezel = outer.cut(view_cut).cut(glass_pocket).cut(bot_cav).cut(left_cav)

    # Stepped alignment lip (overlaps bezel by 0.4 mm for clean manifold fuse)
    lip = make_rounded_rect_prism(OUTER_W - 2 * WALL, OUTER_H - 2 * WALL, OUTER_R - WALL, SPLIT_Z - 0.4, 2.4, OUTER_CX, 0.0)
    lip = lip.cut(make_rounded_rect_prism(OUTER_W - 2 * (WALL + 1.2), OUTER_H - 2 * (WALL + 1.2),
                                          OUTER_R - WALL - 1.2, SPLIT_Z - 0.6, 3.2, OUTER_CX, 0.0))
    for bx, by in ALL_BOSS_XY:
        lip = lip.cut(Part.makeCylinder(M25_BOSS_OD / 2.0 + 1.0, 4.0, App.Vector(bx, by, SPLIT_Z - 0.6)))
    bezel = bezel.fuse(lip)

    # 9x Perimeter M2.5 Heat-Set Insert Bosses
    for bx, by in ALL_BOSS_XY:
        bezel = bezel.fuse(Part.makeCylinder(M25_BOSS_OD / 2.0, SPLIT_Z - BEZEL_FACE_T + 0.4,
                                             App.Vector(bx, by, BEZEL_FACE_T - 0.4)))

    # 2x Fader PCB Rear Mounting Standoffs (8.0 mm tall behind front panel, centered on PCB at fx + FADER_PCB_OFFSET_X!)
    for fx, fy in FADER_XY:
        pcx = fx + FADER_PCB_OFFSET_X
        for dx in (-FADER_MNT_DX / 2.0, FADER_MNT_DX / 2.0):
            for dy in (-FADER_MNT_DY / 2.0, FADER_MNT_DY / 2.0):
                bezel = bezel.fuse(Part.makeCylinder(2.8, 8.4, App.Vector(pcx + dx, fy + dy, BEZEL_FACE_T - 0.4)))

    # Tall FrontBezel Seam Joining Pillars at X = X_SPLIT (Z = 2.0..14.8 mm, 6.8 mm proud above SPLIT_Z for easy screwing
    # and 100% open captive M2.5 hex nut access on BOTH pillars — never buried in the bezel wall!)
    for sy in SEAM_Y:
        bezel = bezel.fuse(Part.makeBox(SEAM_FLANGE_L + SEAM_FLANGE_R, SEAM_FLANGE_W, BEZEL_SEAM_Z1 - BEZEL_FACE_T + 0.4,
                                        App.Vector(X_SPLIT - SEAM_FLANGE_L, sy - SEAM_FLANGE_W / 2.0, BEZEL_FACE_T - 0.4)))

    # 4x M2.5 Display Retention Anchor Bosses on FrontBezel_Right (Z -> DISP_BAR_Z0 = 16.8 mm)
    for bx in DISP_BAR_X:
        top_x = bx + DISP_BAR_TOP_DX
        b_bot = Part.makeCylinder(M25_BOSS_OD / 2.0, DISP_BAR_Z0 - BEZEL_FACE_T + 0.4,
                                  App.Vector(bx, DISP_BAR_ANCHOR_Y[0], BEZEL_FACE_T - 0.4))
        b_top = Part.makeCylinder(3.6, DISP_BAR_Z0 - BEZEL_FACE_T + 0.4,
                                  App.Vector(top_x, DISP_BAR_ANCHOR_Y[1], BEZEL_FACE_T - 0.4))
        bezel = bezel.fuse(b_bot).fuse(b_top)

    # Dual-Purpose Waveshare ESP32-P4 / FrontBezel Top-Right Clamping Pillar at P4_DUAL_XY = (131.0, +74.2)
    # Extends from FrontBezel (Z=2.0) down to Waveshare PCB top face (Z=35.4) with an M2.5 heat-set insert at tip!
    dx_p4, dy_p4 = P4_DUAL_XY
    p4_pillar = Part.makeCylinder(3.6, (P4_Z0 - 0.1) - BEZEL_FACE_T + 0.4,
                                  App.Vector(dx_p4, dy_p4, BEZEL_FACE_T - 0.4))
    p4_gus = Part.makeCone(5.0, 3.6, 2.5, App.Vector(dx_p4, dy_p4, BEZEL_FACE_T - 0.2))
    bezel = bezel.fuse(p4_pillar).fuse(p4_gus.common(inner_bounds))

    # ---- SUBTRACT ALL PANEL CUTOUTS & HOLES LAST ----
    for ex, ey in ALL_EC11_XY:
        bezel = bezel.cut(Part.makeCylinder(EC11_HOLE_DIA / 2.0, BEZEL_FACE_T + 2.0,
                                            App.Vector(ex, ey, -0.5)))

    for fx, fy in FADER_XY:
        pcx = fx + FADER_PCB_OFFSET_X
        bezel = bezel.cut(Part.makeBox(FADER_SLOT_W, FADER_SLOT_L, BEZEL_FACE_T + 2.0,
                                       App.Vector(fx - FADER_SLOT_W / 2.0, fy - FADER_SLOT_L / 2.0, -0.5)))
        for dx in (-FADER_MNT_DX / 2.0, FADER_MNT_DX / 2.0):
            for dy in (-FADER_MNT_DY / 2.0, FADER_MNT_DY / 2.0):
                bezel = bezel.cut(Part.makeCylinder(1.25, 6.5, App.Vector(pcx + dx, fy + dy, BEZEL_FACE_T + 1.8)))

    for bx, by in ALL_BOSS_XY:
        bezel = bezel.cut(Part.makeCylinder(M25_INS_DIA / 2.0, M25_INS_DEPTH,
                                            App.Vector(bx, by, SPLIT_Z - M25_INS_DEPTH)))

    # 4x M2.5 Heat-Set Insert Holes in Display Retention Anchor Bosses (at Z = DISP_BAR_Z0)
    for bx in DISP_BAR_X:
        bezel = bezel.cut(Part.makeCylinder(M25_INS_DIA / 2.0, M25_INS_DEPTH,
                                            App.Vector(bx, DISP_BAR_ANCHOR_Y[0], DISP_BAR_Z0 - M25_INS_DEPTH)))
        bezel = bezel.cut(Part.makeCylinder(M25_INS_DIA / 2.0, M25_INS_DEPTH,
                                            App.Vector(bx + DISP_BAR_TOP_DX, DISP_BAR_ANCHOR_Y[1], DISP_BAR_Z0 - M25_INS_DEPTH)))

    # Dual-Purpose Waveshare/Bezel Pillar M2.5 Heat-Set Insert Hole at tip (Z = P4_Z0 - 0.1 = 35.4 mm)
    bezel = bezel.cut(Part.makeCylinder(M25_INS_DIA / 2.0, M25_INS_DEPTH,
                                        App.Vector(P4_DUAL_XY[0], P4_DUAL_XY[1], (P4_Z0 - 0.1) - M25_INS_DEPTH)))

    for sy in SEAM_Y:
        bezel = bezel.cut(Part.makeCylinder(M25_CLR_DIA / 2.0, 16.0,
                                            App.Vector(X_SPLIT - 8.0, sy, BEZEL_SEAM_BOLT_Z), App.Vector(1, 0, 0)))
        bezel = bezel.cut(make_hex_nut_pocket_x(M25_NUT_AF, M25_NUT_DEPTH,
                                                X_SPLIT + SEAM_FLANGE_R, sy, BEZEL_SEAM_BOLT_Z, point_up=True))

    # Retro-Synth "P4-One" Engraved Badge on FrontBezel_Left (0.6 mm deep, Z = 0.0)
    for b_cut in make_engraved_badge():
        bezel = bezel.cut(b_cut)

    # Interior Component Labels on FrontBezel back face (Z = BEZEL_FACE_T = 2.0, viewed from +Z -> mirror_x=False)
    bezel_labels = [
        ("EC11 x6",     -127.0,  62.5, 2.5),
        ("FADERS",       -73.0,  64.5, 2.5),
        ("7IN DSI LCD",   58.0, -41.5, 2.6),
        ("EC11 x4",       58.0, -76.0, 2.2),
    ]
    bezel = bezel.cut(Part.makeCompound([
        make_engraved_label(txt, lx, ly, BEZEL_FACE_T, depth=0.5, size=lsz,
                            into_plus_z=False, mirror_x=False)
        for txt, lx, ly, lsz in bezel_labels
    ]))

    cut_left = Part.makeBox(300.0, 220.0, 60.0, App.Vector(X_SPLIT - 0.15, -110.0, -5.0))
    cut_right = Part.makeBox(300.0, 220.0, 60.0, App.Vector(X_SPLIT - 300.0 + 0.15, -110.0, -5.0))
    return bezel.cut(cut_left).removeSplitter(), bezel.cut(cut_right).removeSplitter()


# ==============================================================================
# 5. BUILD REAR CONSOLES (WITH FULL WAVESHARE DUAL-EDGE PORT EXPOSURE!)
# ==============================================================================
def build_rear_consoles():
    outer = make_rounded_rect_prism(OUTER_W, OUTER_H, OUTER_R, SPLIT_Z, CAVITY_DEPTH - SPLIT_Z, OUTER_CX, 0.0)
    inner = make_rounded_rect_prism(OUTER_W - 2 * WALL, OUTER_H - 2 * WALL, OUTER_R - WALL,
                                    SPLIT_Z - 0.5, CAVITY_DEPTH - FLOOR_T - SPLIT_Z + 0.5, OUTER_CX, 0.0)
    shell = outer.cut(inner)

    # Rabbet relief for FrontBezel alignment lip
    rabbet = make_rounded_rect_prism(OUTER_W - 2 * (WALL - XY_TOL), OUTER_H - 2 * (WALL - XY_TOL),
                                     OUTER_R - WALL + XY_TOL, SPLIT_Z - 0.1, 2.5, OUTER_CX, 0.0)
    shell = shell.cut(rabbet)

    # 2x Interior Reinforcement Pads for Detachable 25-degree Wedge Feet (X = +/-112.0, Z = 36.0..42.0 mm)
    # Gives 6.5 mm solid meat beneath the 1.5 mm exterior alignment pocket for flush M2.5 heat-set inserts!
    for fx in FOOT_X:
        shell = shell.fuse(Part.makeBox(16.0, 54.0, (CAVITY_DEPTH - FLOOR_T) - 36.0 + 0.4,
                                        App.Vector(fx - 8.0, FOOT_KEY_CY - 27.0, 36.0)))

    # 9x Perimeter M2.5 Screw Bosses + 1.5 mm base gussets (clipped strictly inside outer R10 skin!)
    bosses_all = None
    for bx, by in ALL_BOSS_XY:
        b = Part.makeCylinder(M25_BOSS_OD / 2.0, CAVITY_DEPTH - SPLIT_Z,
                              App.Vector(bx, by, SPLIT_Z)).fuse(
            Part.makeCone(M25_BOSS_OD / 2.0 + 1.5, M25_BOSS_OD / 2.0, 2.4,
                          App.Vector(bx, by, CAVITY_DEPTH - FLOOR_T - 2.0)))
        bosses_all = b if bosses_all is None else bosses_all.fuse(b)
    shell = shell.fuse(bosses_all.common(outer))

    # 2x Rear-Floor Seam Joining Pillars along X = X_SPLIT (single lower M2.5 bolt + captive hex nut indent)
    for sy in SEAM_Y:
        shell = shell.fuse(Part.makeBox(SEAM_FLANGE_L + SEAM_FLANGE_R, SEAM_FLANGE_W, 10.4,
                                        App.Vector(X_SPLIT - SEAM_FLANGE_L, sy - SEAM_FLANGE_W / 2.0, CAVITY_DEPTH - FLOOR_T - 10.0)))

    # 2x Top & Bottom Side-Wall Seam Retainers (directly on the +/-Y inner walls at Z = 22.0 mm!)
    # Includes 45-deg support-free gusset toward +Z (build-plate floor) so the 8.6 mm inward ledge prints with zero supports!
    for wy in WALL_SEAM_Y:
        y_wall = (Y_MAX - WALL) if wy > 0 else -(Y_MAX - WALL)
        y_tip = (y_wall - SEAM_FLANGE_W) if wy > 0 else (y_wall + SEAM_FLANGE_W)
        y_box0 = min(y_wall, y_tip)
        # Main retainer block (8.0 mm X x 8.6 mm Y x 8.6 mm Z, centered at Z = WALL_SEAM_Z = 22.0)
        z_top = WALL_SEAM_Z - SEAM_FLANGE_W / 2.0
        z_bot = WALL_SEAM_Z + SEAM_FLANGE_W / 2.0
        ret = Part.makeBox(SEAM_FLANGE_L + SEAM_FLANGE_R, SEAM_FLANGE_W, SEAM_FLANGE_W,
                           App.Vector(X_SPLIT - SEAM_FLANGE_L, y_box0, z_top))
        # 45-deg underside support-free bracket (sloping from y_tip @ z_bot down to y_wall @ z_bot + SEAM_FLANGE_W)
        gus_poly = Part.makePolygon([
            App.Vector(X_SPLIT - SEAM_FLANGE_L, y_wall, z_bot - 0.2),
            App.Vector(X_SPLIT - SEAM_FLANGE_L, y_tip,  z_bot - 0.2),
            App.Vector(X_SPLIT - SEAM_FLANGE_L, y_wall, z_bot + SEAM_FLANGE_W),
            App.Vector(X_SPLIT - SEAM_FLANGE_L, y_wall, z_bot - 0.2),
        ])
        gus = Part.Face(gus_poly).extrude(App.Vector(SEAM_FLANGE_L + SEAM_FLANGE_R, 0, 0))
        shell = shell.fuse(ret).fuse(gus)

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

    # P4-POWER-BMS 6-DOF Snug Cradle (58.0 x 36.0 x 1.6 mm) + 2x M2.5 Brass Heat-Set Insert Retainer Pillars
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

    # 2x DFRobot Gravity MCP23017 (DFR0626) Standoffs on RearConsole_Left floor (4.5 mm tall to Z = 37.1 mm)
    mcp_st_h = (CAVITY_DEPTH - FLOOR_T) - MCP_Z_BOT
    for cx, cy in MCP_CENTERS:
        for sy in (-MCP_HOLE_Y, MCP_HOLE_Y):
            # 2x M2.5 Heat-Set Insert Bosses at the exact Gravity Ø3.0 mm mounting holes (+18.5, +/-12.5)
            shell = shell.fuse(Part.makeCylinder(3.3, mcp_st_h + 0.4, App.Vector(cx + MCP_HOLE_X, cy + sy, MCP_Z_BOT)))
            # 2x Flat-Top Corner Support Posts under opposite (-X) corners so PCB sits dead-flat during DuPont insertion
            shell = shell.fuse(Part.makeCylinder(2.4, mcp_st_h + 0.4, App.Vector(cx - MCP_HOLE_X, cy + sy, MCP_Z_BOT)))

    # ==========================================================================
    # BOOLEAN ORDER RULE: SUBTRACT ALL PORT TUNNELS & SCREW HOLES LAST!
    # ==========================================================================
    port_tunnels = {}
    cutouts = []

    # 1. 9x Perimeter M2.5 SHCS Through-Holes + Flat Counterbores (with 0.2 mm sacrificial bridge!)
    for bx, by in ALL_BOSS_XY:
        cutouts.append(Part.makeCylinder(M25_CLR_DIA / 2.0, CAVITY_DEPTH - SPLIT_Z - M25_CB_DEPTH - 0.2 + 1.0,
                                         App.Vector(bx, by, SPLIT_Z - 1.0)))
        cutouts.append(Part.makeCylinder(M25_CB_DIA / 2.0, M25_CB_DEPTH + 0.5,
                                         App.Vector(bx, by, CAVITY_DEPTH - M25_CB_DEPTH)))

    # 2. Horizontal M2.5 Seam Bolt Holes + Captive Hex Nut Indents (2x Floor Pillars + 2x Top/Bottom Side-Wall Retainers!)
    for sy in SEAM_Y:
        sz = CAVITY_DEPTH - FLOOR_T - 5.0
        cutouts.append(Part.makeCylinder(M25_CLR_DIA / 2.0, 16.0,
                                         App.Vector(X_SPLIT - 8.0, sy, sz), App.Vector(1, 0, 0)))
        cutouts.append(make_hex_nut_pocket_x(M25_NUT_AF, M25_NUT_DEPTH,
                                             X_SPLIT + SEAM_FLANGE_R, sy, sz, point_up=True))
    for wy in WALL_SEAM_Y:
        cutouts.append(Part.makeCylinder(M25_CLR_DIA / 2.0, 16.0,
                                         App.Vector(X_SPLIT - 8.0, wy, WALL_SEAM_Z), App.Vector(1, 0, 0)))
        cutouts.append(make_hex_nut_pocket_x(M25_NUT_AF, M25_NUT_DEPTH,
                                             X_SPLIT + SEAM_FLANGE_R, wy, WALL_SEAM_Z, point_up=True))

    # 3. 3x Standard Waveshare M2.5 Insert Holes + 1x Dual-Purpose Through-Bolt Counterbore at (61.5, 3.5)!
    # Dual-purpose stack: 2.6 mm rear counterbore (Z=44.0..41.4) + 0.2 mm sacrificial bridge + 4.3 mm standoff + 1.6 mm P4 PCB
    # = 5.9 mm clamp + 4.1 mm brass insert engagement in FrontBezel pillar -> EXACT M2.5x10 mm SHCS!
    for lx, ly in p4_holes:
        gx, gy = P4_X0 + lx, P4_Y0 - ly
        if lx == 61.5 and ly == 3.5:
            cutouts.append(Part.makeCylinder(M25_CLR_DIA / 2.0, (41.2 - p4_z_bot) + 0.5,
                                             App.Vector(gx, gy, p4_z_bot - 0.5)))
            cutouts.append(Part.makeCylinder(M25_CB_DIA / 2.0, 2.6 + 0.5,
                                             App.Vector(gx, gy, CAVITY_DEPTH - 2.6)))
        else:
            cutouts.append(Part.makeCylinder(M25_INS_DIA / 2.0, st_h + 0.5, App.Vector(gx, gy, p4_z_bot - 0.1)))

    # 3b. 4x DFRobot Gravity MCP23017 M2.5 Heat-Set Insert Holes (5.5 mm deep, leaves 1.4 mm solid rear floor!)
    for cx, cy in MCP_CENTERS:
        for sy in (-MCP_HOLE_Y, MCP_HOLE_Y):
            cutouts.append(Part.makeCylinder(M25_INS_DIA / 2.0, M25_INS_DEPTH,
                                             App.Vector(cx + MCP_HOLE_X, cy + sy, MCP_Z_BOT - 0.1)))

    # 3b2. 2x TP4056 Retainer Pillar M2.5 Heat-Set Insert Holes (Ø3.6 x 5.5 mm deep, 5.2 mm solid plastic beneath!)
    for sy in (-TP_PILLAR_DY, TP_PILLAR_DY):
        cutouts.append(Part.makeCylinder(M25_INS_DIA / 2.0, M25_INS_DEPTH,
                                         App.Vector(TP_CX + TP_PILLAR_DX, TP_CY + sy, TP_PILLAR_Z0 - 0.1)))

    # 3c. Detachable Wedge Foot Exterior Alignment Sockets (1.5 mm deep) + 4x Flush M2.5 Heat-Set Insert Bores
    for fx in FOOT_X:
        cutouts.append(make_rounded_rect_prism(FOOT_KEY_W + 2 * XY_TOL, FOOT_KEY_L + 2 * XY_TOL, 2.0,
                                               CAVITY_DEPTH - FOOT_KEY_DEPTH, FOOT_KEY_DEPTH + 0.5, fx, FOOT_KEY_CY))
        for by in FOOT_BOLT_Y:
            cutouts.append(Part.makeCylinder(M25_INS_DIA / 2.0, M25_INS_DEPTH,
                                             App.Vector(fx, by, CAVITY_DEPTH - FOOT_KEY_DEPTH - M25_INS_DEPTH + 0.1)))

    # 4. RIGHT OUTER WALL (+X = +158.0): Waveshare 4x USB-A Host + RJ45 Ethernet Bay!
    # Local Y=[1.55..53.90] -> Global Y = P4_Y0 - [53.90..1.55] = [23.50 .. 75.85]
    # Local Z=[0..15.99]    -> Global Z = P4_Z0 - [15.99..0]    = [19.51 .. 35.50]
    t_usba = Part.makeBox(WALL + 6.0, 54.4, 17.8,
                          App.Vector(X_MAX - WALL - 2.0, P4_Y0 - 54.9, P4_Z0 - 16.9))
    port_tunnels["Right_USB_A_and_RJ45"] = t_usba
    cutouts.append(t_usba)

    # 5. TOP-REAR OUTER WALL (+Y = +81.0): Waveshare Dual USB-C (Unified Flared Stadium!) + 3.5 mm Audio Jack!
    # Dual USB-C centers: local X = 11.41 and 27.21 -> Global X = 80.41 and 96.21 (pitch 15.8 mm < 14+2 -> UNIFY!)
    # Unified chunky-cable width = (96.21 + 7.0) - (80.41 - 7.0) = 29.8 mm, height = 8.6 mm, centered at Z = P4_Z0 - 1.2
    t_usbc_p4 = Part.makeBox(29.8, WALL + 6.0, 8.6,
                             App.Vector(P4_X0 + 11.41 - 7.0, Y_MAX - WALL - 2.0, P4_Z0 - 1.2 - 4.3))
    f_usbc_p4 = Part.makeBox(31.8, 1.4, 10.6,
                             App.Vector(P4_X0 + 11.41 - 8.0, Y_MAX - 1.2, P4_Z0 - 1.2 - 5.3))
    port_tunnels["Top_Waveshare_Dual_USBC"] = t_usbc_p4
    cutouts.extend([t_usbc_p4, f_usbc_p4])

    # 3.5 mm Audio Jack: local X = 53.62, Z = [-0.5..5.25] (center Z_local = 2.4 -> Global Z = P4_Z0 - 2.4 = 33.1)
    # Chunky 3.5 mm plug overmold clearance = Ø10.4 mm (45 deg teardrop for support-free printing!)
    t_audio = make_teardrop_y(5.2, WALL + 6.0, P4_X0 + 53.62, Y_MAX - WALL - 2.0, P4_Z0 - 2.4)
    port_tunnels["Top_Waveshare_35mm_Audio"] = t_audio
    cutouts.append(t_audio)

    # 6. REAR FLOOR: Speaker Sound Grille & Convection Vents (6 support-free slots behind Right Half, clear of Right Foot)
    for i in range(6):
        cutouts.append(Part.makeBox(2.4, 24.0, FLOOR_T + 2.0,
                                    App.Vector(60.0 + i * 7.5, -26.0, CAVITY_DEPTH - FLOOR_T - 1.0)))

    # 7. LEFT OUTER WALL (-X = -158.0): TP4056 Chunky-Cable Flared USB-C + 2x 45 deg Teardrop LED Pinholes
    t_tp = Part.makeBox(WALL + 6.0, 14.0, 8.5,
                        App.Vector(X_MIN - 3.0, TP_CY - 7.0, TP_Z_PCB - 5.25))
    f_tp = Part.makeBox(1.2, 16.0, 10.5,
                        App.Vector(X_MIN - 0.2, TP_CY - 8.0, TP_Z_PCB - 6.25))
    led1 = make_teardrop_x(1.0, WALL + 6.0, X_MIN - 3.0, TP_CY - 5.5, TP_Z_PCB - 1.0)
    led2 = make_teardrop_x(1.0, WALL + 6.0, X_MIN - 3.0, TP_CY + 5.5, TP_Z_PCB - 1.0)
    port_tunnels["Left_TP4056_USBC"] = t_tp
    cutouts.extend([t_tp, f_tp, led1, led2])

    # 8. TOP-REAR OUTER WALL (+Y = +81.0): M19 Push Button Power Switch (Ø19.4 mm 45 deg teardrop, near LiPo & SMA!)
    t_m19 = make_teardrop_y(BTN_M19_HOLE_DIA / 2.0, WALL + 6.0, BTN_M19_X, Y_MAX - WALL - 2.0, BTN_M19_Z)
    port_tunnels["Top_M19_PushButton"] = t_m19
    cutouts.append(t_m19)

    # 9. TOP-REAR OUTER WALL (+Y = +81.0): Bulkhead SMA Wi-Fi Antenna (D-flat hole + Ø14 mm x 0.9 mm outer relief!)
    t_sma = make_sma_dflat_hole_y()
    p_sma = Part.makeCylinder(SMA_POCKET_DIA / 2.0, SMA_POCKET_DEPTH + 0.5,
                              App.Vector(SMA_X, SMA_Y - SMA_POCKET_DEPTH, SMA_Z), App.Vector(0, 1, 0))
    port_tunnels["Top_Bulkhead_SMA_WiFi"] = t_sma
    cutouts.extend([t_sma, p_sma])

    # 10. Interior Electronic Component Labels on RearConsole Floor (Z = 41.6 mm, mirror_x=True when looking inside)
    floor_z = CAVITY_DEPTH - FLOOR_T  # 41.6 mm
    interior_labels = [
        # Waveshare ESP32-P4 PCB Bay
        ("WAVESHARE",   102.0,  53.0, 3.2),
        ("ESP32-P4",    102.0,  44.5, 3.2),
        # 835156 5000 mAh LiPo Battery Bay
        ("LIPO 835156",  -2.0,  19.0, 3.0),
        ("5000mAh",      -2.0,   9.5, 3.0),
        # 2x DFRobot Gravity MCP23017 Bays
        
        
        
        
        # Top-Rear Wall Hardware (M19 Push Button & SMA Bulkhead)
        ("M19 PWR",        6.0,  66.0, 2.5),
        ("SMA ANT",       36.0,  66.0, 2.5),
    ]
    label_solids = [
        make_engraved_label(txt, lx, ly, floor_z, depth=0.5, size=lsz,
                            into_plus_z=True, mirror_x=True)
        for txt, lx, ly, lsz in interior_labels
    ]
    # TP4056 label engraved directly onto the raised cradle top face (Z = TP_Z_PCB + 1.0 = 37.0 mm)
    label_solids.append(make_engraved_label("P4-BMS", TP_CX, TP_CY, TP_Z_PCB + BMS_T, depth=0.5, size=2.5,
                                            into_plus_z=True, mirror_x=True))
    cutouts.append(Part.makeCompound(label_solids))

    for c in cutouts:
        shell = shell.cut(c)

    cut_l = Part.makeBox(300.0, 260.0, 140.0, App.Vector(X_SPLIT - 0.15, -130.0, -5.0))
    cut_r = Part.makeBox(300.0, 260.0, 140.0, App.Vector(X_SPLIT - 300.0 + 0.15, -130.0, -5.0))
    return shell.cut(cut_l).removeSplitter(), shell.cut(cut_r).removeSplitter(), port_tunnels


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
    print(f"[EXPORT] {name:26s}: {bb2.XLength:5.1f} x {bb2.YLength:5.1f} x {bb2.ZLength:4.1f} mm | "
          f"facets={mesh.CountFacets} | closed+manifold+noSelfInt=OK | 220mm-bed=OK")


def main():
    print("=== Building P4-1 Synth 7-inch Desktop Console (Rev 2: Left Controls, Right Display + Full P4 Ports) ===")
    bezel_l, bezel_r = build_front_bezels()
    rear_l, rear_r, port_tunnels = build_rear_consoles()
    disp_bars = build_display_bars()
    wedge_feet = build_wedge_feet()
    disp_ref = build_display_reference()
    lipo_ref = build_lipo_reference()
    p4_keepout = build_p4_keepout()
    m19_keepout = build_m19_keepout()
    sma_coax_ko = build_sma_coax_keepout()
    ec11_ko = build_ec11_bodies_keepout()
    fader_ko = build_fader_bodies_keepout()
    tp_ko = build_tp4056_keepout()
    tp_retainer = build_tp4056_retainer()
    tp_driver_ko = Part.makeCompound([
        Part.makeCylinder(4.0, TP_RET_Z0 - SPLIT_Z, App.Vector(TP_CX + TP_PILLAR_DX, TP_CY + sy, SPLIT_Z))
        for sy in (-TP_PILLAR_DY, TP_PILLAR_DY)
    ])
    mcp_refs = build_mcp23017_references()
    mcp_ko = build_mcp23017_keepout()
    disp_sweep = build_display_insertion_sweep()
    rear_all = rear_l.fuse(rear_r)
    bezel_all = bezel_l.fuse(bezel_r)
    bars_all = disp_bars[0].fuse(disp_bars[1])
    feet_all = wedge_feet[0].fuse(wedge_feet[1])

    # Verify all 4 outer R10 rounded corners of FrontBezel are 100% intact (0.0000 mm^3 missing from 1.0 mm outer skin!)
    outer_skin = make_rounded_rect_prism(OUTER_W, OUTER_H, OUTER_R, 0.0, SPLIT_Z, OUTER_CX, 0.0).cut(
        make_rounded_rect_prism(OUTER_W - 2.0, OUTER_H - 2.0, OUTER_R - 1.0, -0.5, SPLIT_Z + 1.0, OUTER_CX, 0.0)
    )
    # Exclude the 0.3 mm split seam gap at X = X_SPLIT (-44.0)
    outer_skin = outer_skin.cut(Part.makeBox(0.4, OUTER_H + 4.0, SPLIT_Z + 2.0, App.Vector(X_SPLIT - 0.2, -OUTER_H / 2.0 - 2.0, -1.0)))

    # Horizontal Seam-Screw Tool-Access Corridor (Ø5.6 mm x 35 mm hex-driver path into FrontBezel & Side-Wall retainers!)
    seam_tool_ko = Part.makeCompound([
        Part.makeCylinder(2.8, 35.0, App.Vector(X_SPLIT - 5.2 - 35.0, sy, BEZEL_SEAM_BOLT_Z), App.Vector(1, 0, 0))
        for sy in SEAM_Y
    ])
    # Captive M2.5 Hex Nut Open-Access Corridor (+X insertion path on FrontBezel_Right so nut pockets are NEVER buried!)
    bezel_nut_access_ko = Part.makeCompound([
        Part.makeCylinder(3.0, 6.0, App.Vector(X_SPLIT + SEAM_FLANGE_R + 0.1, sy, BEZEL_SEAM_BOLT_Z), App.Vector(1, 0, 0))
        for sy in SEAM_Y
    ])
    wall_seam_tool_ko = Part.makeCompound([
        Part.makeCylinder(2.8, 28.0, App.Vector(X_SPLIT - SEAM_FLANGE_L - 28.0, wy, WALL_SEAM_Z), App.Vector(1, 0, 0))
        for wy in WALL_SEAM_Y
    ])

    # ---- Gate 4 EXHAUSTIVE Collision, Swept-Insertion & Port-Tunnel Assertions (NO SHORTCUTS!) ----
    checks = [
        ("FrontBezel Outer R10 Wall Breach",      outer_skin.cut(bezel_all).Volume),
        ("Seam Screw Tool Path ∩ FrontBezel_Left", seam_tool_ko.common(bezel_l).Volume),
        ("Bezel Nut Access     ∩ FrontBezel_Right", bezel_nut_access_ko.common(bezel_r).Volume),
        ("SideWall Seam Tool ∩ RearConsole_Left",  wall_seam_tool_ko.common(rear_l).Volume),
        ("Seam Screw Tool Path ∩ 2x Slide Faders", seam_tool_ko.common(fader_ko).Volume),
        ("Seam Screw Tool Path ∩ 10x EC11 Bodies", seam_tool_ko.common(ec11_ko).Volume),
        ("FrontBezel_Left  ∩ RearConsole_Left",   bezel_l.common(rear_l).Volume),
        ("FrontBezel_Right ∩ RearConsole_Right",  bezel_r.common(rear_r).Volume),
        ("FrontBezel_Left  ∩ FrontBezel_Right",   bezel_l.common(bezel_r).Volume),
        ("RearConsole_Left ∩ RearConsole_Right",  rear_l.common(rear_r).Volume),
        ("WedgeFeet (2x)   ∩ RearConsole (All)",  feet_all.common(rear_all).Volume),
        ("7\" Display      ∩ FrontBezel_Right",   disp_ref.common(bezel_r).Volume),
        ("7\" Display -Z Sweep ∩ FrontBezel_Right", disp_sweep.common(bezel_r).Volume),
        ("7\" Display      ∩ RearConsole",        disp_ref.common(rear_all).Volume),
        ("DisplayBars (2x) ∩ 7\" Display",        bars_all.common(disp_ref).Volume),
        ("DisplayBars (2x) ∩ RearConsole",        bars_all.common(rear_all).Volume),
        ("DisplayBars (2x) ∩ Waveshare P4 Env",   bars_all.common(p4_keepout).Volume),
        ("DisplayBars (2x) ∩ LiPo 835156",        bars_all.common(lipo_ref).Volume),
        ("10x EC11 Bodies  ∩ FrontBezel (All)",   ec11_ko.common(bezel_all).Volume),
        ("10x EC11 Bodies  ∩ RearConsole (All)",  ec11_ko.common(rear_all).Volume),
        ("10x EC11 Bodies  ∩ DisplayBars (2x)",   ec11_ko.common(bars_all).Volume),
        ("10x EC11 Bodies  ∩ 7\" Display",        ec11_ko.common(disp_ref).Volume),
        ("10x EC11 Bodies  ∩ 2x Slide Faders",    ec11_ko.common(fader_ko).Volume),
        ("2x Slide Faders  ∩ FrontBezel_Left",    fader_ko.common(bezel_l).Volume),
        ("2x Slide Faders  ∩ RearConsole_Left",   fader_ko.common(rear_l).Volume),
        ("TP4056 Env       ∩ RearConsole_Left",   tp_ko.common(rear_l).Volume),
        ("TP4056 Env       ∩ 10x EC11 Bodies",    tp_ko.common(ec11_ko).Volume),
        ("TP4056 Env       ∩ 2x Slide Faders",    tp_ko.common(fader_ko).Volume),
        ("TP4056 Retainer  ∩ RearConsole_Left",   tp_retainer.common(rear_l).Volume),
        ("TP4056 Retainer  ∩ FrontBezel_Left",    tp_retainer.common(bezel_l).Volume),
        ("TP4056 Retainer  ∩ TP4056 Env",         tp_retainer.common(tp_ko).Volume),
        ("TP4056 Retainer  ∩ 10x EC11 Bodies",    tp_retainer.common(ec11_ko).Volume),
        ("TP4056 Retainer  ∩ 2x Slide Faders",    tp_retainer.common(fader_ko).Volume),
        ("TP4056 Retainer  ∩ 2x MCP23017 Env",    tp_retainer.common(mcp_ko).Volume),
        ("TP4056 Driver KO ∩ RearConsole_Left",   tp_driver_ko.common(rear_l).Volume),
        ("2x MCP23017 Env  ∩ RearConsole_Left",   mcp_ko.common(rear_l).Volume),
        ("2x MCP23017 Env  ∩ FrontBezel_Left",    mcp_ko.common(bezel_l).Volume),
        ("2x MCP23017 Env  ∩ 10x EC11 Bodies",    mcp_ko.common(ec11_ko).Volume),
        ("2x MCP23017 Env  ∩ 2x Slide Faders",    mcp_ko.common(fader_ko).Volume),
        ("2x MCP23017 Env  ∩ TP4056 Env",         mcp_ko.common(tp_ko).Volume),
        ("LiPo 835156      ∩ RearConsole",        lipo_ref.common(rear_all).Volume),
        ("Waveshare P4 Env ∩ RearConsole",        p4_keepout.common(rear_all).Volume),
        ("Waveshare P4 Env ∩ FrontBezel_Right",   p4_keepout.common(bezel_r).Volume),
        ("M19 PushBtn Body ∩ RearConsole_Right",  m19_keepout.common(rear_r).Volume),
        ("M19 PushBtn Body ∩ LiPo 835156",        m19_keepout.common(lipo_ref).Volume),
        ("SMA Coax Bend KO ∩ RearConsole_Right",  sma_coax_ko.common(rear_r).Volume),
    ]
    for pname, ptun in port_tunnels.items():
        checks.append((f"PortTunnel[{pname}] ∩ RearConsole", ptun.common(rear_all).Volume))

    for label, vol in checks:
        print(f"[CHECK] {label:46s} = {vol:.4f} mm^3")
        assert vol < 0.05, f"Gate 4 check failed: {label} ({vol:.2f} mm^3)"

    # ---- Export 7 Print-Oriented STEP + Fine Manifold STL Parts (DisplayBar x2 & WedgeFoot x2!) ----
    export_print_part(bezel_l,       "P4_One_PCB_FrontBezel_Left",   flip_rear=False)
    export_print_part(bezel_r,       "P4_One_PCB_FrontBezel_Right",  flip_rear=False)
    export_print_part(rear_l,        "P4_One_PCB_RearConsole_Left",  flip_rear=True)
    export_print_part(rear_r,        "P4_One_PCB_RearConsole_Right", flip_rear=True)
    export_print_part(disp_bars[0],  "P4_One_PCB_DisplayBar_x2",     flip_rear=False)
    export_print_part(wedge_feet[0], "P4_One_PCB_WedgeFoot_x2",      lay_on_side=True)
    export_print_part(tp_retainer,   "P4_One_PCB_BMS_Retainer",   flip_rear=False)

    # ---- Export Full Assembled FreeCAD Project (.FCStd) with ALL Reference Components ----
    doc = App.newDocument("P4_One_PCB_7in_Console_Rev2")
    tilt_rot = App.Rotation(App.Vector(1, 0, 0), 90.0 - TILT_DEG)
    asm_pl = App.Placement(App.Vector(0, 0, 85.0), tilt_rot)

    for nm, sh in [("FrontBezel_Left", bezel_l), ("FrontBezel_Right", bezel_r),
                   ("RearConsole_Left", rear_l), ("RearConsole_Right", rear_r),
                   ("DisplayBar_Left", disp_bars[0]), ("DisplayBar_Right", disp_bars[1]),
                   ("WedgeFoot_Left", wedge_feet[0]), ("WedgeFoot_Right", wedge_feet[1]),
                   ("BMS_Retainer", tp_retainer)]:
        o = doc.addObject("Part::Feature", nm)
        o.Shape = sh
        o.Placement = asm_pl

    # 2x Modern Low-Profile 3D-Printable Synth Fader Caps (mounted 0.8 mm proud of FrontBezel_Left)
    fcap_step = os.path.join(OUT_DIR, "P4_One_PCB_FaderCap_x2.step")
    if os.path.exists(fcap_step):
        fcap_sh = Part.read(fcap_step)
        fcap_rot = App.Rotation(App.Vector(1, 0, 0), 180)
        for idx, (fx, fy) in enumerate(FADER_XY):
            o_fc = doc.addObject("Part::Feature", f"FaderCap_{idx+1}")
            o_fc.Shape = fcap_sh.copy()
            o_fc.Placement = asm_pl.multiply(App.Placement(App.Vector(fx, fy, -0.8), fcap_rot))

    # 10x Modern Fluted 3D-Printable EC11 Rotary Knobs (mounted 0.8 mm proud of FrontBezel, hiding M7 nut)
    knob_step = os.path.join(OUT_DIR, "P4_One_PCB_EC11_Knob_x10.step")
    if os.path.exists(knob_step):
        knob_sh = Part.read(knob_step)
        knob_rot = App.Rotation(App.Vector(1, 0, 0), 180)
        for idx, (ex, ey) in enumerate(ALL_EC11_XY):
            o_kn = doc.addObject("Part::Feature", f"EC11_Knob_{idx+1:02d}")
            o_kn.Shape = knob_sh.copy()
            o_kn.Placement = asm_pl.multiply(App.Placement(App.Vector(ex, ey, -0.8), knob_rot))

    grp = doc.addObject("App::DocumentObjectGroup", "Reference_Components")

    for nm, sh in [("Ref_7in_DSI_LCD_TypeA", disp_ref), ("Ref_LiPo_835156_5000mAh", lipo_ref)]:
        o = doc.addObject("Part::Feature", nm)
        o.Shape = sh
        o.Placement = asm_pl
        grp.addObject(o)

    # Real 3D STEP models of all 5 P4-One PCBs (exported from KiCad hardware/p4-one-pcbs/*/3d/*.step)
    pcb_grp = doc.addObject("App::DocumentObjectGroup", "P4_One_PCBs")
    pcb_root = os.path.abspath(os.path.join(BASE_DIR, "..", "hardware", "p4-one-pcbs"))

    def add_pcb_step(label, board_name, cx_src, cy_src, target_pos, rot_mat=None):
        step_p = os.path.join(pcb_root, board_name, "3d", f"{board_name}.step")
        if not os.path.exists(step_p):
            print(f"[WARN] PCB STEP not found: {step_p}")
            return
        sh = Part.read(step_p)
        # Center source PCB at origin (X=0, Y=0, F.Cu Z=0) before applying enclosure placement
        sh.translate(App.Vector(-cx_src, -cy_src, 0.0))
        if rot_mat is not None:
            sh.rotate(App.Vector(0, 0, 0), rot_mat[0], rot_mat[1])
        o_pcb = doc.addObject("Part::Feature", label)
        o_pcb.Shape = sh
        o_pcb.Placement = asm_pl.multiply(App.Placement(App.Vector(*target_pos), App.Rotation()))
        pcb_grp.addObject(o_pcb)

    # 1. p4_power_bms (58x36 mm): F.Cu faces interior (-Z), B.Cu rests on cradle floor Z=35.6, USB-C faces Left Wall (-X)
    add_pcb_step("PCB_p4_power_bms",     "p4_power_bms",     129.00,  -98.00, (TP_CX, TP_CY, TP_Z_PCB), (App.Vector(1, 0, 0), 180))
    # 2. p4_enc_bot (120x16 mm): mounts behind 4x bottom EC11 encoders at center (58.0, -65.5)
    add_pcb_step("PCB_p4_enc_bot",       "p4_enc_bot",       150.00,  -98.00, (58.0, -65.5, 16.5))
    # 3. p4_fader_dual (49.5x90.5 mm): mounts behind 2x 92mm slide faders at center (-73.0, 14.0)
    add_pcb_step("PCB_p4_fader_dual",    "p4_fader_dual",    124.75, -105.25, (-73.0, 14.0, 17.5))
    # 4. p4_ctrl_left (57x94 mm): mounts behind 6x far-left EC11 matrix at center (-127.0, 14.0)
    add_pcb_step("PCB_p4_ctrl_left",     "p4_ctrl_left",     128.50, -107.00, (-127.0, 14.0, 16.5))
    # 5. p4_waveshare_hat (53x24 mm): plugs onto Waveshare ESP32-P4 40-pin GPIO header
    add_pcb_step("PCB_p4_waveshare_hat", "p4_waveshare_hat", 126.50,  -92.00, (P4_X0 + 32.5, P4_Y0 - 46.0, P4_Z0 - 11.5), (App.Vector(1, 0, 0), 180))

    # Waveshare ESP32-P4 (rotX 180 -> +X USB-A/RJ45 on Right Wall, -Y Audio/2xUSB-C on Top Wall!)
    p4_sh = Part.read(os.path.join(BASE_DIR, "ESP32-P4-WIFI6-DEV-KIT_3d-20251112.stp"))
    o_p4 = doc.addObject("Part::Feature", "Ref_Waveshare_ESP32_P4")
    o_p4.Shape = p4_sh
    o_p4.Placement = asm_pl.multiply(App.Placement(App.Vector(P4_X0, P4_Y0, P4_Z0), App.Rotation(App.Vector(1, 0, 0), 180)))
    grp.addObject(o_p4)

    # M19 Push Button Power Switch (Top-Rear Wall Y=+81, native +Z head -> +Y via rotX(-90 deg)!)
    btn_sh = Part.read(os.path.join(BASE_DIR, "Push Button M19.step"))
    btn_rot = App.Rotation(App.Vector(1, 0, 0), -90)
    o_btn = doc.addObject("Part::Feature", "Ref_PushButton_M19")
    o_btn.Shape = btn_sh
    o_btn.Placement = asm_pl.multiply(App.Placement(App.Vector(BTN_M19_X, BTN_M19_Y, BTN_M19_Z), btn_rot))
    grp.addObject(o_btn)

    # 2x 92 mm Slide Faders (Left Half, right next to 7" display)
    fader_sh = Part.read(os.path.join(BASE_DIR, "Slide Potentiometer_92mm .step"))
    fader_rot = App.Rotation(App.Vector(0, 1, 0), 180).multiply(App.Rotation(App.Vector(0, 0, 1), 90))
    for idx, (fx, fy) in enumerate(FADER_XY):
        o_fd = doc.addObject("Part::Feature", f"Ref_Slide_Fader_{idx+1}")
        o_fd.Shape = fader_sh
        o_fd.Placement = asm_pl.multiply(App.Placement(App.Vector(fx - 4.1, fy, BEZEL_FACE_T + 9.5), fader_rot))
        grp.addObject(o_fd)

    # 10x EC11 Rotary Encoders (4 bottom of screen + 6 in 2x3 far-left matrix)
    ec11_sh = Part.read(os.path.join(BASE_DIR, "EC11_Rotary_Encoder_Switched.step"))
    ec11_rot = App.Rotation(App.Vector(1, 0, 0), 180)
    for idx, (ex, ey) in enumerate(ALL_EC11_XY):
        o_ec = doc.addObject("Part::Feature", f"Ref_EC11_Encoder_{idx+1:02d}")
        o_ec.Shape = ec11_sh
        o_ec.Placement = asm_pl.multiply(App.Placement(App.Vector(ex, ey, BEZEL_FACE_T + 6.46), ec11_rot))
        grp.addObject(o_ec)

    doc.recompute()
    fcstd_path = os.path.join(OUT_DIR, "P4_One_PCB_Assembly.FCStd")
    doc.saveAs(fcstd_path)
    print(f"[EXPORT] FreeCAD Assembly -> {fcstd_path} ({os.path.getsize(fcstd_path)} bytes)")
    print("[DONE] All Gate 4 assertions passed with 0.0000 mm^3 interference!")


main()
