"""
Parametric 2-part friction-fit enclosure generator for Spotpear ESP32-S3-LCD-0.85-SD.

Run with FreeCAD CLI:
    freecadcmd case/generate_case.py

Coordinate system:
    X : width centered at 0 (-OUT_W/2 .. +OUT_W/2)
    Y : height anchored at top inner wall Y_TOP_INNER = +10.72 mm (+Y = top / USB-C)
        Bottom inner wall extended downward by FPC_EXTRA_Y (1.50 mm) to -12.22 mm.
    Z : depth, Z = 0.0 = outer front screen face, Z = 13.0 = outer rear face
        - Z =  0.0 ..  1.0 : Front shell front wall (1.0 mm)
        - Z =  1.0 .. 12.0 : Interior cavity (11.00 mm exact)
        - Z =  2.5 ..  6.5 : Open USB-C window (FrontShell slot 2.5..12.0 + BackShell plug 6.5..12.0)
        - Z =  8.0         : Rear face of ESP PCB (7.0 mm from inner screen face)
        - Z =  8.0 .. 12.0 : Back shell PCB support rails (4.0 mm tall, 2.5 mm inward)
        - Z =  9.0 .. 12.0 : 4-sided half-wall friction fit overlap (OVERLAP_D = 3.0 mm)
        - Z = 12.0 .. 13.0 : Back shell rear lid (1.0 mm)

Print orientation (support-free FDM):
    - Front shell : face-down (Z = 0.0 on build plate)
    - Back shell  : back-down (Z = 13.0 on build plate)
"""

import os
import math

import FreeCAD as App
import Part
import Mesh
import MeshPart

# ==============================================================================
# 1. NAMED PARAMETERS (all dimensions in mm)
# ==============================================================================

# --- Core wall thicknesses ---
FRONT_WALL = 1.0             # Front face thickness (Z = 0.0 .. 1.0)
BACK_WALL = 1.0              # Back lid thickness (Z = 12.0 .. 13.0)
SIDE_WALL = 1.5              # All 4 side walls (-X, +X, +Y, -Y)

# --- Board dimensions (from Spotpear ESP32-S3-LCD-0.85-SD drawing + test fit) ---
LCD_W = 17.56                # LCD front glass width
LCD_H = 20.80                # LCD front glass height
PCB_W = 17.85                # ESP32-S3 PCB width
PCB_H = 20.94                # ESP32-S3 PCB height
USB_PROTRUSION = 2.00        # Measured USB-C protrusion past PCB top edge
FPC_PROTRUSION = 1.20        # Measured bottom FPC flex strip extension
BTN_PROTRUSION = 0.50        # Measured side button protrusion past PCB edge

# --- Tolerances & cavity dimensions (top inner wall fixed as reference datum) ---
TOL_XY = 0.25                # Clearance per side in X and Y
FPC_EXTRA_Y = 1.50           # Extra downward cavity space (1.2 mm FPC + 0.3 mm clearance)

CAV_W = PCB_W + 2.0 * TOL_XY             # 18.35 mm inner cavity width
BASE_CAV_H = PCB_H + 2.0 * TOL_XY        # 21.44 mm original reference height
Y_TOP_INNER = BASE_CAV_H / 2.0           # +10.72 mm FIXED datum for window/USB/buttons
Y_BOT_INNER = -BASE_CAV_H / 2.0 - FPC_EXTRA_Y  # -12.22 mm extended downward for FPC
CAV_H = Y_TOP_INNER - Y_BOT_INNER        # 22.94 mm inner cavity height
CAV_CY = (Y_TOP_INNER + Y_BOT_INNER) / 2.0     # -0.75 mm cavity center Y
CAV_D = 11.0                 # 11.00 mm exact (already includes Z tolerance)

# --- Derived outer enclosure dimensions ---
OUT_W = CAV_W + 2.0 * SIDE_WALL          # 21.35 mm (X: -10.675 .. +10.675)
OUT_H = CAV_H + 2.0 * SIDE_WALL          # 25.94 mm (Y: -13.720 .. +12.220)
OUT_D = FRONT_WALL + CAV_D + BACK_WALL   # 13.00 mm (Z:   0.000 ..  13.000)

# --- Fillets & chamfers ---
OUTER_CORNER_R = 1.7         # Concentric with INNER_CORNER_R + SIDE_WALL (0.2 + 1.5)
INNER_CORNER_R = 0.2         # Exact inner cavity corner radius
FRONT_CHAMFER = 0.30         # Subtle chamfer on front outer perimeter (Z = 0)
BACK_CHAMFER = 0.30          # Subtle chamfer on rear outer perimeter (Z = 13)

