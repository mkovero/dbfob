# The board's sound hole and the mic behind it, as lossy tubes and a cavity, and the cascade
# with what the horn model gives. The mic's insides (SPH0655LM4H-1) are not published: PORT and
# VOLUME below are typical values for a bottom-port MEMS mic, an assumption. They set where the
# bare board's own resonance lies; the case's share (cased over bare) depends on them only weakly.
import numpy as np
from scipy.special import jv

RHO, C, MU, GAMMA, PR = 1.204, 343.0, 1.825e-5, 1.4, 0.71
BOARD_HOLE = (0.3e-3, 1.6e-3)       # radius, length
MIC_PORT = (0.1625e-3, 0.25e-3)     # assumed
MIC_VOLUME = 0.5e-9                 # assumed front volume, m3


def tube(f, a, length):
    """ABCD matrix of a round tube with viscous and thermal losses (Zwikker and Kosten)."""
    w = 2 * np.pi * f
    area = np.pi * a * a
    def F(s):
        x = s * np.sqrt(-1j)
        return 2 * jv(1, x) / (x * jv(0, x))
    sv = a * np.sqrt(w * RHO / MU)
    Z = 1j * w * RHO / (area * (1 - F(sv)))
    Y = 1j * w * area / (RHO * C * C) * (1 + (GAMMA - 1) * F(sv * np.sqrt(PR)))
    g, zc = np.sqrt(Z * Y) * length, np.sqrt(Z / Y)
    return np.array([[np.cosh(g), zc * np.sinh(g)], [np.sinh(g) / zc, np.cosh(g)]])


def piston_mass(f, a):
    """Radiation impedance of a hole in a wall, low-frequency form."""
    w = 2 * np.pi * f
    k = w / C
    area = np.pi * a * a
    return RHO * C / area * ((k * a) ** 2 / 2 + 1j * 8 * k * a / (3 * np.pi))


def mic_over_source(f, p_b, z_src):
    """Pressure in the mic's front volume over the incident pressure."""
    w = 2 * np.pi * f
    T = tube(f, *BOARD_HOLE) @ np.array([[1, piston_mass(f, MIC_PORT[0]).imag * 1j], [0, 1]]) @ tube(f, *MIC_PORT)
    zc = RHO * C * C / (1j * w * MIC_VOLUME)
    a, b, c_, d = T[0, 0], T[0, 1], T[1, 0], T[1, 1]
    z_in = (a * zc + b) / (c_ * zc + d)
    p1 = p_b * z_in / (z_in + z_src)
    return p1 / (a + b / zc)


def bare(f):
    """The board alone: the hole's mouth in free air (the board's own diffraction left out)."""
    return mic_over_source(f, 1.0, piston_mass(f, BOARD_HOLE[0]))
