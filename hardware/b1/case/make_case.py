# dbfob B1 case - FreeCAD script. Builds the front shell, the back shell and the cell door around
# the B1 stick from board_geometry.json (gen_geometry.py), checks the fit, and exports.
#
# Run inside FreeCAD (GUI or freecadcmd, see export_all.py). The design and its numbers are in
# README.md. Made for FDM on a 0.4 mm nozzle: every part prints without supports. PROCESS = 'sla'
# (export_all.py: PROCS=sla) tightens the clearances for a resin printer; the shapes stay the same.
#
# Frame: x along the stick from the mic tip, y across it, z = 0 at the board's back face. The
# parts stand on the front (z > 0), the AAA cell lies on the back (z < 0).
import json, math, os
import FreeCAD as App
import Part

V = App.Vector

if 'GEOM' not in globals():
    GEOM = json.load(open(os.path.join(os.path.dirname(__file__), 'board_geometry.json')))

BL, BW, BT = GEOM['board']['l'], GEOM['board']['w'], GEOM['board']['t']
PARTS = GEOM['parts']
YC = BW / 2

# ---- parameters (README.md "Numbers") ------------------------------------------------------
CL = 0.3                    # board edge to pocket wall
HW = 7.5                    # outer half width: 15 mm across
TOP = 1.2                   # front face thickness
Z_CEIL = BT + 1.9           # inside of the front: 0.4 over SW1 (1.5), the tallest part
Z_TOP = Z_CEIL + TOP        # outer front face
SHOULDER = 1.76             # front face edge: it lies on the print bed, so it leaves the bed at 45 degrees ...
SHOULDER_R = 5.0            # ... and rounds into the side wall above that

# the cell: its axis is where the MY-AAA-07 contact's dimple is, 5.65 mm off the board
AX_Z = -5.65
R_BAY = 5.6                 # cell (10.5 max) + 0.35 all round
CELL_X = GEOM['cell_center_x']
XB0, XB1 = 24.5, 76.1       # the bay's end walls: over-travel stops just behind the contacts' plates
SLOT_HW = 4.45              # the bay opens onto the board this wide; outside it, ledges hold the board's edges
# the two ends are alike: half an ellipse in plan, half an ellipsoid about the cell's axis behind the board
XN, XT, A_END = 1.8, 79.6, 5.0
X_MIN = XN - A_END

# mic port: a funnel from the board's 0.6 mm sound hole forward through the nose (acoustics/README.md
# has the why of its shape). In section a house upside down: a flat top towards the board, upright
# sides, a 45 degree V below, so it prints without support. Its top sinks away from the board, so
# from the board's end on it runs in the back shell alone and crosses no seam.
MIC = next(tuple(h['at']) for h in GEOM['holes'] if h['ref'] == 'MK1')
HORN_X0 = MIC[0] + 0.6      # closed end, just behind the sound hole
HORN_THROAT = (1.8, 0.4, 1.0)          # width, top z, height of the upright sides; open onto the board where the top is above 0
HORN_X1 = 0.2                          # the funnel ends here, at the board's end ...
HORN_END = (7.4, -0.55, 2.4)
HORN_SEAT = (9.0, -0.55, 3.0)          # ... in a straight mouth with a step all round: the seat of the felt plug
FELT_T = 2.0                           # the plug's thickness (acoustics/: about 400 to 800 Pa s/m)

# front shell to back shell: one screw at the tail, two rigid hooks at the tip that hold the back
# shell down on the board around the port, low lips at the sides that only locate
SCREW = (80.8, YC)          # M2 x 6 button head (ISO 7380), thread-forming, from the front
SCREW_CLEAR, SCREW_HEAD, SCREW_HEAD_D = 2.4, 4.0, 2.4
SCREW_PILOT, SCREW_DEPTH = 1.8, 4.6
LIP_IN, LIP_W, LIP_H, LIP_CL = 0.15, 1.0, 0.8, 0.15
LIPS = [(14.0, 21.0), (77.0, 78.4)]         # x0, x1; the bay's rails leave no room between
# the hooks: the front's side walls carried on past the seam, flush outside, leaning forward at 45
# degrees under the back shell's nose. Nothing bends: tip in first, swing the tail down, screw
HOOK_X0, HOOK_X1 = 5.0, 12.5                # root, at the seam
HOOK_LAND, HOOK_L, HOOK_TIP = 1.0, 1.6, 1.0 # upright part, reach forward (and down), height of the tip
HOOK_BACK = 1.6                             # the rear face leans this much, so the hook can swing in
HOOK_IN, HOOK_CL, HOOK_PLAY = 0.15, 0.2, 0.15   # inside the pocket wall; clearance; up and down play under the nose