# --- Front LCD viewing window (fixed relative to Y_TOP_INNER = +10.72 mm) ---
WIN_W = 15.80                # Viewing window width
WIN_H = 16.20                # Viewing window height
WIN_SHIFT_Y = 1.40           # Same Y center as original (leaves extra bottom bezel over FPC)
WIN_CORNER_R = 1.0           # Rounded viewing window corner radius

# --- 4-sided half-wall friction fit (replaces snap-fit latches) ---
OVERLAP_D = 3.0              # Overlap engagement depth in Z (Z = 9.0 .. 12.0)
FIT_HALF = SIDE_WALL / 2.0   # 0.75 mm female skirt / male lip nominal thickness
FRICTION_CLR = 0.00          # Zero nominal clearance for snug FDM friction fit (try -0.05 for slight press-fit, +0.05 for looser)
FIT_LEAD_CHAMFER = 0.25      # Lead-in chamfer on front tip of BackShell male lip
FIT_Z_START = FRONT_WALL + CAV_D - OVERLAP_D  # 9.00 mm
FIT_Z_END = FRONT_WALL + CAV_D                # 12.00 mm

# --- USB-C straight-in assembly slot (FrontShell) + filler plug (BackShell) ---
# User measured USB-C at Z = 2.0 .. 5.0 mm from inner screen face (Z = 1.0)
# -> Z_world = 3.0 .. 6.0 mm. Open window when closed: Z = 2.5 .. 6.5 mm.
USB_CUTOUT_W = 10.4          # Width of USB-C slot (X = -5.20 .. +5.20)
USB_CUTOUT_Z_START = 2.5     # Front edge of slot (leaves Z = 0..2.5 solid top lip)
USB_OPEN_Z_END = 6.5         # Rear edge of USB-C opening when BackShell filler plug is seated
USB_CUTOUT_R = 1.0           # Rounded front corners of U-notch
USB_PLUG_W = USB_CUTOUT_W - 2.0 * FRICTION_CLR  # 10.40 mm at 0.00 clearance (matches 10.40 mm slot)
USB_PLUG_CHAMFER = 0.25      # Lead-in chamfer at Z = 6.5 tip of filler plug

# --- Compliant U-slit side buttons (BOOT=-X left, RST=+X right) ---
# Fixed relative to Y_TOP_INNER = +10.72 mm and inner screen face Z = 1.00 mm:
#   Z = 2.0 .. 5.0 mm from inner screen face -> Z_world = 3.0 .. 6.0 mm
#   Y = 1.5 .. 3.5 mm down from Y_TOP_INNER -> Y = +7.22 .. +9.22 mm
ENABLE_SIDE_BUTTONS = True
SIDE_BTN_SLIT = 0.5          # FDM-friendly U-slit gap width
SIDE_BTN_Z_START = FRONT_WALL + 2.0 - 0.2       # 2.80 mm (tab covers 3.0 .. 6.0 mm)
SIDE_BTN_Z_END = FRONT_WALL + 5.0 + 0.2         # 6.20 mm
SIDE_BTN_TIP_Y = Y_TOP_INNER - 1.5              # +9.22 mm (free top edge of flexing tab)
SIDE_BTN_PRESS_BOT_Y = Y_TOP_INNER - 3.5        # +7.22 mm (bottom of button press zone)
SIDE_BTN_HINGE_Y = 4.70                         # Cantilever root at -Y (length ~4.52 mm)
SIDE_BTN_RIDGE_OUT = 0.40                       # Subtle outward tactile bump (mm)
SIDE_BTN_RIDGE_Y0 = SIDE_BTN_PRESS_BOT_Y + 0.2  # +7.42 mm
SIDE_BTN_RIDGE_Y1 = SIDE_BTN_TIP_Y - 0.2        # +9.02 mm
SIDE_BTN_RIDGE_Z_PEAK0 = 3.40                   # 45-deg ramp from 3.00
SIDE_BTN_RIDGE_Z_PEAK1 = 5.60                   # 45-deg ramp to 6.00
SIDE_BTN_RIDGE_RAMP = 0.40

