#!/usr/bin/env python3
"""Design the A-weighting chain for dbfob (and B1's C-weighting) and write ../src/filters.h.

Signal path (firmware/src/dsp.c):
  PDM 1.5 MHz -> CIC order 4, R=64 -> 23,437.5 S/s
              -> 4 first-order high-pass sections: the A-weighting's real poles at
                 20.6 (x2), 107.7 and 737.9 Hz, each with its zero at DC (matched z)
              -> 1 biquad fitted to what is left: the 12,194 Hz pole pair (above Nyquist),
                 the CIC droop, and the matched-z error
Fixed point: samples at a 2^18 full scale; high-pass poles Q13 (dsp.c multiplies by 8192 - P,
which is small), the biquad Q12 so that y << 12 fits int32 up to |y| = 2^19. All coefficients
are compile-time constants (the V003 has no multiplier; GCC turns a multiply
by a constant into shifts and adds). The quantised response is checked here against the
IEC 61672 A curve; the C implementation is checked against this by test_dsp.py.
"""
import numpy as np, os, sys
from scipy.optimize import least_squares

FS_IN = 1_500_000
R, N = 64, 4
FS = FS_IN / R                          # 23,437.5 S/s
Q = 13
Q_BQ = 12                               # the biquad: one bit less, so y << Q_BQ fits int32 up to |y| = 2^19
HERE = os.path.dirname(os.path.abspath(__file__))


def a_weight_db(f):
    f = np.asarray(f, float)
    ra = (12194.0**2 * f**4) / ((f**2 + 20.6**2) * np.sqrt((f**2 + 107.7**2) * (f**2 + 737.9**2)) * (f**2 + 12194.0**2))
    return 20 * np.log10(ra) + 2.00


def c_weight_db(f):
    f = np.asarray(f, float)
    rc = (12194.0**2 * f**2) / ((f**2 + 20.6**2) * (f**2 + 12194.0**2))
    return 20 * np.log10(rc) + 0.06


def cic_db(f):
    x = np.pi * np.asarray(f, float) / FS_IN
    return 20 * N * np.log10(np.abs(np.sin(R * x) / (R * np.sin(x))))


def hp1_resp(p, f):
    z = np.exp(1j * 2 * np.pi * f / FS)
    return (1 - 1 / z) / (1 - p / z)


def biquad_resp(b, a, f):
    z1 = np.exp(-1j * 2 * np.pi * f / FS)
    return (b[0] + b[1] * z1 + b[2] * z1**2) / (1 + a[0] * z1 + a[1] * z1**2)


POLES_HZ = [20.6, 20.6, 107.7, 737.9]


def chain_db(p_list, b, a, f):
    h = np.ones_like(f, dtype=complex)
    for p in p_list: h *= hp1_resp(p, f)
    h *= biquad_resp(b, a, f)
    return 20 * np.log10(np.abs(h)) + cic_db(f)


def design(poles_hz=POLES_HZ, weight_db=a_weight_db):
    p = [np.exp(-2 * np.pi * fc / FS) for fc in poles_hz]
    pq = [round(x * 2**Q) / 2**Q for x in p]
    f = np.geomspace(50, 10000, 400)
    target = weight_db(f)
    base = chain_db(pq, [1, 0, 0], [0, 0], f)
    w = np.where(f <= 8000, 1.0, 0.3)          # fit hardest where club energy is

    def err(v):
        b, a = v[:3], v[3:]
        r = np.roots([1, a[0], a[1]])
        pen = np.maximum(np.abs(r) - 0.95, 0).sum() * 100      # keep the poles well inside
        return np.append(w * (base + 20 * np.log10(np.abs(biquad_resp(b, a, f))) - target), pen)
    v = least_squares(err, [1, 0.5, 0.1, -0.2, 0.05]).x
    b, a = v[:3], v[3:]
    bq = [round(x * 2**Q_BQ) / 2**Q_BQ for x in b]
    aq = [round(x * 2**Q_BQ) / 2**Q_BQ for x in a]
    return p, pq, bq, aq


# C-weighting (B1, DSP_CWEIGHT): the same first two sections (the 20.6 Hz pair), then its own
# correction biquad for the 12,194 Hz pair, the CIC droop and the matched-z error.
C_POLES_HZ = POLES_HZ[:2]


# Treble band for B1's hunter (DSP_CWEIGHT, dsp_weight_c = 2): hiss, leaks, clicks. The 20.6 Hz pair,
# then two biquads: a 4th-order Butterworth high-pass at T_HZ with the CIC droop taken out.
T_HZ = 4000.0


def t_weight_db(f):
    r = (T_HZ / np.asarray(f, float)) ** 8
    return -10 * np.log10(1 + r)