# keyring: a cross hole through the tail, countersunk so a split ring turns in it
RING_X, RING_Z, RING_D, RING_CSK_D, RING_CSK_L = 80.0, -8.8, 3.6, 8.0, 2.2

# cell door: half a tube over the bay's rails. A toe at its tail end goes under the tail, a screw
# (the same M2 x 6) through a thick tab at its nose end holds it; the skirts only locate
TAB_X0, TAB_R = 19.0, 4.2   # the tab runs from here to the bay, and is this far from the cell's axis inside
DSCREW_X, DSCREW_CB, DSCREW_DEPTH = 21.6, 1.6, 5.2     # counterbore depth in the tab, pilot depth in the nose
TOE_R0, TOE_CL, TOE_L = 6.7, 0.15, 1.4      # the toe: a 45 degree cone from this radius inwards, this long
LAP_Z = -4.0                # the rails are thinned from here to their top, the door's skirts lap over them
RAIL_HW = 6.4               # outer face of the thinned rail
SKIRT_CL = 0.2
DOOR_END_CL = 0.15
TAB_CL, TOE_IN = 0.5, 0.7      # the door slides this much towards the nose, and the toe has this much room inside, to swing in

# polarity key: fins the cell's flat end stops on, the + button passes between them
KEY = True
KEY_X, KEY_T, KEY_HW = 71.5, 0.8, 3.4

# LEDs: one block under the front face with a window per LED
LEDS = ['D1', 'D2', 'D3', 'D4']
WIN_X, WIN_Y = 1.1, 1.6
LED_GAP = 0.2               # block stops this far above the LEDs
# button: a tongue cut free on three sides, hinged towards the tail
SW = tuple(PARTS['SW1']['center'])
TONGUE = (SW[0] - 1.4, SW[1] - 2.5, SW[0] + 8.6, SW[1] + 2.5)
SLOT, TONGUE_T, NUB_D, NUB_GAP = 0.8, 0.8, 2.5, 0.3
DIMPLE_D, DIMPLE_DEPTH = 4.0, 0.2     # one layer: it is bridged, and the finger pushes on what is left
RIB = 0.6                   # the front holds the board within RIB of its edge
RIB_CL = 0.25               # ... but stays this far from any part

# SLA (tough resin, 0.05 mm layers): holes and gaps print true, so the FDM allowances come off.
PROCESS = globals().get('PROCESS', 'fdm')
SLA = PROCESS == 'sla'
if SLA:
    CL = 0.15
    LIP_CL, LIP_IN = 0.1, 0.3
    HOOK_IN, HOOK_CL, HOOK_PLAY = 0.3, 0.12, 0.1
    SKIRT_CL, DOOR_END_CL, TOE_CL = 0.08, 0.1, 0.1
    SCREW_CLEAR, SCREW_PILOT = 2.3, 1.7
    SLOT, NUB_GAP, DIMPLE_DEPTH = 0.6, 0.1, 0.4


# ---- helpers --------------------------------------------------------------------------------
def box(x0, y0, z0, x1, y1, z1):
    return Part.makeBox(x1 - x0, y1 - y0, z1 - z0, V(x0, y0, z0))


def ybox(x0, x1, hw0, hw1, z0, z1):
    """The two boxes at hw0 <= |y - YC| <= hw1."""
    return box(x0, YC + hw0, z0, x1, YC + hw1, z1).fuse(box(x0, YC - hw1, z0, x1, YC - hw0, z1))


def cyl(x, y, d, z0, z1):
    return Part.makeCylinder(d / 2, z1 - z0, V(x, y, z0))


def xcyl(x0, x1, r, y=YC, z=AX_Z):
    return Part.makeCylinder(r, x1 - x0, V(x0, y, z), V(1, 0, 0))


def ellipse(xc, a, z):
    return Part.Ellipse(V(xc, YC + HW, z), V(xc + a, YC, z), V(xc, YC, z))