# Inner Z-axis assembly grooves for 0.5 mm protruding side buttons (Z = 2.8 .. 12.0)
BTN_GROOVE_DEPTH = 0.65      # 0.50 mm protrusion + 0.15 mm clearance (leaves 0.85 mm wall)
BTN_GROOVE_Y0 = Y_TOP_INNER - 3.75              # +6.97 mm (0.25 mm clearance below +7.22)
BTN_GROOVE_Y1 = Y_TOP_INNER - 1.25              # +9.47 mm (0.25 mm clearance above +9.22)
BTN_GROOVE_Z_START = SIDE_BTN_Z_START           # 2.80 mm

# --- PCB rear support rails (on Back Shell) ---
PCB_BACK_FROM_INNER_FRONT = 7.0                      # Required distance from Z = 1.0
RAIL_Z_FRONT = FRONT_WALL + PCB_BACK_FROM_INNER_FRONT # 8.00 mm exact
RAIL_Z_BACK = FRONT_WALL + CAV_D                     # 12.00 mm (inner face of back lid)
RAIL_INWARD = 2.5            # Protrusion inward from cavity wall (must be <= 3.0 mm)
KEEPOUT_INWARD = 3.0         # Center keep-out boundary measured from cavity side walls
RAIL_Y_MARGIN = 1.2          # Clear top/bottom inner corners & lip radii
RAIL_Y_BOT = Y_BOT_INNER + RAIL_Y_MARGIN             # -11.02 mm
RAIL_Y_TOP = Y_TOP_INNER - RAIL_Y_MARGIN             # +9.52 mm

# --- Fingernail pry notch at bottom center seam (-Y) ---
PRY_NOTCH_W = 4.4            # Width of pry notch
PRY_NOTCH_DEPTH_Y = 0.55     # Depth into rear outer face
PRY_NOTCH_Z_START = 11.9     # Starts at seam
PRY_NOTCH_Z_END = 12.65      # Shallow recess in back lid edge

# --- Reference ESP module solid (hidden in FCStd) ---
REF_USB_W = 8.94
REF_USB_Z0 = FRONT_WALL + 2.0  # 3.00 mm
REF_USB_Z1 = FRONT_WALL + 5.0  # 6.00 mm

# --- Export settings ---
STL_DEFLECTION = 0.05        # Fine mesh linear deflection (mm)
STL_ANGULAR = 0.15           # Angular deflection (rad)

try:
    SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
except NameError:
    SCRIPT_DIR = "/home/ken/git/esp_monitor/case"

OUT_FCSTD = os.path.join(SCRIPT_DIR, "esp32_s3_085_case.FCStd")
OUT_FRONT_STEP = os.path.join(SCRIPT_DIR, "esp32_s3_085_front.step")
OUT_BACK_STEP = os.path.join(SCRIPT_DIR, "esp32_s3_085_back.step")
OUT_FRONT_STL = os.path.join(SCRIPT_DIR, "esp32_s3_085_front.stl")
OUT_BACK_STL = os.path.join(SCRIPT_DIR, "esp32_s3_085_back.stl")


# ==============================================================================
# 2. GEOMETRY HELPERS
# ==============================================================================

def make_rounded_rect_face(width, height, radius, z=0.0, cx=0.0, cy=0.0):
    """Create a XY-plane Face centered at (cx, cy, z) with rounded corners."""
    hw = width / 2.0
    hh = height / 2.0
    r = max(0.0, min(radius, hw - 1e-4, hh - 1e-4))
    if r <= 1e-4:
        pts = [
            App.Vector(cx - hw, cy - hh, z),
            App.Vector(cx + hw, cy - hh, z),
            App.Vector(cx + hw, cy + hh, z),
            App.Vector(cx - hw, cy + hh, z),
            App.Vector(cx - hw, cy - hh, z),
        ]
        return Part.Face(Part.makePolygon(pts))

    k = r * (1.0 - math.sqrt(0.5))
    edges = [
        Part.makeLine(App.Vector(cx - hw + r, cy - hh, z), App.Vector(cx + hw - r, cy - hh, z)),
        Part.Arc(
            App.Vector(cx + hw - r, cy - hh, z),
            App.Vector(cx + hw - k, cy - hh + k, z),
            App.Vector(cx + hw, cy - hh + r, z),
        ).toShape(),
        Part.makeLine(App.Vector(cx + hw, cy - hh + r, z), App.Vector(cx + hw, cy + hh - r, z)),
        Part.Arc(
            App.Vector(cx + hw, cy + hh - r, z),
            App.Vector(cx + hw - k, cy + hh - k, z),
            App.Vector(cx + hw - r, cy + hh, z),
        ).toShape(),
        Part.makeLine(App.Vector(cx + hw - r, cy + hh, z), App.Vector(cx - hw + r, cy + hh, z)),
        Part.Arc(
            App.Vector(cx - hw + r, cy + hh, z),
            App.Vector(cx - hw + k, cy + hh - k, z),
            App.Vector(cx - hw, cy + hh - r, z),
        ).toShape(),
        Part.makeLine(App.Vector(cx - hw, cy + hh - r, z), App.Vector(cx - hw, cy - hh + r, z)),
        Part.Arc(
            App.Vector(cx - hw, cy - hh + r, z),
            App.Vector(cx - hw + k, cy - hh + k, z),
            App.Vector(cx - hw + r, cy - hh, z),
        ).toShape(),
    ]
    return Part.Face(Part.Wire(edges))