def design_treble():
    from scipy.signal import butter
    pq = [round(np.exp(-2 * np.pi * fc / FS) * 2**Q) / 2**Q for fc in C_POLES_HZ]
    f = np.geomspace(800, 10500, 400)
    w = np.where(f < 2500, 0.1, 1.0)            # the stop band only has to be low
    sos = butter(4, T_HZ, 'high', fs=FS, output='sos')
    def total(b1, a1, b2, a2):
        return chain_db(pq, b1, a1, f) + 20 * np.log10(np.abs(biquad_resp(b2, a2, f)))
    def err(v):
        b1, a1, b2, a2 = v[0:3], v[3:5], v[5:8], v[8:10]
        pen = sum(np.maximum(np.abs(np.roots([1, *a])) - 0.9, 0).sum() for a in (a1, a2)) * 100
        dc = [10 * (b1.sum()), 10 * (b2.sum())]  # both biquads near zero at DC
        return np.concatenate([w * (total(b1, a1, b2, a2) - t_weight_db(f)), [pen], dc])
    v0 = np.concatenate([sos[0][:3], sos[0][4:], sos[1][:3], sos[1][4:]])
    g = np.sqrt(abs(sos[0][0]))                 # scipy puts the whole gain in the first section
    v0[0:3] = np.array([1, -2, 1]) * g; v0[5:8] = np.array([1, -2, 1]) * g
    v = least_squares(err, v0, x_scale=0.1, max_nfev=2000).x
    v[0:3] /= 4; v[5:8] *= 4                    # the first section's gain was 3 near Nyquist: it wrapped at -3 dBFS
    q = [round(x * 2**Q_BQ) for x in v]
    r = [x / 2**Q_BQ for x in q]
    ff = np.array([500, 1000, 2000, 3000, 4000, 5000, 6300, 8000, 10000], float)
    got = chain_db(pq, r[0:3], r[3:5], ff) + 20 * np.log10(np.abs(biquad_resp(r[5:8], r[8:10], ff)))
    print(' f/Hz    T(f)   chain')
    for fi, a, b in zip(ff, t_weight_db(ff), got): print(f'{fi:7.1f} {a:7.2f} {b:7.2f}')
    f1 = np.geomspace(100, FS / 2, 500)
    top = (20 * np.log10(np.abs(biquad_resp(r[0:3], r[3:5], f1))) + cic_db(f1)).max()
    print(f'first section, CIC included: at most {top:+.1f} dB')
    assert top < 3                              # its output stays under 2^19 with a full-scale tone
    worst = max(abs(a - b) for fi, a, b in zip(ff, t_weight_db(ff), got) if fi >= 3000)
    print(f'worst |error| 3 - 10 kHz: {worst:.2f} dB')
    return q, worst


def report(name, weight_db, pq, bq, aq):
    f = np.array([20, 31.5, 50, 63, 100, 125, 250, 500, 1000, 2000, 4000, 6300, 8000, 10000], float)
    got = chain_db(pq, bq, aq, f)
    print(f" f/Hz    {name}(f)   chain   error")
    worst = 0
    for fi, g, t in zip(f, got, weight_db(f)):
        print(f"{fi:7.1f} {t:7.2f} {g:7.2f} {g - t:+6.2f}")
        if 50 <= fi <= 8000: worst = max(worst, abs(g - t))
    print(f"worst |error| 50 Hz - 8 kHz: {worst:.2f} dB")
    return worst


