#!/usr/bin/env python3
"""The key-rattle filter as the firmware runs it, scored by dose on recordings through the fob.

    python3 tools/rattle_fw.py DIR [--thr 12] [--step 0.1] [--fp 0.1] [--header ../src/rattle_coef.h]

Same recordings and scoring as tools/rattle.py, but the filter is the one the B1 firmware can
afford at 12 MHz next to the DSP (which takes 61 % of it):
  - per frame of 64 samples (2.7 ms) only the A-weighted energy, which the DSP sums anyway;
  - the reference is a median tracker: it starts at the first frame's level, and each frame outside
    an event moves it --step dB towards the frame's level (a running median without sorting);
  - an event starts at a frame --thr dB over the reference and lasts while its frames stay 3 dB
    over it (the reference held meanwhile), at most MAX_EV frames;
  - once per event, at its start, the band shares of a 512-sample window (one frame before the
    onset and seven after) through six 2nd-order sections run from rest, computed by the
    firmware's own C code (feats), and a linear discriminant on them: rattle or not. A rattle event's
    frames get the reference's energy. Events last at most MAX_EV frames, then the next is judged
    anew, so one call cannot let a whole burst of knocks through.
The discriminant is trained on the events of the first half of each take and scored on the
second half. --header writes its weights and the filters' coefficients for ../src/rattle.c.
"""
import argparse, glob, os, sys
import numpy as np
from scipy.signal import butter, lfilter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rattle as R

F = R.F
FS = R.FS
WIN = 512
PRE = 1                     # frames of the window before the onset
MAX_EV = 16                 # frames: 44 ms, then a new event is judged
NB = len(R.BANDS)


def band_sos():
    out = []
    for lo, hi in R.BANDS:
        if lo is None:
            sos = butter(2, hi, 'lowpass', fs=FS, output='sos')
        elif hi is None:
            sos = butter(2, lo, 'highpass', fs=FS, output='sos')
        else:
            sos = butter(1, [lo, hi], 'bandpass', fs=FS, output='sos')
        out.append(sos[0])
    return out


SOS = band_sos()
Q = 14
SOS_Q = [np.round(np.r_[s_[:3], s_[4:]] * (1 << Q)).astype(int) for s_ in SOS]   # b0 b1 b2 a1 a2


_lib = None


def _clib():
    """rattle.c and dsp.c built for the host: the band shares come from the firmware's own code."""
    global _lib
    if _lib is None:
        import ctypes, subprocess, tempfile
        src = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src')
        so = os.path.join(tempfile.mkdtemp(), 'librattle.so')
        subprocess.run(['gcc', '-O2', '-shared', '-fPIC', '-DDSP_RATTLE', '-I', src, os.path.join(src, 'rattle.c'),
                        os.path.join(src, 'dsp.c'), '-o', so], check=True)
        _lib = ctypes.CDLL(so)
        P = ctypes.POINTER
        _lib.rattle_judge.argtypes = [P(ctypes.c_int32), P(ctypes.c_int32), P(ctypes.c_int32)]
    return _lib


def feats(win):
    """Band shares (dB) exactly as the firmware computes them (rattle_judge in ../src/rattle.c):
    x (2^18 full scale is the float 1.0) scaled to the window's peak as int16, each band's section
    in Q14 from rest. Through the C code, not a float copy, so the two cannot part ways."""
    import ctypes
    lib = _clib()
    xs = np.round(np.asarray(win) * (1 << 18)).astype(np.int32)
    sh = (ctypes.c_int32 * NB)()
    lib.rattle_judge(xs.ctypes.data_as(ctypes.POINTER(ctypes.c_int32)), sh, None)
    return np.array(sh[:], float) / 256


def run(x, EA, thr, step, model=None):
    """Events (start, length, features) and the filtered frame energies."""
    LA = R.db(EA)
    n = len(EA)
    ref = LA[0]
    out = EA.copy()
    events = []
    k = 1
    while k < n:
        if k >= 8 and LA[k] > ref + thr and (k - PRE) * F + WIN <= len(x):
            f = feats(x[(k - PRE) * F:(k - PRE) * F + WIN])
            j = k
            while j < n and j - k < MAX_EV and LA[j] > ref + 3:
                j += 1
            rattle = model is not None and f @ model[0] > model[1]
            if rattle:
                out[k:j] = 10 ** (ref / 10)
            events.append((k, j - k, f, rattle))
            k = j
            continue
        ref += step if LA[k] > ref else -step
        k += 1
    return events, out