def extrude_rounded_rect(width, height, radius, z_start, z_end, cx=0.0, cy=0.0):
    face = make_rounded_rect_face(width, height, radius, z=z_start, cx=cx, cy=cy)
    return face.extrude(App.Vector(0, 0, z_end - z_start))


def make_box(x0, x1, y0, y1, z0, z1):
    return Part.makeBox(x1 - x0, y1 - y0, z1 - z0, App.Vector(x0, y0, z0))


def chamfer_face_edges_at_z(shape, z_target, size, tol=1e-3):
    """Apply a chamfer to all edges lying entirely on plane Z = z_target."""
    edges = [
        e for e in shape.Edges
        if abs(e.BoundBox.ZMin - z_target) < tol and abs(e.BoundBox.ZMax - z_target) < tol
    ]
    if not edges:
        return shape
    try:
        return shape.makeChamfer(size, edges)
    except Exception as exc:
        print(f"[WARN] Chamfer at Z={z_target} skipped: {exc}")
        return shape


def make_u_notch_tool(width, y0, y1, z_start, z_end, radius):
    """Build a U-shaped cutter in XZ plane extruded along Y from y0 to y1 (open at z_end)."""
    hw = width / 2.0
    r = max(0.0, min(radius, hw - 1e-4, (z_end - z_start) - 1e-4))
    k = r * (1.0 - math.sqrt(0.5))
    edges = [
        Part.makeLine(App.Vector(-hw, y0, z_end), App.Vector(-hw, y0, z_start + r)),
        Part.Arc(
            App.Vector(-hw, y0, z_start + r),
            App.Vector(-hw + k, y0, z_start + k),
            App.Vector(-hw + r, y0, z_start),
        ).toShape(),
        Part.makeLine(App.Vector(-hw + r, y0, z_start), App.Vector(hw - r, y0, z_start)),
        Part.Arc(
            App.Vector(hw - r, y0, z_start),
            App.Vector(hw - k, y0, z_start + k),
            App.Vector(hw, y0, z_start + r),
        ).toShape(),
        Part.makeLine(App.Vector(hw, y0, z_start + r), App.Vector(hw, y0, z_end)),
        Part.makeLine(App.Vector(hw, y0, z_end), App.Vector(-hw, y0, z_end)),
    ]
    face = Part.Face(Part.Wire(edges))
    return face.extrude(App.Vector(0, y1 - y0, 0))


def make_side_button_ridge(side):
    """
    Subtle outward tactile bump on a compliant side-wall button tab.
    side: -1 (left / BOOT) or +1 (right / RST).
    45-deg ramps along Z ensure support-free FDM printing.
    """
    x_base = side * (OUT_W / 2.0 - 0.05)
    x_peak = side * (OUT_W / 2.0 + SIDE_BTN_RIDGE_OUT)

    z0 = SIDE_BTN_RIDGE_Z_PEAK0 - SIDE_BTN_RIDGE_RAMP
    z1 = SIDE_BTN_RIDGE_Z_PEAK0
    z2 = SIDE_BTN_RIDGE_Z_PEAK1
    z3 = SIDE_BTN_RIDGE_Z_PEAK1 + SIDE_BTN_RIDGE_RAMP

    y0 = SIDE_BTN_RIDGE_Y0
    pts = [
        App.Vector(x_base, y0, z0),
        App.Vector(x_peak, y0, z1),
        App.Vector(x_peak, y0, z2),
        App.Vector(x_base, y0, z3),
        App.Vector(x_base, y0, z0),
    ]
    face = Part.Face(Part.makePolygon(pts))
    return face.extrude(App.Vector(0, SIDE_BTN_RIDGE_Y1 - y0, 0))