def ecyl(xc, a, z0, z1):
    """Elliptic cylinder along z: half width HW, half length a."""
    return Part.Face(Part.Wire(ellipse(xc, a, z0).toShape())).extrude(V(0, 0, z1 - z0))


def ellipsoid(xc, a):
    """Round about the cell's axis, half length a."""
    arc = ellipse(xc, a, AX_Z).toShape(-math.pi / 2, math.pi / 2)
    p0, p1 = arc.Vertexes[0].Point, arc.Vertexes[-1].Point
    face = Part.Face(Part.Wire([arc, Part.makeLine(p1, p0)]))
    return face.revolve(V(xc, YC, AX_Z), V(1, 0, 0), -180)      # the half below the axis only: no seam in it


def edges_at_z(shape, z):
    return [e for e in shape.Edges if all(abs(v.Point.z - z) < 1e-6 for v in e.Vertexes)]


def outline(z0, z1):
    """The case's outline seen from the front, as a prism: half an ellipse at each end."""
    return box(XN, YC - HW, z0, XT, YC + HW, z1).fuse(ecyl(XN, A_END, z0, z1)).fuse(ecyl(XT, A_END, z0, z1)).removeSplitter()


def pocket(z0, z1):
    b = box(-CL, -CL, z0, BL + CL, BW + CL, z1)
    return b.makeFillet(0.5, [e for e in b.Edges if abs(e.Vertexes[0].Point.z - e.Vertexes[-1].Point.z) > 1e-6])


# ---- what goes inside -------------------------------------------------------------------------
def board_model():
    s = box(0, 0, 0, BL, BW, BT)
    for h in GEOM['holes']:
        s = s.cut(cyl(h['at'][0], h['at'][1], h['d'], -1, BT + 1))
    parts = [box(p['bbox'][0], p['bbox'][1], BT, p['bbox'][2], p['bbox'][3], BT + p['height']) for p in PARTS.values()]
    return s, Part.makeCompound(parts)


def cell_model():
    """An AAA at its largest (10.5 x 44.5, with a 1.2 mm button), and the room the two contacts
    need: their base strips on the board and their plates over the whole travel."""
    cell = xcyl(CELL_X - 22.25, CELL_X + 22.25 - 1.2, 5.25).fuse(xcyl(CELL_X + 21, CELL_X + 22.25, 1.9))
    reach = xcyl(0, BL, 5.3).fuse(box(0, -50, AX_Z, BL, 50, 0))     # the plates' top corners are round
    contacts = []
    for s in (-1, 1):
        tip = CELL_X + s * 25.45                     # the foot's tip; the base runs 15.6 mm inwards
        contacts.append(box(min(tip, tip - s * 15.6), YC - 3.25, -0.6, max(tip, tip - s * 15.6), YC + 3.25, 0))
        contacts.append(box(min(tip, tip - s * 3.6), YC - 3.25, -10.6, max(tip, tip - s * 3.6), YC + 3.25, 0).common(reach))
    return cell, Part.makeCompound(contacts)


# ---- outer form ---------------------------------------------------------------------------
def front_outer():
    s = outline(0, Z_TOP)
    s = s.makeChamfer(SHOULDER, edges_at_z(s, Z_TOP))
    return s.makeFillet(SHOULDER_R, edges_at_z(s, Z_TOP - SHOULDER))


def barrel():
    """Everything behind the board, end to end: straight sides down to the cell's axis, round
    below it."""
    upper = outline(AX_Z, 0)
    lower = xcyl(XN, XT, HW).fuse(ellipsoid(XN, A_END)).fuse(ellipsoid(XT, A_END))
    lower = lower.common(box(X_MIN - 1, YC - HW - 1, AX_Z - HW - 1, XT + A_END + 1, YC + HW + 1, AX_Z))
    return upper.fuse(lower).removeSplitter()


def horn_section(x):
    """Width, top z and side height of the port at x."""
    if x < HORN_X1: return HORN_SEAT
    t = (HORN_X0 - x) / (HORN_X0 - HORN_X1)
    return tuple(a + (b - a) * t for a, b in zip(HORN_THROAT, HORN_END))


