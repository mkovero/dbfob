# dbfob B1 case - FreeCAD script. Builds the front shell, the back shell and the cell door around
# the B1 stick from board_geometry.json (gen_geometry.py), checks the fit, and exports.
#
# Run inside FreeCAD (GUI or freecadcmd, see export_all.py). The design and its numbers are in
# README.md. Made for FDM on a 0.4 mm nozzle: every part prints without supports.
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
PLATE = 1.6                 # the tip's back plate: the mic port goes through it
CHAMFER = 0.6               # front face edge (it lies on the print bed: a chamfer, not a round)
ROUND = 0.8                 # back edge of the tip

# the cell: its axis is where the MY-AAA-07 contact's dimple is, 5.65 mm off the board
AX_Z = -5.65
R_BAY = 5.6                 # cell (10.5 max) + 0.35 all round
CELL_X = GEOM['cell_center_x']
XB0, XB1 = 24.5, 76.1       # the bay's end walls: over-travel stops just behind the contacts' plates
SLOT_HW = 4.45              # the bay opens onto the board this wide; outside it, ledges hold the board's edges
X_MIN, TIP_R = -2.45, 4.0   # tip end and its corner radius
XN, AN = 23.0, 7.0          # nose of the barrel: half an ellipsoid, this long, towards the tip
XT, AT = 78.9, 5.0          # tail: the same, shorter

# mic port: straight through the back plate, under the board's 0.6 mm sound hole
MIC = next(tuple(h['at']) for h in GEOM['holes'] if h['ref'] == 'MK1')
THROAT_D, THROAT_L = 1.5, 0.4      # then a 45 degree cone to the outside
PORT_OUT_D = THROAT_D + 2 * (PLATE - THROAT_L)

# front shell to back shell: a toe at the tip, one screw at the tail, short lips at the sides
X_SEAM = -CL                # the front shell's tip wall rises past the back plate from here outwards
TOE_HW, TOE_L, TOE_T, TOE_CL = 3.0, 1.0, 0.8, 0.15
SCREW = (80.8, YC)          # M2 x 6 button head (ISO 7380), thread-forming, from the front
SCREW_CLEAR, SCREW_HEAD, SCREW_HEAD_D = 2.4, 4.2, 2.4
SCREW_PILOT, SCREW_DEPTH = 1.8, 4.6
LIP_IN, LIP_W, LIP_H, LIP_CL = 0.35, 0.8, 0.8, 0.15
LIPS = [(3.0, 21.0), (77.0, 78.4)]     # x spans; the bay's rails leave no room for one between

# keyring: a cross hole through the tail, countersunk so a split ring turns in it
RING_X, RING_Z, RING_D, RING_CSK_D, RING_CSK_L = 80.0, -8.8, 3.6, 8.0, 2.2

# cell door: half a tube that snaps over the bay's rails
LAP_Z = -3.2                # the rails are thinned from here to their top, the door's skirts lap over them
RAIL_HW = 6.6               # outer face of the thinned rail
SKIRT_CL = 0.1
BEAD_R, BEAD_Z = 0.3, -4.3  # a bead along each skirt, 0.2 mm into a groove in the rail
DOOR_END_CL = 0.15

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
SLOT, TONGUE_T, NUB_D, NUB_GAP = 0.8, 0.8, 2.5, 0.2
DIMPLE_D, DIMPLE_DEPTH = 4.0, 0.4
RIB = 0.6                   # the front holds the board within RIB of its edge
RIB_CL = 0.25               # ... but stays this far from any part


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
    return face.revolve(V(xc, YC, AX_Z), V(1, 0, 0), 360)


def edges_at_z(shape, z):
    return [e for e in shape.Edges if all(abs(v.Point.z - z) < 1e-6 for v in e.Vertexes)]