# ==============================================================================
# 3. PART BUILDERS
# ==============================================================================

def build_front_shell():
    """Build Front Shell (Z = 0.0 .. 12.0 mm), printable face-down."""
    outer = extrude_rounded_rect(OUT_W, OUT_H, OUTER_CORNER_R, 0.0, RAIL_Z_BACK, cx=0.0, cy=CAV_CY)
    outer = chamfer_face_edges_at_z(outer, 0.0, FRONT_CHAMFER)

    # Interior cavity (Z = 1.0 .. 12.0, open to the rear)
    cavity = extrude_rounded_rect(
        CAV_W, CAV_H, INNER_CORNER_R, FRONT_WALL, RAIL_Z_BACK + 1.0, cx=0.0, cy=CAV_CY
    )
    shell = outer.cut(cavity)

    # 4-sided female half-wall pocket at Z = 9.0 .. 12.0 (leaves 0.75 mm outer skirt)
    pocket_w = CAV_W + 2.0 * FIT_HALF
    pocket_h = CAV_H + 2.0 * FIT_HALF
    pocket_r = INNER_CORNER_R + FIT_HALF
    pocket = extrude_rounded_rect(
        pocket_w, pocket_h, pocket_r, FIT_Z_START, RAIL_Z_BACK + 1.0, cx=0.0, cy=CAV_CY
    )
    shell = shell.cut(pocket)

    # Rounded LCD viewing window through front wall (fixed relative to Y_TOP_INNER)
    window = extrude_rounded_rect(
        WIN_W, WIN_H, WIN_CORNER_R, -0.5, FRONT_WALL + 0.5, cx=0.0, cy=WIN_SHIFT_Y
    )
    shell = shell.cut(window)

    # Straight-in USB-C U-notch at top center (+Y wall, Z = 2.5 .. 12.0)
    # Closed back to Z = 6.5 by BackShell filler plug when assembled.
    usb_slot = make_u_notch_tool(
        USB_CUTOUT_W,
        Y_TOP_INNER - 0.5,
        Y_TOP_INNER + SIDE_WALL + 0.5,
        USB_CUTOUT_Z_START,
        RAIL_Z_BACK + 0.5,
        USB_CUTOUT_R,
    )
    shell = shell.cut(usb_slot)

    # Inner Z-axis assembly grooves for 0.5 mm protruding side buttons (Z = 2.8 .. 12.0)
    for side in (-1, 1):
        if side == -1:
            gx0 = -CAV_W / 2.0 - BTN_GROOVE_DEPTH
            gx1 = -CAV_W / 2.0 + 0.5
        else:
            gx0 = CAV_W / 2.0 - 0.5
            gx1 = CAV_W / 2.0 + BTN_GROOVE_DEPTH
        groove = make_box(gx0, gx1, BTN_GROOVE_Y0, BTN_GROOVE_Y1, BTN_GROOVE_Z_START, RAIL_Z_BACK + 0.5)
        shell = shell.cut(groove)

    # Compliant U-slit side buttons (BOOT = -X left, RST = +X right)
    if ENABLE_SIDE_BUTTONS:
        for side in (-1, 1):
            if side == -1:
                x0, x1 = -OUT_W / 2.0 - 0.5, -CAV_W / 2.0 + 0.5
            else:
                x0, x1 = CAV_W / 2.0 - 0.5, OUT_W / 2.0 + 0.5

            slit_front = make_box(
                x0, x1,
                SIDE_BTN_HINGE_Y,
                SIDE_BTN_TIP_Y + SIDE_BTN_SLIT,
                SIDE_BTN_Z_START - SIDE_BTN_SLIT,
                SIDE_BTN_Z_START,
            )
            slit_rear = make_box(
                x0, x1,
                SIDE_BTN_HINGE_Y,
                SIDE_BTN_TIP_Y + SIDE_BTN_SLIT,
                SIDE_BTN_Z_END,
                SIDE_BTN_Z_END + SIDE_BTN_SLIT,
            )
            slit_top = make_box(
                x0, x1,
                SIDE_BTN_TIP_Y,
                SIDE_BTN_TIP_Y + SIDE_BTN_SLIT,
                SIDE_BTN_Z_START - SIDE_BTN_SLIT,
                SIDE_BTN_Z_END + SIDE_BTN_SLIT,
            )
            shell = shell.cut(slit_front).cut(slit_rear).cut(slit_top)

            if SIDE_BTN_RIDGE_OUT > 0.0:
                shell = shell.fuse(make_side_button_ridge(side))

    return shell.removeSplitter()


