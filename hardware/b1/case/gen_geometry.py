#!/usr/bin/env python3
"""board_geometry.json for the B1 case, from ../b1.kicad_pcb (needs KiCad's pcbnew module).

Frame: x along the stick from the mic tip, y across it (up, seen from the front), z = 0 at the
board's back face; parts stand on the front at z = t. Heights are from the datasheets."""
import json, os, pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
X0, Y0, W, L, T = 100.0, 100.0, 10.5, 78.5, 1.6
HEIGHT = {'MK': 1.0, 'SW': 1.5, 'D': 0.8, 'U3': 1.45, 'U': 0.6, 'L': 1.0, 'C': 0.95, 'R': 0.55, 'NT': 0.0}

BODY = {'SW1': (5.1, 5.1), 'MK1': (3.5, 2.65), 'U3': (3.0, 3.0), 'L1': (2.2, 1.8)}


def height(ref):
    for k in sorted(HEIGHT, key=len, reverse=True):
        if ref.startswith(k): return HEIGHT[k]
    return None


def xy(p): return [round(p.x / 1e6 - X0, 3), round(Y0 + W - p.y / 1e6, 3)]


board = pcbnew.LoadBoard(os.path.join(HERE, '..', 'b1.kicad_pcb'))
parts, holes = {}, []
for f in board.GetFootprints():
    ref = f.GetReference()
    for p in f.Pads():
        if p.GetDrillSizeX() and p.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
            holes.append({'ref': ref, 'at': xy(p.GetPosition()), 'd': round(p.GetDrillSizeX() / 1e6, 3)})
    h = height(ref)
    if f.IsFlipped() or not h: continue
    xs, ys = [], []
    for p in f.Pads():
        bb = p.GetBoundingBox()
        for q in (pcbnew.VECTOR2I(bb.GetLeft(), bb.GetTop()), pcbnew.VECTOR2I(bb.GetRight(), bb.GetBottom())):
            x, y = xy(q); xs.append(x); ys.append(y)
    if ref in BODY:                      # body larger than its pads: (size along x, along y) as placed
        c, (bx, by) = xy(f.GetPosition()), BODY[ref]
        xs += [c[0] - bx / 2, c[0] + bx / 2]; ys += [c[1] - by / 2, c[1] + by / 2]
    parts[ref] = {'center': xy(f.GetPosition()), 'bbox': [round(v, 3) for v in (min(xs), min(ys), max(xs), max(ys))], 'height': h}
bt = next(f for f in board.GetFootprints() if f.GetReference() == 'BT1')
geom = {'board': {'l': L, 'w': W, 't': T}, 'cell_center_x': xy(bt.GetPosition())[0],
        'parts': dict(sorted(parts.items())), 'holes': sorted(holes, key=lambda h: (h['ref'], h['at']))}
json.dump(geom, open(os.path.join(HERE, 'board_geometry.json'), 'w'), indent=1)
print('parts', len(parts), 'holes', len(holes))
