# 3D Helmholtz model of the real nose: the case's outer form with the port (acoustic_body() in
# ../make_case.py, as STEP), in a ball of air, a plane wave arriving in the stick's plane of
# symmetry. Half the ball is meshed (the mirror plane is a rigid wall). Gives the same two things
# as horn_axi.py: blocked pressure at the board's sound hole, and the impedance looking out.
#
#   [FELT=x0,x1,rayl] python horn_3d.py air-35.step out.npz f_max 35 f1 f2 ...
import sys, json, os
import numpy as np
import gmsh
from scipy.sparse.linalg import splu
from skfem import MeshTet, Basis, FacetBasis, ElementTetP2, BilinearForm, LinearForm
from skfem.helpers import dot, grad

C0, RHO_C, HOLE_R = 343e3, 1.204 * 343.0, 0.3
GEOM = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'board_geometry.json')))
YC = GEOM['board']['w'] / 2
MIC = next(h['at'] for h in GEOM['holes'] if h['ref'] == 'MK1')
CEN = np.array([4.0, YC, -2.0])                 # ACOUSTIC_CENTRE in ../make_case.py


def mesh(step, h_far, h_near):
    gmsh.initialize(); gmsh.option.setNumber('General.Terminal', 0)
    gmsh.model.occ.importShapes(step)                  # the air itself, from ../make_case.py acoustic_air()
    gmsh.model.occ.synchronize()
    f = gmsh.model.mesh.field
    b = f.add('Box')
    for k, v in (('VIn', h_near), ('VOut', h_far), ('XMin', -4), ('XMax', 11), ('YMin', YC - 1), ('YMax', YC + 8), ('ZMin', -7), ('ZMax', 1), ('Thickness', 10)):
        f.setNumber(b, k, v)
    s = f.add('Ball')
    for k, v in (('VIn', 0.1), ('VOut', h_far), ('XCenter', MIC[0]), ('YCenter', YC), ('ZCenter', 0), ('Radius', 0.5), ('Thickness', 2.5)):
        f.setNumber(s, k, v)
    m = f.add('Min'); f.setNumbers(m, 'FieldsList', [b, s]); f.setAsBackgroundMesh(m)
    for o in ('MeshSizeFromPoints', 'MeshSizeFromCurvature', 'MeshSizeExtendFromBoundary'):
        gmsh.option.setNumber('Mesh.' + o, 0)
    gmsh.option.setNumber('Mesh.Algorithm3D', 10)
    gmsh.model.mesh.generate(3)
    tags, xyz, _ = gmsh.model.mesh.getNodes()
    idx = np.full(int(tags.max()) + 1, -1); idx[tags.astype(int)] = np.arange(len(tags))
    tet = np.concatenate([gmsh.model.mesh.getElements(3, v[1])[2][0] for v in gmsh.model.getEntities(3)]).reshape(-1, 4)
    gmsh.finalize()
    t = idx[tet.astype(int)]
    used = np.unique(t)
    ren = np.full(len(tags), -1); ren[used] = np.arange(len(used))
    return MeshTet(xyz.reshape(-1, 3)[used].T.copy(), ren[t].T.copy())