def build_back_shell():
    """Build Back Shell (Z = 6.5 .. 13.0 mm), printable back-down (Z = 13.0 on bed)."""
    # Rear lid plate (Z = 12.0 .. 13.0)
    lid = extrude_rounded_rect(OUT_W, OUT_H, OUTER_CORNER_R, RAIL_Z_BACK, OUT_D, cx=0.0, cy=CAV_CY)
    lid = chamfer_face_edges_at_z(lid, OUT_D, BACK_CHAMFER)

    # 4-sided male half-wall friction lip (Z = 9.0 .. 12.0)
    lip_out_w = CAV_W + 2.0 * (FIT_HALF - FRICTION_CLR)
    lip_out_h = CAV_H + 2.0 * (FIT_HALF - FRICTION_CLR)
    lip_out_r = INNER_CORNER_R + (FIT_HALF - FRICTION_CLR)
    lip_outer = extrude_rounded_rect(
        lip_out_w, lip_out_h, lip_out_r, FIT_Z_START, RAIL_Z_BACK + 0.1, cx=0.0, cy=CAV_CY
    )
    lip_outer = chamfer_face_edges_at_z(lip_outer, FIT_Z_START, FIT_LEAD_CHAMFER)

    lip_inner = extrude_rounded_rect(
        CAV_W, CAV_H, INNER_CORNER_R, FIT_Z_START - 0.5, RAIL_Z_BACK + 0.5, cx=0.0, cy=CAV_CY
    )
    lip = lip_outer.cut(lip_inner)

    # Clear top lip span across USB-C slot width so only the exact-width filler plug occupies it
    usb_lip_clear = make_box(
        -USB_CUTOUT_W / 2.0 - 0.05,
        USB_CUTOUT_W / 2.0 + 0.05,
        Y_TOP_INNER - 0.05,
        Y_TOP_INNER + SIDE_WALL + 0.5,
        FIT_Z_START - 0.5,
        RAIL_Z_BACK + 0.05,
    )
    lip = lip.cut(usb_lip_clear)

    # USB-C filler plug rising from Z = 12.0 to Z = 6.5 (closes top slot back to Z = 2.5..6.5)
    plug = make_box(
        -USB_PLUG_W / 2.0,
        USB_PLUG_W / 2.0,
        Y_TOP_INNER,
        Y_TOP_INNER + SIDE_WALL,
        USB_OPEN_Z_END,
        RAIL_Z_BACK + 0.1,
    )
    plug = chamfer_face_edges_at_z(plug, USB_OPEN_Z_END, USB_PLUG_CHAMFER)

    # Continuous 2.5 mm wide PCB rear support rails on left & right (Z = 8.0 .. 12.0)
    # Pull outer X inside FrontShell cavity wall (CAV_W/2 - 0.10) for Z = 8.0..9.0
    # to guarantee zero overlap, and fuse cleanly into the male lip in Z = 9.0..12.0.
    x_rail_inner = CAV_W / 2.0 - RAIL_INWARD       # 6.675 mm (exact 2.5 mm from cavity wall)
    x_rail_outer = CAV_W / 2.0 - 0.10              # 9.075 mm (0.10 mm clear of FrontShell wall)
    rail_left = make_box(-x_rail_outer, -x_rail_inner, RAIL_Y_BOT, RAIL_Y_TOP, RAIL_Z_FRONT, RAIL_Z_BACK + 0.1)
    rail_right = make_box(x_rail_inner, x_rail_outer, RAIL_Y_BOT, RAIL_Y_TOP, RAIL_Z_FRONT, RAIL_Z_BACK + 0.1)
    tie_left = make_box(-CAV_W / 2.0 - 0.1, -x_rail_outer + 0.05, RAIL_Y_BOT, RAIL_Y_TOP, FIT_Z_START, RAIL_Z_BACK + 0.1)
    tie_right = make_box(x_rail_outer - 0.05, CAV_W / 2.0 + 0.1, RAIL_Y_BOT, RAIL_Y_TOP, FIT_Z_START, RAIL_Z_BACK + 0.1)

    back = lid.fuse(lip).fuse(plug).fuse(rail_left).fuse(rail_right).fuse(tie_left).fuse(tie_right)

    # Fingernail pry notch at bottom center seam (-Y)
    y_bot_outer = Y_BOT_INNER - SIDE_WALL
    pry = make_box(
        -PRY_NOTCH_W / 2.0,
        PRY_NOTCH_W / 2.0,
        y_bot_outer - 0.5,
        y_bot_outer + PRY_NOTCH_DEPTH_Y,
        PRY_NOTCH_Z_START,
        PRY_NOTCH_Z_END,
    )
    back = back.cut(pry)

    return back.removeSplitter()