def house(x, sec):
    w, zt, sh = sec
    pts = [V(x, YC - w / 2, zt), V(x, YC + w / 2, zt), V(x, YC + w / 2, zt - sh), V(x, YC, zt - sh - w / 2), V(x, YC - w / 2, zt - sh)]
    return Part.makePolygon(pts + [pts[0]])


def horn():
    """The mic port, as the solid to cut from the back shell: funnel, then the straight mouth."""
    funnel = Part.makeLoft([house(HORN_X0, HORN_THROAT), house(HORN_X1, HORN_END)], True, True)
    mouth = Part.Face(house(HORN_X1 + 0.01, HORN_SEAT)).extrude(V(X_MIN - 1 - HORN_X1, 0, 0))
    return funnel.fuse(mouth)


def felt():
    """The plug: cut it from felt this shape. Returned as a solid in its place."""
    return Part.Face(house(HORN_X1, HORN_SEAT)).extrude(V(-FELT_T, 0, 0))


def acoustic_body():
    """The case as the sound sees it: the outer form with the funnel, nothing else. For acoustics/."""
    return barrel().cut(horn()).fuse(front_outer()).removeSplitter()


def acoustic_air(radius, centre=(2.0, YC, -4.2)):
    """Half a ball of air around the nose, on one side of the stick's mirror plane, less the case."""
    ball = Part.makeSphere(radius, V(*centre), V(0, 1, 0)).common(box(-200, YC, -200, 200, 200, 200))   # poles off the mirror plane
    return ball.cut(acoustic_body())


# ---- parts ----------------------------------------------------------------------------------
def lips(grow):
    """The front shell's lips (grow = 0) or the back shell's grooves for them."""
    y0 = CL + LIP_IN + YC
    s = None
    for x0, x1 in LIPS:
        b = ybox(x0 - grow, x1 + grow, y0 - grow, y0 + LIP_W + grow, -LIP_H - grow, 0.01 if grow else 0)
        s = b if s is None else s.fuse(b)
    return s


def hooks(slot=False):
    """The front shell's hooks at the tip, or the back shell's slots for them."""
    c, play = (HOOK_CL, HOOK_PLAY) if slot else (0, 0)
    z1, z2 = -HOOK_LAND, -HOOK_LAND - HOOK_L
    z3 = z2 - HOOK_TIP - c
    xf = HOOK_X0 - c
    # the slot's 45 degree face is the hook's, moved c forward and (c - play) deeper: play is left in z
    dz = play - c if slot else 0
    pts = [(xf, 0.01 if slot else 0), (xf, z1 + dz), (xf - HOOK_L, z2 + dz), (xf - HOOK_L, z3),
           (HOOK_X1 + c - (0 if slot else HOOK_BACK), z3), (HOOK_X1 + c, 0.01 if slot else 0)]
    if slot: pts.insert(5, (HOOK_X1 + c, z3))
    pts = [p for i, p in enumerate(pts) if i == 0 or p != pts[i - 1]]
    y0 = BW / 2 + CL + HOOK_IN - c
    w = HW - y0 + (1 if slot else 0)
    s = None
    for y in (YC + y0, YC - y0 - w):
        v = [V(x, y, z) for x, z in pts]
        b = Part.Face(Part.makePolygon(v + [v[0]])).extrude(V(0, w, 0))
        s = b if s is None else s.fuse(b)
    return s


def toe(r0, r1, x0):
    """The door's toe (or, larger, the tail's pocket for it): half a ring leaning inwards at 45
    degrees, between the radii r0 and r1 at x0."""
    ring = Part.makeCone(r0, r0 - TOE_L, TOE_L, V(x0, YC, AX_Z), V(1, 0, 0))
    ring = ring.cut(Part.makeCone(r1, r1 - TOE_L, TOE_L, V(x0, YC, AX_Z), V(1, 0, 0)))
    return ring.common(box(0, -50, -50, 200, 50, AX_Z))


def ring_hole():
    s = Part.makeCylinder(RING_D / 2, 2 * HW + 2, V(RING_X, YC - HW - 1, RING_Z), V(0, 1, 0))
    for sgn in (-1, 1):
        s = s.fuse(Part.makeCone(RING_D / 2, RING_CSK_D / 2, RING_CSK_L, V(RING_X, YC + sgn * (HW - RING_CSK_L), RING_Z), V(0, sgn, 0)))
    return s


