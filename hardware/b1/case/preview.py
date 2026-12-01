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


def view(name, objs, direction, offsets=None, size=(11, 4.5), turn=True):
    """Hidden-line drawing of the objects, seen from `direction`."""
    import TechDraw
    shapes = []
    for o in objs:
        s = doc.getObject(o).Shape.copy()
        if offsets and o in offsets: s.translate(V(*offsets[o]))
        shapes.append(s)
    groups = TechDraw.projectEx(Part.makeCompound(shapes), V(*direction))   # V, V1, VN, VO, VI, H...
    fig, ax = plt.subplots(figsize=size, dpi=160)
    for g, lw, col in ((groups[0], 0.9, '#1b1d22'), (groups[3], 0.9, '#1b1d22'), (groups[1], 0.4, '#8a8f98')):   # sharp, outline, smooth
        for e in g.Edges:
            pts = e.discretize(Deflection=0.02)
            ax.plot([-p.y if turn else p.x for p in pts], [p.x if turn else p.y for p in pts], color=col, lw=lw, solid_capstyle='round')
    ax.set_aspect('equal'); ax.set_axis_off()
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
view('back', CASEP, (-0.45, -0.6, -0.66))
view('exploded', CASEP + ['Board', 'Parts', 'Cell', 'Contacts'], (-0.45, -0.6, -0.66),
     {'Front': (0, 0, 14), 'Door': (0, 0, -18), 'Cell': (0, 0, -9)}, size=(11, 8))
YCc = ns['YC']
ALL = ['Front', 'Back', 'Door', 'Board', 'Parts', 'Cell', 'Contacts']
section('section-long', 'y', YCc, ALL, (-4, 86), (-14.5, 6), (14, 3.6))
section('section-port', 'y', YCc, ALL, (-3.5, 12), (-3, 5.5), (9, 5))
section('section-cell', 'x', 50.0, ALL, (-3.5, 14), (-14.5, 6), (5, 6))
print('previews written')