def build_reference_module():
    """Hidden reference solid: LCD/PCB + 2.0 mm USB-C + 0.5 mm side buttons + 1.2 mm bottom FPC."""
    pcb = make_box(-PCB_W / 2.0, PCB_W / 2.0, -PCB_H / 2.0, PCB_H / 2.0, FRONT_WALL, RAIL_Z_FRONT)
    usb = make_box(
        -REF_USB_W / 2.0,
        REF_USB_W / 2.0,
        PCB_H / 2.0 - 1.0,
        PCB_H / 2.0 + USB_PROTRUSION,
        REF_USB_Z0,
        REF_USB_Z1,
    )
    fpc = make_box(
        -PCB_W / 2.0 + 1.0,
        PCB_W / 2.0 - 1.0,
        -PCB_H / 2.0 - FPC_PROTRUSION,
        -PCB_H / 2.0 + 0.5,
        FRONT_WALL,
        FRONT_WALL + 0.6,
    )
    btn_l = make_box(
        -PCB_W / 2.0 - BTN_PROTRUSION,
        -PCB_W / 2.0 + 0.2,
        SIDE_BTN_PRESS_BOT_Y,
        SIDE_BTN_TIP_Y,
        REF_USB_Z0,
        REF_USB_Z1,
    )
    btn_r = make_box(
        PCB_W / 2.0 - 0.2,
        PCB_W / 2.0 + BTN_PROTRUSION,
        SIDE_BTN_PRESS_BOT_Y,
        SIDE_BTN_TIP_Y,
        REF_USB_Z0,
        REF_USB_Z1,
    )
    return pcb.fuse(usb).fuse(fpc).fuse(btn_l).fuse(btn_r).removeSplitter()


# ==============================================================================
# 4. VALIDATION & EXPORT
# ==============================================================================

def fmt_bbox(bb):
    return (
        f"X=[{bb.XMin:.3f}, {bb.XMax:.3f}] ({bb.XLength:.3f}), "
        f"Y=[{bb.YMin:.3f}, {bb.YMax:.3f}] ({bb.YLength:.3f}), "
        f"Z=[{bb.ZMin:.3f}, {bb.ZMax:.3f}] ({bb.ZLength:.3f})"
    )


