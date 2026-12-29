# Axisymmetric Helmholtz model of the B1 case's nose and mic horn: a body of revolution in open
# air, a plane wave arriving along the axis, rigid walls. Fast enough to search shapes with.
#
# For each frequency it solves twice: the pressure at the board's sound hole with the hole
# blocked (p_b, relative to the incident wave), and the acoustic impedance the hole sees looking
# into the horn (Z_h). mic.py puts the board's hole and the mic behind that.
#
# Needs gmsh and scikit-fem (see README.md). Lengths in mm.
import numpy as np
import gmsh
from scipy.sparse.linalg import splu
from skfem import MeshTri, Basis, FacetBasis, ElementTriP2, BilinearForm, LinearForm
from skfem.helpers import dot, grad

C0 = 343e3          # mm/s
RHO_C = 1.204 * 343.0   # Pa s/m
HOLE_R = 0.3        # the board's sound hole


def nose_profile(body_r=8.0, nose_a=5.0, n=24):
    """(z, r) from the body's shoulder to the tip: a quarter ellipse. z = 0 at the tip."""
    t = np.linspace(0, np.pi / 2, n)
    return [(nose_a * (1 - np.sin(t[i])), body_r * np.cos(t[i])) for i in range(n)]


def cone_wall(mouth_r, throat_r, length, body_r=8.0, nose_a=5.0, lip=0.0, n=24):
    """The wall from the body's shoulder to the corner of the horn's closed end. The horn is a
    cone on the axis, `length` deep from the nose's tip; `lip` rounds its mouth."""
    pts = [p for p in nose_profile(body_r, nose_a, n) if p[1] > mouth_r + lip + 1e-6]
    zm = nose_a * (1 - np.sqrt(max(0.0, 1 - ((mouth_r + lip) / body_r) ** 2)))
    if lip > 0:
        pts.append((zm, mouth_r + lip))
        for a in np.linspace(0, np.pi / 2, 7)[1:]:
            pts.append((zm + lip * np.sin(a), mouth_r + lip * np.cos(a)))
        z0 = zm + lip
    else:
        pts.append((zm, mouth_r)); z0 = zm
    pts.append((length, throat_r))
    return pts


def flare_wall(mouth_r, throat_r, length, power=1.0, body_r=8.0, nose_a=5.0, lip=0.0, n=24):
    """As cone_wall, with the horn's radius growing as (distance from the throat) ** power:
    1 is a cone, more is a trumpet, less is a bowl."""
    pts = cone_wall(mouth_r, throat_r, length, body_r, nose_a, lip, n)
    (z0, r0), (z1, r1) = pts[-2], pts[-1]
    mid = [(z0 + (z1 - z0) * u, r1 + (r0 - r1) * (1 - u) ** power) for u in np.linspace(0, 1, 26)[1:-1]]
    return pts[:-1] + mid + pts[-1:]


def mesh(wall, sphere_r, h_far, h_near, zc=6.0):
    """Air between the wall (extended as a cylinder out through the sphere) and the sphere."""
    body_r = wall[0][1]
    gmsh.initialize(); gmsh.option.setNumber('General.Terminal', 0)
    g = gmsh.model.geo
    ze = zc + np.sqrt(sphere_r ** 2 - body_r ** 2)
    P = lambda z, r, h: g.addPoint(z, r, 0, h)
    c = P(zc, 0, h_far); front = P(zc - sphere_r, 0, h_far); top = P(zc, sphere_r, h_far); out = P(ze, body_r, h_far)
    wp = [P(z, r, h_near if z < 12 else h_far) for z, r in wall]
    L, r0 = wall[-1]
    assert r0 > HOLE_R + 0.05
    tap = P(L, HOLE_R, h_near / 3); ax = P(L, 0, h_near / 3)
    lines = [g.addCircleArc(front, c, top), g.addCircleArc(top, c, out), g.addLine(out, wp[0])]
    lines += [g.addLine(wp[i], wp[i + 1]) for i in range(len(wp) - 1)]
    lines += [g.addLine(wp[-1], tap), g.addLine(tap, ax), g.addLine(ax, front)]
    s = g.addPlaneSurface([g.addCurveLoop(lines)])
    g.synchronize()
    f = gmsh.model.mesh.field
    d = f.add('Distance'); f.setNumbers(d, 'CurvesList', lines[3:-1]); f.setNumber(d, 'Sampling', 200)
    t = f.add('Threshold'); f.setNumber(t, 'InField', d)
    f.setNumber(t, 'SizeMin', h_near); f.setNumber(t, 'SizeMax', h_far); f.setNumber(t, 'DistMin', 1.0); f.setNumber(t, 'DistMax', 8.0)
    f.setAsBackgroundMesh(t)
    gmsh.model.mesh.generate(2)
    tags, xyz, _ = gmsh.model.mesh.getNodes()
    idx = {int(tg): i for i, tg in enumerate(tags)}
    xy = xyz.reshape(-1, 3)[:, :2]
    tri = gmsh.model.mesh.getElements(2, s)[2][0].reshape(-1, 3)
    gmsh.finalize()
    t_ = np.vectorize(idx.get)(tri.astype(int))
    used = np.unique(t_)                               # the arcs' centre point is not in the mesh
    renum = np.full(len(xy), -1); renum[used] = np.arange(len(used))
    m = MeshTri(xy[used].T.copy(), renum[t_].T.copy())
    return m, zc, (L, r0)