def leq(e):
    return R.db(2 * e.mean()) + R.CAL


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('dir')
    ap.add_argument('--thr', type=float, default=12)
    ap.add_argument('--step', type=float, default=0.1)
    ap.add_argument('--fp', type=float, default=0.1, help='share of real training events let through as rattle')
    ap.add_argument('--header')
    a = ap.parse_args()

    raw = {}
    for p in sorted(glob.glob(os.path.join(a.dir, 't*-*.bin'))):
        kind = os.path.basename(p)[:-4].split('-', 1)[1]
        if kind in R.KEYS + R.REAL + ('quiet',):
            raw[kind] = R.load(p)

    def prep(x):
        return x, R.frames_energy(R.a_weight(x))

    def halves(x):
        h = len(x) // F // 2 * F
        return x[:h], x[h:]

    def train(skip=()):
        X, y = [], []
        for kind, x in raw.items():
            if kind in skip or kind == 'quiet':
                continue
            ev, _ = run(*prep(halves(x)[0]), a.thr, a.step)
            X += [e[2] for e in ev]
            y += [kind in R.KEYS] * len(ev)
        X, y = np.array(X), np.array(y, int)
        m0, m1 = X[y == 0].mean(0), X[y == 1].mean(0)
        S = np.cov(X[y == 0].T) + np.cov(X[y == 1].T) + 1e-3 * np.eye(NB)
        w = np.linalg.solve(S, m1 - m0)
        return (w, np.quantile(X[y == 0] @ w, 1 - a.fp)), X, y

    model, X, y = train()
    tp = (X[y == 1] @ model[0] > model[1]).mean()
    print(f'trained on first halves: {int(y.sum())} rattle events ({tp:.0%} caught), {int((1 - y).sum())} real '
          f'({a.fp:.0%} let through); thr {a.thr} dB, step {a.step} dB/frame')

    print('\nreal sound alone (second halves): LAeq raw -> filtered, events called rattle')
    for kind in R.REAL:
        if kind not in raw:
            continue
        x, EA = prep(halves(raw[kind])[1])
        ev, out = run(x, EA, a.thr, a.step, model)
        m2, _, _ = train(skip=(kind,))
        ev2, out2 = run(x, EA, a.thr, a.step, m2)
        r, f, f2 = leq(EA), leq(out), leq(out2)
        nr, nr2 = sum(e[3] for e in ev), sum(e[3] for e in ev2)
        print(f'  {kind:8s} {r:6.1f} -> {f:6.1f} dBA ({f - r:+5.1f}, {nr}/{len(ev)})   '
              f'unseen: {f2:6.1f} ({f2 - r:+5.1f}, {nr2}/{len(ev2)})')

    print('\nkeys on the case mixed into a background (second halves)')
    for bg in ('quiet', 'music'):
        if bg not in raw:
            continue
        for keys in R.KEYS:
            if keys not in raw:
                continue
            for gain_db in (-20, -30) if bg == 'music' else (0,):
                xb, xk = raw[bg], raw[keys]
                n = min(len(xb), len(xk))
                g = 10 ** (gain_db / 20)
                b2 = halves(xb[:n] * g)[1]
                m2 = halves(xb[:n] * g + xk[:n])[1]
                true = leq(prep(b2)[1])
                x, EA = prep(m2)
                ev, out = run(x, EA, a.thr, a.step, model)
                r, f = leq(EA), leq(out)
                name = f'{bg}{gain_db:+d} dB' if gain_db else bg
                print(f'  {keys:6s} + {name:13s} bg {true:6.1f}  raw {r:6.1f} ({r - true:+5.1f})  '
                      f'filtered {f:6.1f} ({f - true:+5.1f})  events {sum(e[3] for e in ev)}/{len(ev)}')

    if a.header:
        write_header(a.header, model, a)


def write_header(path, model, a):
    w, c = model
    lines = ['// Generated by tools/rattle_fw.py from the 2026-12-15 recordings: do not edit.',
             f'// thr {a.thr} dB, step {a.step} dB/frame, {a.fp:.0%} of real training events let through.',
             '#pragma once', '',
             f'#define RATTLE_NB      {NB}',
             f'#define RATTLE_WIN     {WIN}',
             f'#define RATTLE_PRE     {PRE}',
             f'#define RATTLE_MAX_EV  {MAX_EV}',
             f'#define RATTLE_THR_Q8  {round(a.thr * 256)}',
             f'#define RATTLE_STEP_Q8 {round(a.step * 256)}',
             f'#define RATTLE_SOS_Q   {Q}',
             '// per band: b0 b1 b2 a1 a2, Q14 (a0 = 1)',
             'static const int32_t rattle_sos[RATTLE_NB][5] = {']
    for q in SOS_Q:
        lines.append('\t{ ' + ', '.join(str(int(v)) for v in q) + ' },')
    lines += ['};',
              '// discriminant on the band shares in dB Q8: rattle if sum(w * share) > c (w Q8, c Q16)',
              'static const int32_t rattle_w[RATTLE_NB] = { ' + ', '.join(str(round(v * 256)) for v in w) + ' };',
              f'#define RATTLE_C_Q16 {round(c * 65536)}', '']
    open(path, 'w').write('\n'.join(lines))
    print('wrote', path)


if __name__ == '__main__':
    main()