def outline(z0, z1):
    """The case's outline seen from the front, as a prism: round corners at the tip, half an
    ellipse at the tail."""
    b = box(X_MIN, YC - HW, z0, XT, YC + HW, z1)
    tip = [e for e in b.Edges if abs(e.Vertexes[0].Point.x - X_MIN) < 1e-6 and abs(e.Vertexes[-1].Point.x - X_MIN) < 1e-6
           and abs(e.Vertexes[0].Point.z - e.Vertexes[-1].Point.z) > 1e-6]
    return b.makeFillet(TIP_R, tip).fuse(ecyl(XT, AT, z0, z1)).removeSplitter()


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
    return s.makeChamfer(CHAMFER, edges_at_z(s, Z_TOP))


def blade():
    """The thin tip's back half, full outline, rounded on the back."""
    s = outline(-PLATE, 0)
    return s.makeFillet(ROUND, edges_at_z(s, -PLATE))


def barrel():
    """Everything behind the board from the nose to the tail: straight sides down to the cell's
    axis, round below it."""
    upper = box(XN, YC - HW, AX_Z, XT, YC + HW, 0).fuse(ecyl(XN, AN, AX_Z, 0)).fuse(ecyl(XT, AT, AX_Z, 0))
    lower = xcyl(XN, XT, HW).fuse(ellipsoid(XN, AN)).fuse(ellipsoid(XT, AT))
    lower = lower.common(box(XN - AN - 1, YC - HW - 1, AX_Z - HW - 1, XT + AT + 1, YC + HW + 1, AX_Z))
    return upper.fuse(lower).removeSplitter()


# ---- parts ----------------------------------------------------------------------------------
def toe():
    """Wedge on the back plate's tip edge, under the roof of the front shell's tip wall."""
    x0, x1 = X_SEAM - TOE_L, X_SEAM + DOOR_END_CL
    pts = [V(x1, YC - TOE_HW, 0), V(x0, YC - TOE_HW, 0), V(x0, YC - TOE_HW, -TOE_T / 2), V(x1, YC - TOE_HW, -TOE_T)]
    return Part.Face(Part.makePolygon(pts + [pts[0]])).extrude(V(0, 2 * TOE_HW, 0))


def lips(grow, h):
    s = None
    for x0, x1 in LIPS:
        b = ybox(x0 - grow, x1 + grow, YC + CL + LIP_IN - grow, YC + CL + LIP_IN + LIP_W + grow, -h, 0)
        s = b if s is None else s.fuse(b)
    return s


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
    s = s.fuse(ybox(XB0, XB1, RAIL_HW, HW + 1, AX_Z - 0.01, LAP_Z))            # room for the door's skirts
    for sgn in (-1, 1):                                                        # groove for the bead
        s = s.fuse(xcyl(XB0, XB1, BEAD_R, YC + sgn * RAIL_HW, BEAD_Z))
    return s


def back_shell():
    s = blade().common(box(X_SEAM + DOOR_END_CL, -50, -50, 200, 50, 50)).fuse(barrel())
    s = s.cut(bay())
    if KEY:
        fins = ybox(KEY_X, KEY_X + KEY_T, KEY_HW, R_BAY + 0.1, AX_Z, 0)
        s = s.fuse(fins.cut(xcyl(KEY_X - 1, KEY_X + KEY_T + 1, R_BAY).cut(box(0, -50, AX_Z, 200, 50, 50))))
    s = s.fuse(toe())
    s = s.cut(lips(LIP_CL, LIP_H + LIP_CL))                                    # grooves for the front's lips
    # mic port: throat at the board, opening out
    s = s.cut(cyl(MIC[0], MIC[1], THROAT_D, -THROAT_L - 0.01, 0.01))
    s = s.cut(Part.makeCone(PORT_OUT_D / 2 + 0.01, THROAT_D / 2, PLATE - THROAT_L + 0.01, V(MIC[0], MIC[1], -PLATE - 0.01)))
    s = s.cut(ring_hole())
    s = s.cut(cyl(SCREW[0], SCREW[1], SCREW_PILOT, -SCREW_DEPTH, 0.01))
    # thumbnail scoop at the door's tail end
    s = s.cut(Part.makeSphere(4.0, V(XB1 + 2.3, YC, AX_Z - HW - 3.0)))
    return s.removeSplitter()