class Model:
    def __init__(self, wall, f_max, sphere_r=40.0, screen=None):
        """screen: (z0, z1, rayl): a resistive layer across the horn between z0 and z1 (mm from
        the nose's tip), with that flow resistance in Pa s/m in all. Air is 413."""
        self.screen = screen
        lam = C0 / f_max
        self.R = sphere_r
        self.m, self.zc, (self.L, self.r0) = mesh(wall, sphere_r, lam / 5, min(lam / 8, 0.35))
        self.b = Basis(self.m, ElementTriP2())
        R, zc, L = self.R, self.zc, self.L
        outer = self.m.facets_satisfying(lambda x: abs(np.hypot(x[0] - zc, x[1]) - R) < 1e-3 * R, boundaries_only=True)
        tapf = self.m.facets_satisfying(lambda x: (abs(x[0] - L) < 1e-6) & (x[1] < HOLE_R + 1e-6), boundaries_only=True)
        fo, ft = FacetBasis(self.m, ElementTriP2(), facets=outer), FacetBasis(self.m, ElementTriP2(), facets=tapf)
        kform = BilinearForm(lambda u, v, w: dot(grad(u), grad(v)) * w.x[1])
        self.K = kform.assemble(self.b).tocsc()
        self.Ks = None
        if screen:
            z0, z1, _ = screen
            zs, rs = np.array([p[0] for p in wall]), np.array([p[1] for p in wall])
            o = np.argsort(zs[rs < wall[0][1] - 1e-9])
            inside = lambda x: (x[0] > z0) & (x[0] < z1) & (x[1] < np.interp(x[0], zs[rs < wall[0][1] - 1e-9][o], rs[rs < wall[0][1] - 1e-9][o]) + 0.05)
            els = self.m.elements_satisfying(inside)
            self.Ks = kform.assemble(Basis(self.m, ElementTriP2(), elements=els)).tocsc()
        self.M = BilinearForm(lambda u, v, w: u * v * w.x[1]).assemble(self.b).tocsc()
        self.B = BilinearForm(lambda u, v, w: u * v * w.x[1]).assemble(fo).tocsc()
        self.t = LinearForm(lambda v, w: v * w.x[1]).assemble(ft)
        self.tap_area = self.t.sum()                 # = HOLE_R^2 / 2
        self.x = self.b.doflocs

    def solve(self, f, angles=(0.0,)):
        """p_b: blocked pressure at the hole over the incident pressure, one per angle of
        incidence (degrees off the nose; the hole is on the axis, so only the wave's part that
        is round about the axis reaches it: J0(k r sin) exp(-i k z cos)). z_h: impedance at the
        hole looking into the horn, Pa s/m3."""
        from scipy.special import j0, j1
        k = 2 * np.pi * f / C0
        beta = 1j * k + 1 / self.R
        z, r = self.x
        nz, nr = (z - self.zc) / self.R, r / self.R
        A = (self.K - k * k * self.M + beta * self.B).astype(complex)
        if self.Ks is not None:                      # in the layer the air is heavy and lossy: rho (1 - i sigma / (w rho))
            z0, z1, rayl = self.screen
            sigma = rayl / ((z1 - z0) * 1e-3)
            A = A + (1 / (1 - 1j * sigma / (2 * np.pi * f * 1.204)) - 1) * self.Ks
        lu = splu(A.tocsc())
        p_b = []
        for ang in angles:
            c, s = np.cos(np.radians(ang)), np.sin(np.radians(ang))
            e = np.exp(-1j * k * z * c)
            g = (-1j * k * c * nz + beta) * j0(k * r * s) * e - nr * k * s * j1(k * r * s) * e
            p_b.append(self.t @ lu.solve(self.B @ g) / self.tap_area)
        p2 = lu.solve(1j * k * self.t.astype(complex))
        z_h = (self.t @ p2 / self.tap_area) * RHO_C / (np.pi * (HOLE_R * 1e-3) ** 2)
        return np.array(p_b), z_h

    def sweep(self, freqs, angles=(0.0,)):
        out = [self.solve(f, angles) for f in freqs]
        return np.array([o[0] for o in out]), np.array([o[1] for o in out])