def bay():
    """What the cell and the door take out of the barrel."""
    s = box(XB0, YC - HW - 1, AX_Z - HW - 1, XB1, YC + HW + 1, AX_Z)          # the door's half
    s = s.fuse(xcyl(XB0, XB1, R_BAY))                                          # the cell's cradle
    s = s.fuse(box(XB0, YC - SLOT_HW, AX_Z, XB1, YC + SLOT_HW, 0.01))          # open onto the board
    s = s.fuse(ybox(TAB_X0, XB1, RAIL_HW, HW + 1, AX_Z - 0.01, LAP_Z))         # room for the door's skirts, the tab's too
    below = box(0, -50, -50, 200, 50, AX_Z)
    s = s.fuse(below.common(box(TAB_X0, -50, -50, XB0 + 1, 50, 50)).cut(xcyl(TAB_X0 - 1, XB0 + 2, TAB_R)))   # the door's tab
    s = s.fuse(cyl(DSCREW_X, YC, SCREW_PILOT, AX_Z - TAB_R - 0.01, AX_Z - TAB_R + DSCREW_DEPTH))
    s = s.fuse(toe(TOE_R0, R_BAY - TOE_IN, XB1 - 0.01))
    return s


def back_shell():
    s = barrel().cut(bay())
    if KEY:
        fins = ybox(KEY_X, KEY_X + KEY_T, KEY_HW, R_BAY + 0.1, AX_Z, 0)
        s = s.fuse(fins.cut(xcyl(KEY_X - 1, KEY_X + KEY_T + 1, R_BAY).cut(box(0, -50, AX_Z, 200, 50, 50))))
    s = s.cut(lips(LIP_CL))                                                    # grooves for the front's lips
    s = s.cut(hooks(slot=True))
    s = s.cut(horn())
    s = s.cut(ring_hole())
    s = s.cut(cyl(SCREW[0], SCREW[1], SCREW_PILOT, -SCREW_DEPTH, 0.01))
    return s.removeSplitter()


def door():
    x0, x1 = XB0 + DOOR_END_CL, XB1 - DOOR_END_CL
    s = xcyl(x0, x1, HW).cut(xcyl(x0 - 1, x1 + 1, R_BAY)).common(box(x0, -50, -50, x1, 50, AX_Z))
    s = s.fuse(ybox(TAB_X0 + TAB_CL, x1, RAIL_HW + SKIRT_CL, HW, AX_Z, LAP_Z - SKIRT_CL))
    below = box(0, -50, -50, 200, 50, AX_Z)
    xt = TAB_X0 + TAB_CL
    s = s.fuse(xcyl(xt, x0 + 0.01, HW).cut(xcyl(xt - 1, x0 + 1, TAB_R + TOE_CL)).common(below))
    s = s.cut(cyl(DSCREW_X, YC, SCREW_CLEAR, AX_Z - HW - 1, AX_Z))
    s = s.cut(cyl(DSCREW_X, YC, SCREW_HEAD + 0.2, AX_Z - HW - 1, AX_Z - HW + DSCREW_CB))
    s = s.fuse(toe(TOE_R0 - TOE_CL, R_BAY, x1 - 0.01))
    return s.removeSplitter()