def main():
    os.makedirs(SCRIPT_DIR, exist_ok=True)

    print("=== Building ESP32-S3-LCD-0.85-SD 2-Part Friction-Fit Enclosure (Rev 3b) ===")
    print(f"OUT_W={OUT_W:.2f}, OUT_H={OUT_H:.2f}, OUT_D={OUT_D:.2f} mm")
    print(f"CAV_W={CAV_W:.2f}, CAV_H={CAV_H:.2f}, CAV_D={CAV_D:.2f} mm (Y=[{Y_BOT_INNER:.2f}, {Y_TOP_INNER:.2f}])")
    print(f"WALLS: FRONT={FRONT_WALL:.2f}, BACK={BACK_WALL:.2f}, SIDE={SIDE_WALL:.2f} mm")
    print(f"FRICTION_FIT: OVERLAP_D={OVERLAP_D:.2f} mm (Z=[{FIT_Z_START:.2f}, {FIT_Z_END:.2f}]), FIT_HALF={FIT_HALF:.2f}, CLR={FRICTION_CLR:.2f} mm")
    print(f"LCD_WINDOW={WIN_W:.2f}x{WIN_H:.2f} mm (center Y={WIN_SHIFT_Y:+.2f} mm)")
    print(f"USB_SLOT: W={USB_CUTOUT_W:.2f} mm, Z=[{USB_CUTOUT_Z_START:.2f}, {RAIL_Z_BACK:.2f}] -> closed window Z=[{USB_CUTOUT_Z_START:.2f}, {USB_OPEN_Z_END:.2f}] mm")
    print(f"SIDE_BUTTONS={ENABLE_SIDE_BUTTONS}, Y=[{SIDE_BTN_PRESS_BOT_Y:.2f}, {SIDE_BTN_TIP_Y:.2f}], Z=[{SIDE_BTN_Z_START:.2f}, {SIDE_BTN_Z_END:.2f}], GROOVE_DEPTH={BTN_GROOVE_DEPTH:.2f} mm")
    print(f"RAIL_INWARD={RAIL_INWARD:.2f} mm (keepout <= {KEEPOUT_INWARD:.2f} mm), Z=[{RAIL_Z_FRONT:.2f}, {RAIL_Z_BACK:.2f}], Y=[{RAIL_Y_BOT:.2f}, {RAIL_Y_TOP:.2f}]")

    front = build_front_shell()
    back = build_back_shell()
    ref_mod = build_reference_module()

    print("\n--- Validation ---")
    f_valid, f_solids = front.isValid(), len(front.Solids)
    b_valid, b_solids = back.isValid(), len(back.Solids)
    inter_vol = front.common(back).Volume

    print(f"FrontShell : valid={f_valid}, solids={f_solids}, volume={front.Volume:.3f} mm^3")
    print(f"  BBox     : {fmt_bbox(front.BoundBox)}")
    print(f"BackShell  : valid={b_valid}, solids={b_solids}, volume={back.Volume:.3f} mm^3")
    print(f"  BBox     : {fmt_bbox(back.BoundBox)}")
    print(f"front.common(back).Volume = {inter_vol:.6f} mm^3")

    assert f_valid and f_solids == 1, f"FrontShell invalid or not single solid (valid={f_valid}, solids={f_solids})"
    assert b_valid and b_solids == 1, f"BackShell invalid or not single solid (valid={b_valid}, solids={b_solids})"
    assert RAIL_INWARD <= KEEPOUT_INWARD, f"Rail protrudes {RAIL_INWARD} > keepout {KEEPOUT_INWARD}"
    assert abs((RAIL_Z_FRONT - FRONT_WALL) - 7.0) < 1e-6, "Rail support face is not 7.0 mm from inner front face"
    assert abs(CAV_D - 11.0) < 1e-6, "CAV_D must be 11.00 mm exact"

    x_inner_rail = CAV_W / 2.0 - RAIL_INWARD
    print(f"Center open span (clear)  : {2.0 * x_inner_rail:.2f} mm (X=[{-x_inner_rail:.3f}, +{x_inner_rail:.3f}])")
    print(f"Rail support Z plane      : {RAIL_Z_FRONT:.2f} mm ({RAIL_Z_FRONT - FRONT_WALL:.2f} mm from inner front)")

    # Save FCStd
    doc = App.newDocument("esp32_s3_085_case")
    obj_front = doc.addObject("Part::Feature", "FrontShell")
    obj_front.Shape = front
    obj_back = doc.addObject("Part::Feature", "BackShell")
    obj_back.Shape = back
    obj_ref = doc.addObject("Part::Feature", "ESP32_Module_Ref")
    obj_ref.Shape = ref_mod

    if hasattr(obj_ref, "ViewObject") and obj_ref.ViewObject is not None:
        obj_ref.ViewObject.Visibility = False

    doc.recompute()
    doc.saveAs(OUT_FCSTD)

    # Export STEP
    front.exportStep(OUT_FRONT_STEP)
    back.exportStep(OUT_BACK_STEP)

    # Export fine STL
    mesh_front = MeshPart.meshFromShape(
        Shape=front, LinearDeflection=STL_DEFLECTION, AngularDeflection=STL_ANGULAR, Relative=False
    )
    mesh_front.write(OUT_FRONT_STL)

    mesh_back = MeshPart.meshFromShape(
        Shape=back, LinearDeflection=STL_DEFLECTION, AngularDeflection=STL_ANGULAR, Relative=False
    )
    mesh_back.write(OUT_BACK_STL)

    print("\n--- Exported Files ---")
    for path in (OUT_FCSTD, OUT_FRONT_STEP, OUT_BACK_STEP, OUT_FRONT_STL, OUT_BACK_STL):
        size_kb = os.path.getsize(path) / 1024.0
        print(f"  {path} ({size_kb:.1f} KB)")

    if inter_vol > 1e-4:
        print(f"[WARN] Non-zero intersection volume: {inter_vol:.6f} mm^3")
    else:
        print("SUCCESS: 0.000000 mm^3 interference, both parts valid single solids.")


if __name__ == "__main__":
    main()