def door():
    x0, x1 = XB0 + DOOR_END_CL, XB1 - DOOR_END_CL
    s = xcyl(x0, x1, HW).cut(xcyl(x0 - 1, x1 + 1, R_BAY)).common(box(x0, -50, -50, x1, 50, AX_Z))
    s = s.fuse(ybox(x0, x1, RAIL_HW + SKIRT_CL, HW, AX_Z, LAP_Z - SKIRT_CL))
    for sgn in (-1, 1):
        bead = xcyl(x0, x1, BEAD_R, YC + sgn * (RAIL_HW + SKIRT_CL), BEAD_Z)
        s = s.fuse(bead.common(box(x0, YC - HW, -50, x1, YC + HW, 50)))
    return s.removeSplitter()


def front_shell():
    s = front_outer()
    cap = blade().common(box(-50, -50, -50, X_SEAM, 50, 50))                  # tip wall, up past the back plate
    cap = cap.cut(box(X_SEAM - TOE_L - 0.2, YC - TOE_HW - 0.2, -TOE_T - TOE_CL, X_SEAM + 1, YC + TOE_HW + 0.2, 0.01))
    s = s.fuse(cap)
    s = s.cut(pocket(-0.01, Z_CEIL))
    # ribs along the board's edges, cut back around the parts
    ribs = pocket(BT, Z_CEIL).cut(box(RIB, RIB, BT - 1, BL - RIB, BW - RIB, Z_CEIL + 1))
    for p in PARTS.values():
        x0, y0, x1, y1 = p['bbox']
        ribs = ribs.cut(box(x0 - RIB_CL, y0 - RIB_CL, BT - 1, x1 + RIB_CL, y1 + RIB_CL, BT + p['height'] + RIB_CL))
    s = s.fuse(ribs)
    s = s.fuse(lips(0, LIP_H))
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
    """Each part as it lies on the bed: front face down, back shell board side down, door on end."""
    out = {}
    for name, axis, angle in (('Front', V(1, 0, 0), 180), ('Back', V(1, 0, 0), 180), ('Door', V(0, 1, 0), 90)):
        shp = doc.getObject(name).Shape.copy()
        if axis: shp.rotate(V(0, 0, 0), axis, angle)
        bb = shp.BoundBox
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
        base = os.path.join(out_dir, f'b1-case-{name.lower()}')
        shp.exportStep(base + '.step')
        MeshPart.meshFromShape(Shape=shp, LinearDeflection=0.02, AngularDeflection=0.15).write(base + '.stl')
        files += [base + '.step', base + '.stl']
    return files


def port_report():
    """Acoustic mass (length over area) of the case's port against the board's own sound hole."""
    hole_d, r0, r1 = next(h['d'] for h in GEOM['holes'] if h['ref'] == 'MK1'), THROAT_D / 2, PORT_OUT_D / 2
    board = BT / (math.pi * hole_d ** 2 / 4)
    case = THROAT_L / (math.pi * r0 ** 2) + (PLATE - THROAT_L) / (math.pi * r0 * r1)
    return {'board_hole_l_over_a_per_mm': round(board, 2), 'case_port_l_over_a_per_mm': round(case, 2),
            'case_adds_percent': round(100 * case / board, 1),
            'resonance_shift_percent': round(100 * ((1 + case / board) ** -0.5 - 1), 1),
            'path_board_plus_case_mm': round(BT + PLATE, 2)}


def build(doc_name='b1_case'):
    board, comps = board_model()
    cell, contacts = cell_model()
    front, back, dr = front_shell(), back_shell(), door()
    vol = lambda a, b: round(a.common(b).Volume, 3)
    bb = front.fuse(back).fuse(dr).optimalBoundingBox(False, False)
    report = {
        'outer_mm': [round(bb.XLength, 2), round(bb.YLength, 2), round(bb.ZLength, 2)],
        'volume_mm3': {'front': round(front.Volume), 'back': round(back.Volume), 'door': round(dr.Volume)},
        'valid': [front.isValid(), back.isValid(), dr.isValid()],
        'solids': [len(front.Solids), len(back.Solids), len(dr.Solids)],
        'port': port_report(),
        # every overlap must be 0, except the door's beads in the rails' grooves (door_back_snap)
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