def front_shell():
    s = front_outer()
    s = s.cut(pocket(-0.01, Z_CEIL))
    # ribs along the board's edges, cut back around the parts
    ribs = pocket(BT, Z_CEIL).cut(box(RIB, RIB, BT - 1, BL - RIB, BW - RIB, Z_CEIL + 1))
    for p in PARTS.values():
        x0, y0, x1, y1 = p['bbox']
        ribs = ribs.cut(box(x0 - RIB_CL, y0 - RIB_CL, BT - 1, x1 + RIB_CL, y1 + RIB_CL, BT + p['height'] + RIB_CL))
    s = s.fuse(ribs)
    s = s.fuse(lips(0)).fuse(hooks())
    # LED block and windows
    xs = [PARTS[r]['center'][0] for r in LEDS]
    ly = PARTS[LEDS[0]]['center'][1]
    z0 = BT + max(PARTS[r]['height'] for r in LEDS) + LED_GAP
    s = s.fuse(box(min(xs) - 1.1, ly - 1.2, z0, max(xs) + 0.85, BW + CL + 0.01, Z_CEIL + 0.01))
    for x in xs:
        s = s.cut(box(x - WIN_X / 2, ly - WIN_Y / 2, z0 - 1, x + WIN_X / 2, ly + WIN_Y / 2, Z_TOP + 1))
    # button
    x0, y0, x1, y1 = TONGUE
    slot = box(x0 - SLOT, y1, Z_CEIL - 1, x1, y1 + SLOT, Z_TOP + 1)
    slot = slot.fuse(box(x0 - SLOT, y0 - SLOT, Z_CEIL - 1, x1, y0, Z_TOP + 1))
    slot = slot.fuse(box(x0 - SLOT, y0 - SLOT, Z_CEIL - 1, x0, y1 + SLOT, Z_TOP + 1))
    s = s.cut(slot)
    s = s.cut(box(x0, y0, Z_CEIL - 0.01, x1, y1, Z_TOP - TONGUE_T))
    s = s.fuse(cyl(SW[0], SW[1], NUB_D, BT + PARTS['SW1']['height'] + NUB_GAP, Z_TOP - TONGUE_T + 0.01))
    s = s.cut(cyl(SW[0], SW[1], DIMPLE_D, Z_TOP - DIMPLE_DEPTH, Z_TOP + 1))
    # screw
    s = s.cut(cyl(SCREW[0], SCREW[1], SCREW_CLEAR, -1, Z_TOP + 1))
    s = s.cut(cyl(SCREW[0], SCREW[1], SCREW_HEAD, Z_TOP - SCREW_HEAD_D, Z_TOP + 1))
    return s.removeSplitter()


# ---- build, check, export ------------------------------------------------------------------
def as_printed(doc):
    """Each part as it lies on the bed: front face down, back shell board side down, door on its tab end."""
    out = {}
    for name, axis, angle in (('Front', V(1, 0, 0), 180), ('Back', V(1, 0, 0), 180), ('Door', V(0, 1, 0), -90)):
        shp = doc.getObject(name).Shape.copy()
        if axis: shp.rotate(V(0, 0, 0), axis, angle)
        bb = shp.optimalBoundingBox(False, False)         # BoundBox can be loose after a cut
        shp.translate(V(-bb.XMin, -bb.YMin, -bb.ZMin))
        out[name] = shp
    return out


def overhangs(shp):
    """Faces off the bed that look down at more than 45 degrees: bridges and overhangs. Returns
    [area mm2, x0, y0, z0, x1, y1, z1] per connected patch, in the printed part's own frame."""
    vs, fs = shp.tessellate(0.03)
    patches = []
    for f in fs:
        p = [vs[i] for i in f]
        n = (p[1] - p[0]).cross(p[2] - p[0])
        if n.Length < 1e-9 or n.z / n.Length > -0.72 or min(q.z for q in p) < 0.05: continue
        bb = [min(q.x for q in p), min(q.y for q in p), min(q.z for q in p), max(q.x for q in p), max(q.y for q in p), max(q.z for q in p)]
        for m in patches:
            if all(bb[i] <= m[i + 4] + 0.3 and bb[i + 3] >= m[i + 1] - 0.3 for i in range(3)):
                m[0] += n.Length / 2
                m[1:4] = [min(m[i + 1], bb[i]) for i in range(3)]; m[4:7] = [max(m[i + 4], bb[i + 3]) for i in range(3)]
                break
        else:
            patches.append([n.Length / 2] + bb)
    return [[round(v, 2) for v in m] for m in patches if m[0] > 0.05]


def export(doc, out_dir):
    """STEP + STL per part, in print orientation."""
    import MeshPart
    os.makedirs(out_dir, exist_ok=True)
    files = []
    for name, shp in as_printed(doc).items():
        base = os.path.join(out_dir, f'b1-case-{name.lower()}' + ('-sla' if SLA else ''))
        shp.exportStep(base + '.step')
        MeshPart.meshFromShape(Shape=shp, LinearDeflection=0.02, AngularDeflection=0.15).write(base + '.stl')
        files += [base + '.step', base + '.stl']
    # All three on one plate, 5 mm apart: the part files all start at the origin, and a slicer
    # that keeps file positions prints them inside each other (it happened, 2026-12-11).
    plate, y = [], 0.0
    for name, shp in as_printed(doc).items():          # front, back, door
        s = shp.copy()
        bb = s.optimalBoundingBox()                  # BoundBox is loose on curved faces (0.4 mm in z)
        s.translate(App.Vector(0, y - bb.YMin, 0))   # already on the bed in print orientation
        plate.append(s)
        y += bb.YLength + 5.0
    # and the two shells alone: the door is the slow part (58 mm of small layers) and needs the
    # cell contacts to be tried, so a quick fit print can leave it out
    if SLA:                                  # a resin slicer places and supports each part itself
        return files
    for base, parts in (('b1-case-plate', plate), ('b1-case-shells', plate[:2])):
        base = os.path.join(out_dir, base)
        MeshPart.meshFromShape(Shape=Part.makeCompound(parts), LinearDeflection=0.02, AngularDeflection=0.15).write(base + '.stl')
        files.append(base + '.stl')
    return files