class Model:
    def __init__(self, step, f_max, R, felt=None):
        """felt: (x0, x1, rayl): a resistive layer filling the port between x0 and x1, with that
        flow resistance in Pa s/m in all (air's impedance is 413)."""
        self.felt = felt
        lam = C0 / f_max
        self.R = R
        self.m = mesh(step, lam / 4.5, min(lam / 7, 0.8))
        e = ElementTetP2()
        self.b = Basis(self.m, e)
        outer = self.m.facets_satisfying(lambda x: (abs(np.linalg.norm(x - CEN[:, None], axis=0) - R) < 0.02 * R) & (x[1] > YC + 1e-6), boundaries_only=True)
        tapf = self.m.facets_satisfying(lambda x: (abs(x[2]) < 1e-4) & (np.hypot(x[0] - MIC[0], x[1] - YC) < HOLE_R), boundaries_only=True)
        fo, ft = FacetBasis(self.m, e, facets=outer), FacetBasis(self.m, e, facets=tapf)
        kform = BilinearForm(lambda u, v, w: dot(grad(u), grad(v)))
        self.K = kform.assemble(self.b).tocsc()
        self.Ks = None
        if felt:                                     # for the forward port (git b1c9b00): the only air in this box was the port's
            els = self.m.elements_satisfying(lambda x: (x[0] > felt[0]) & (x[0] < felt[1]) & (x[1] < YC + 5.5) & (x[2] < -0.3) & (x[2] > -9.5))
            self.Ks = kform.assemble(Basis(self.m, e, elements=els)).tocsc()
        self.M = BilinearForm(lambda u, v, w: u * v).assemble(self.b).tocsc()
        self.B = BilinearForm(lambda u, v, w: u * v).assemble(fo).tocsc()
        self.t = LinearForm(lambda v, w: 1.0 * v).assemble(ft)
        self.tap_area = self.t.sum()              # half the hole
        self.x = self.b.doflocs

    def solve(self, f, dirs):
        """dirs: unit vectors the wave travels along. Returns p_b per direction, z_h."""
        k = 2 * np.pi * f / C0
        beta = 1j * k + 1 / self.R
        n = (self.x - CEN[:, None]) / self.R
        A = (self.K - k * k * self.M + beta * self.B).astype(complex)
        if self.Ks is not None:                      # in the felt the air is heavy and lossy: rho (1 - i sigma / (w rho))
            sigma = self.felt[2] / ((self.felt[1] - self.felt[0]) * 1e-3)
            A = A + (1 / (1 - 1j * sigma / (2 * np.pi * f * 1.204)) - 1) * self.Ks
        lu = splu(A.tocsc())
        p_b = []
        for d in dirs:
            d = np.asarray(d, float)
            g = (-1j * k * (d @ n) + beta) * np.exp(-1j * k * (d @ (self.x - CEN[:, None])))
            p_b.append(self.t @ lu.solve(self.B @ g) / self.tap_area)
        p2 = lu.solve(1j * k * self.t.astype(complex))
        z_h = (self.t @ p2 / self.tap_area) * RHO_C / (np.pi * (HOLE_R * 1e-3) ** 2)   # the mirror doubles the half hole's flow
        return np.array(p_b), z_h


# the wave travels along these, in the x-z plane: onto the nose, onto the back (the cell's side),
# onto the front (the LEDs' side), onto the tail, and between
DIRS = {'nose': (1, 0, 0), 'nose/back': (0.7071, 0, 0.7071), 'back': (0, 0, 1), 'nose/front': (0.7071, 0, -0.7071),
        'front': (0, 0, -1), 'tail': (-1, 0, 0)}

if __name__ == '__main__':
    import time
    step, out, f_max, R = sys.argv[1], sys.argv[2], float(sys.argv[3]), float(sys.argv[4])
    freqs = [float(a) for a in sys.argv[5:]]
    t0 = time.time()
    felt = tuple(float(v) for v in os.environ['FELT'].split(',')) if os.environ.get('FELT') else None   # x0,x1,rayl
    md = Model(step, f_max, R, felt)
    print('dofs', md.b.N, 'tap area', md.tap_area, 'expected', np.pi * HOLE_R ** 2 / 2, 'mesh s', round(time.time() - t0), flush=True)
    res = []
    for f in freqs:
        t0 = time.time()
        pb, zh = md.solve(f, DIRS.values())
        res.append((f, pb, zh))
        np.savez(out, freqs=[r[0] for r in res], pb=np.array([r[1] for r in res]), zh=np.array([r[2] for r in res]), dirs=list(DIRS))
        print(f'{f/1e3:6.2f} kHz ' + ' '.join(f'{20*np.log10(abs(p)):6.1f}' for p in pb) + f'  ({time.time()-t0:.0f} s)', flush=True)
