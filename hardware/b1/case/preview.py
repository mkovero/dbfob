# Renders previews of the built case with matplotlib (bundled with FreeCAD): freecadcmd preview.py
# Writes preview-*.png next to this file: shaded views and cross-sections.
import os
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
import FreeCAD as App, Part

CASE = os.path.dirname(os.path.abspath(__file__)) if '__file__' in globals() else os.getcwd()
ns = {'__name__': 'make_case', '__file__': os.path.join(CASE, 'make_case.py')}
exec(compile(open(os.path.join(CASE, 'make_case.py')).read(), 'make_case.py', 'exec'), ns)
doc = ns['doc']
V = App.Vector
COL = {'Front': (0.93, 0.55, 0.15), 'Back': (0.25, 0.27, 0.32), 'Door': (0.36, 0.38, 0.44), 'Board': (0.1, 0.5, 0.25),
       'Parts': (0.75, 0.75, 0.75), 'Cell': (0.85, 0.75, 0.25), 'Contacts': (0.8, 0.8, 0.9)}


def view(name, objs, direction, offsets=None, size=(11, 4.5), up=1):
    """Shaded picture of the objects, seen from `direction` (towards the eye). Triangles, painted
    far to near; TechDraw's hidden-line projection loses the slope's free-form surface."""
    import numpy as np, MeshPart
    from matplotlib.collections import PolyCollection
    d = np.array(direction, float); d /= np.linalg.norm(d)
    r = np.cross([0, 0, up], d); r /= np.linalg.norm(r)
    u = np.cross(d, r)
    light = np.array([-0.35, -0.5, 0.8 * (1 if d[2] > 0 else -1)]); light /= np.linalg.norm(light)
    polys, cols, depth = [], [], []
    for o in objs:
        m = MeshPart.meshFromShape(Shape=doc.getObject(o).Shape, MaxLength=0.45)    # small triangles: they sort by depth
        p = np.array([[v.x, v.y, v.z] for v in m.Points]) + (np.array(offsets[o]) if offsets and o in offsets else 0)
        t = p[np.array([f.PointIndices for f in m.Facets])]
        n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
        ln = np.linalg.norm(n, axis=1); ok = ln > 1e-12
        t, n = t[ok], n[ok] / ln[ok, None]
        ok = n @ d > 0                                   # the faces that look at the eye
        t, n = t[ok], n[ok]
        shade = 0.42 + 0.58 * np.clip(n @ light, 0, 1) + 0.25 * np.clip(n @ d, 0, 1) ** 8
        polys.append(np.stack([t @ r, t @ u], axis=2)); depth.append(t.mean(axis=1) @ d)
        cols.append(np.clip(np.outer(shade, COL[o]), 0, 1))
    polys, cols, depth = np.concatenate(polys), np.concatenate(cols), np.concatenate(depth)
    o = np.argsort(depth)
    fig, ax = plt.subplots(figsize=size, dpi=160)
    ax.add_collection(PolyCollection(polys[o], facecolors=cols[o], edgecolors=cols[o], linewidths=0.25))
    ax.autoscale(); ax.set_aspect('equal'); ax.set_axis_off()
    fig.savefig(os.path.join(CASE, f'preview-{name}.png'), bbox_inches='tight', pad_inches=0.1); plt.close(fig)


def section(name, plane, d, objs, xlim, ylim, size):
    """Cut by the plane normal to x or y at d; draws each object's cut outline."""
    fig, ax = plt.subplots(figsize=size, dpi=160)
    nrm = V(1, 0, 0) if plane == 'x' else V(0, 1, 0)
    for o in objs:
        for w in doc.getObject(o).Shape.slice(nrm, d):
            pts = w.discretize(Deflection=0.01)
            xs = [p.y if plane == 'x' else p.x for p in pts]; zs = [p.z for p in pts]
            ax.fill(xs, zs, color=COL[o], alpha=0.85, lw=0.4, ec='k')
    ax.set_aspect('equal'); ax.set_xlim(*xlim); ax.set_ylim(*ylim); ax.grid(lw=0.2)
    ax.set_title(f'{name}: {plane} = {d} mm', fontsize=8); ax.tick_params(labelsize=6)
    fig.savefig(os.path.join(CASE, f'preview-{name}.png'), bbox_inches='tight'); plt.close(fig)


CASEP = ['Front', 'Back', 'Door']
view('front', CASEP, (-0.45, -0.6, 0.66))
view('back', CASEP, (-0.45, -0.6, -0.66), up=-1)
view('exploded', CASEP + ['Board', 'Parts', 'Cell', 'Contacts'], (-0.45, -0.6, -0.66),
     {'Front': (0, 0, 14), 'Door': (0, 0, -18), 'Cell': (0, 0, -9)}, size=(11, 8), up=-1)
YCc = ns['YC']
ALL = ['Front', 'Back', 'Door', 'Board', 'Parts', 'Cell', 'Contacts']
section('section-long', 'y', YCc, ALL, (-4, 86), (-14.5, 6), (14, 3.6))
section('section-port', 'y', YCc, ALL, (-4, 22), (-14, 5.5), (10, 7.6))
section('section-cell', 'x', 50.0, ALL, (-3.5, 14), (-14.5, 6), (5, 6))
print('previews written')