def main():
    p, pq, bq, aq = design()
    print(f"fs = {FS} S/s   Q{Q}")
    worst = report('A', a_weight_db, pq, bq, aq)
    _, cpq, cbq, caq = design(C_POLES_HZ, c_weight_db)
    assert cpq == pq[:2]
    worst_c = report('C', c_weight_db, cpq, cbq, caq)
    tq, worst_t = design_treble()
    ints = lambda xs, q=Q: [int(round(x * 2**q)) for x in xs]
    hdr = os.path.join(HERE, '..', 'src', 'filters.h')
    with open(hdr, 'w') as fh:
        fh.write(f"""// Generated by firmware/tools/design_filters.py - do not edit.
// A-weighting after CIC-{N}/R={R} at fs = {FS} S/s, high-pass poles Q{Q}, biquad Q{Q_BQ}.
// Worst deviation from IEC 61672 A, 50 Hz - 8 kHz, after quantisation: {worst:.2f} dB.
#pragma once
#define FILT_Q {Q}
#define FS_OUT_X2 {int(FS * 2)}   // 2 x output sample rate (46875)
// first-order high-pass poles (A-weighting real poles {POLES_HZ} Hz), Q{Q}
#define HP_P0 {ints(pq)[0]}
#define HP_P1 {ints(pq)[1]}
#define HP_P2 {ints(pq)[2]}
#define HP_P3 {ints(pq)[3]}
// correction biquad: y = (B0 x + B1 x1 + B2 x2 - A1 y1 - A2 y2) >> BQ_Q
#define BQ_Q {Q_BQ}
#define BQ_B0 {ints(bq, Q_BQ)[0]}
#define BQ_B1 {ints(bq, Q_BQ)[1]}
#define BQ_B2 {ints(bq, Q_BQ)[2]}
#define BQ_A1 {ints(aq, Q_BQ)[0]}
#define BQ_A2 {ints(aq, Q_BQ)[1]}
// C-weighting (DSP_CWEIGHT, B1): HP_P0 and HP_P1 only, then this biquad, also Q{Q_BQ}.
// Worst deviation from IEC 61672 C, 50 Hz - 8 kHz, after quantisation: {worst_c:.2f} dB.
#define CBQ_B0 {ints(cbq, Q_BQ)[0]}
#define CBQ_B1 {ints(cbq, Q_BQ)[1]}
#define CBQ_B2 {ints(cbq, Q_BQ)[2]}
#define CBQ_A1 {ints(caq, Q_BQ)[0]}
#define CBQ_A2 {ints(caq, Q_BQ)[1]}
// Treble band for the hunter (DSP_CWEIGHT, B1): HP_P0 and HP_P1, then these two biquads, Q{Q_BQ}:
// 4th-order high-pass at {T_HZ:.0f} Hz, within {worst_t:.2f} dB of it from 3 to 10 kHz.
""" + ''.join(f'#define T{1 + k // 5}_{("B0", "B1", "B2", "A1", "A2")[k % 5]} {c}\n' for k, c in enumerate(tq)))
    print('wrote', os.path.normpath(hdr))
    write_cic_tables()
    return max(worst, worst_c, worst_t)


def write_cic_tables():
    """Byte-step tables for the order-4 CIC in dsp.c: Wk[b] = sum over set bits j (x0 = MSB, first
    in time) of C(8 - j + k - 2, k - 1). const, so they live in flash, not in the V003's 2 KB RAM."""
    w = {1: [], 2: [], 3: [], 4: []}
    for b in range(256):
        acc = {1: 0, 2: 0, 3: 0, 4: 0}
        for j in range(8):
            if b & (0x80 >> j):
                n = 8 - j
                acc[1] += 1; acc[2] += n; acc[3] += n * (n + 1) // 2; acc[4] += n * (n + 1) * (n + 2) // 6
        for k in w: w[k].append(acc[k])
    rows = lambda xs: ',\n\t'.join(', '.join(str(v) for v in xs[i:i + 16]) for i in range(0, 256, 16))
    hdr = os.path.join(HERE, '..', 'src', 'cic_tables.h')
    with open(hdr, 'w') as fh:
        fh.write('// Generated by firmware/tools/design_filters.py - do not edit.\n'
                 '// Order-4 CIC byte-step tables, see dsp.c.\n#pragma once\n#include <stdint.h>\n')
        for k, t in (('1', 'uint8_t'), ('2', 'uint8_t'), ('3', 'uint8_t'), ('4', 'uint16_t')):
            fh.write(f'static const {t} W{k}[256] = {{\n\t{rows(w[int(k)])}\n}};\n')
    sq = [i * i for i in range(511)]
    with open(hdr, 'a') as fh:
        fh.write('// Squares 0..510 for the table multiply in dsp.c (the V003 has no multiplier).\n'
                 f'static const uint32_t SQ[511] = {{\n\t{",\n\t".join(", ".join(str(v) for v in sq[i:i + 12]) for i in range(0, 511, 12))}\n}};\n')
    # Two-stage form (DSP_CIC_2STAGE): H64(z) = H8(z) H8(z^8), exactly. Stage 1 is the order-4 R = 8
    # CIC over the bits as a 29-tap FIR, evaluated once per byte from the last four bytes:
    # Ck[b] = sum over set bits j of byte b at age k bytes (x0 = MSB, first in time) of h8[8k + 7 - j].
    h8 = np.ones(1, dtype=np.int64)
    for _ in range(4): h8 = np.convolve(h8, np.ones(8, dtype=np.int64))
    h8 = list(h8) + [0] * (32 - len(h8))
    c = {k: [sum(h8[8 * k + 7 - j] for j in range(8) if b & (0x80 >> j)) for b in range(256)] for k in range(4)}
    with open(hdr, 'a') as fh:
        fh.write('// Stage-1 tables of the two-stage CIC (DSP_CIC_2STAGE), see dsp.c.\n')
        for k in range(4):
            fh.write(f'static const uint16_t C{k}[256] = {{\n\t{rows(c[k])}\n}};\n')
    print('wrote', os.path.normpath(hdr))


if __name__ == '__main__':
    sys.exit(0 if main() < 1.0 else 1)