def port_report():
    """The port's numbers. Its response is not a formula: see acoustics/."""
    w0, zt0, s0 = HORN_THROAT
    slope = (HORN_END[1] - zt0) / (HORN_X0 - HORN_X1)
    area = lambda sec: sec[0] * sec[2] + sec[0] ** 2 / 4
    w, zt, sh = HORN_SEAT
    return {'open_on_board_mm': [round(HORN_X0 + zt0 / slope, 2), round(HORN_X0, 2)],
            'open_width_at_hole_mm': round(horn_section(MIC[0])[0], 2),
            'skin_over_port_at_board_end_mm': round(-HORN_SEAT[1], 2),
            'funnel_area_mm2': [round(area((w0, 0, s0 - zt0)), 1), round(area(HORN_END), 1)],
            'mouth_area_mm2': round(area(HORN_SEAT), 1),
            'felt_plug_mm': {'width': w, 'upright': sh, 'height': round(sh + w / 2, 2), 'thickness': FELT_T}}


def build(doc_name='b1_case'):
    board, comps = board_model()
    cell, contacts = cell_model()
    front, back, dr = front_shell(), back_shell(), door()
    vol = lambda a, b: round(a.common(b).Volume, 3)
    bb = front.fuse(back).fuse(dr).optimalBoundingBox(False, False)
    report = {
        'process': PROCESS,
        'outer_mm': [round(bb.XLength, 2), round(bb.YLength, 2), round(bb.ZLength, 2)],
        'volume_mm3': {'front': round(front.Volume), 'back': round(back.Volume), 'door': round(dr.Volume)},
        'valid': [front.isValid(), back.isValid(), dr.isValid()],
        'solids': [len(front.Solids), len(back.Solids), len(dr.Solids)],
        'port': port_report(),
        # every overlap must be 0
        'overlap_front_board': vol(front, board), 'overlap_front_parts': vol(front, comps),
        'overlap_back_board': vol(back, board), 'overlap_back_contacts': vol(back, contacts),
        'overlap_back_cell': vol(back, cell), 'overlap_door_cell': vol(dr, cell),
        'overlap_door_contacts': vol(dr, contacts), 'overlap_front_back': vol(front, back),
        'overlap_front_door': vol(front, dr), 'overlap_door_back': vol(dr, back),
    }
    doc = App.getDocument(doc_name) if doc_name in App.listDocuments() else App.newDocument(doc_name)
    for o in list(doc.Objects): doc.removeObject(o.Name)
    for name, shp, col in (('Board', board, (0.1, 0.45, 0.2)), ('Parts', comps, (0.7, 0.7, 0.7)),
                           ('Cell', cell, (0.8, 0.7, 0.2)), ('Contacts', contacts, (0.8, 0.8, 0.85)),
                           ('Back', back, (0.2, 0.2, 0.25)), ('Door', dr, (0.3, 0.3, 0.35)),
                           ('Front', front, (0.85, 0.5, 0.1))):
        o = doc.addObject('Part::Feature', name); o.Shape = shp
        if App.GuiUp:
            o.ViewObject.ShapeColor = col
            if name == 'Front': o.ViewObject.Transparency = 60
    doc.recompute()
    # what the printer has to bridge, per part as printed: check each one is a short bridge or a small hole
    report['overhangs'] = {n: overhangs(p) for n, p in as_printed(doc).items()}
    return doc, report


if __name__ == '__main__' or 'GEOM' in globals():
    doc, report = build()
    print(json.dumps(report, indent=1))
