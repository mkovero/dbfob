#!/usr/bin/env python3
"""Key-rattle filter on raw recordings through the fob (make PCM=1, tools/pcm_cap.py), scored by dose.

    python3 tools/rattle.py DIR [--thr 12] [--hold 8] [--fp 0.03]

DIR holds the captures (*.bin) of one session, named tN-<kind>.bin. Kinds used:
  keys on the case (should go):  knocks, shake
  real sound (must stay):        music, claps, cutlery, glass, keysair
  background for the mixes:      quiet, music

Why it can work: keys knocking on the case put their energy at 0.3-5 kHz (the case and board ring,
peak at 3-5 kHz), the same keys in the air above 5 kHz (2026-12-15 takes, firmware/README.md).

The filter, per frame of 64 samples (2.7 ms), on the A-weighted signal:
  - reference: the median level of the last second's frames that were not rattle;
  - band shares: energy in six bands (2nd-order Butterworth sections, as the firmware could run
    them), over the last 4 frames, each as dB of their sum;
  - a frame is rattle if it is --thr dB over the reference and a linear discriminant (LDA) on the
    band shares says keys; it and up to --hold frames after it (the ring) that are still 3 dB over
    the reference get the reference's energy instead of their own. The discriminant's threshold
    lets a share --fp of the real training frames through as rattle.
The discriminant is trained on the first half of each take and scored on the second half, so no
frame is both. Scores are LAeq over the half take (dB, 0 dBFS = 131 dB SPL as the firmware):
  - real sound alone: filtered minus raw (0 is right, negative = real sound removed);
  - keys mixed into a background (sample sums of the recordings, the keys as recorded): the
    excess over the background alone, raw and filtered, and how much of it the filter removed.
"""
import argparse, glob, os, sys
import numpy as np
from scipy.signal import bilinear, butter, lfilter, sosfilt

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pcm

FS = pcm.FS
F = 64
CAL = 131.0
BANDS = [(None, 700), (700, 1500), (1500, 3000), (3000, 5000), (5000, 8000), (8000, None)]
KEYS = ('knocks', 'shake')
REAL = ('music', 'claps', 'cutlery', 'glass', 'keysair')


def a_weight(x):
    # IEC 61672 A-weighting, analog prototype through the bilinear transform: off by a few dB near
    # Nyquist (11.7 kHz), which matters little to a relative score
    f1, f2, f3, f4 = 20.598997, 107.65265, 737.86223, 12194.217
    num = [(2 * np.pi * f4) ** 2 * 10 ** (1.9997 / 20), 0, 0, 0, 0]
    den = np.polymul([1, 4 * np.pi * f4, (2 * np.pi * f4) ** 2], [1, 4 * np.pi * f1, (2 * np.pi * f1) ** 2])
    den = np.polymul(np.polymul(den, [1, 2 * np.pi * f3]), [1, 2 * np.pi * f2])
    b, a = bilinear(num, den, FS)
    return lfilter(b, a, x)


def load(path):
    x, gaps, _, _ = pcm.parse(open(path, 'rb').read(), 3)
    return np.asarray(x, float)


def frames_energy(x):
    n = len(x) // F
    return np.mean(x[:n * F].reshape(n, F) ** 2, 1)


def db(e):
    return 10 * np.log10(e + 1e-30)


def band_feats(x):
    """Per frame: band shares (dB) over the last 4 frames."""
    es = []
    for lo, hi in BANDS:
        if lo is None:
            sos = butter(2, hi, 'lowpass', fs=FS, output='sos')
        elif hi is None:
            sos = butter(2, lo, 'highpass', fs=FS, output='sos')
        else:
            sos = butter(1, [lo, hi], 'bandpass', fs=FS, output='sos')
        e = frames_energy(sosfilt(sos, x))
        es.append(np.convolve(e, np.ones(4), 'full')[:len(e)])
    es = np.array(es).T
    return db(es) - db(es.sum(1, keepdims=True))


def reference(LA, w=int(FS / F)):
    ref = np.empty_like(LA)
    for k in range(len(LA)):
        ref[k] = np.median(LA[max(0, k - w):k]) if k >= 8 else LA[k]
    return ref


class Take:
    def __init__(self, x):
        self.x = x
        self.EA = frames_energy(a_weight(x))
        self.LA = db(self.EA)
        self.ref = reference(self.LA)
        self.B = band_feats(x)

    def half(self, which):
        n = len(self.LA) // 2
        return slice(0, n) if which == 0 else slice(n, len(self.LA))


FP = 0.03


def lda_fit(X, y):
    """The discriminant, its threshold set so that a share FP of the real training frames pass."""
    m0, m1 = X[y == 0].mean(0), X[y == 1].mean(0)
    S = np.cov(X[y == 0].T) + np.cov(X[y == 1].T) + 1e-3 * np.eye(X.shape[1])
    w = np.linalg.solve(S, m1 - m0)
    return w, np.quantile(X[y == 0] @ w, 1 - FP)


def training_frames(takes, thr, half=0, skip=()):
    X, y = [], []
    for kind, t in takes.items():
        if kind in skip or (kind not in KEYS and kind not in REAL):
            continue
        s = t.half(half)
        sel = t.LA[s] > t.ref[s] + thr
        X.append(t.B[s][sel])
        y.append(np.full(sel.sum(), kind in KEYS, int))
    return np.vstack(X), np.concatenate(y)


def apply(t, s, model, thr, hold):
    """LAeq raw and filtered over frames s, plus the share of frames replaced.

    The reference is the median level of the last second's frames that were not rattle, so a
    continuous shake does not become its own reference."""
    w, c = model
    EA, LA, B = t.EA[s], t.LA[s], t.B[s]
    score = B @ w
    W = int(FS / F)
    clean = list(LA[:8])
    out = EA.copy()
    h = 0
    for k in range(len(EA)):
        ref = np.median(clean[-W:])
        if LA[k] > ref + thr and score[k] > c:
            h = hold + 1
        if h and LA[k] > ref + 3:
            out[k] = 10 ** (ref / 10)
        else:
            clean.append(LA[k])
        h = max(h - 1, 0)
    leq = lambda e: db(2 * e.mean()) + CAL           # vs a full-scale sine's mean square of 0.5
    return leq(EA), leq(out), (out < EA).mean()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('dir')
    ap.add_argument('--thr', type=float, default=12)
    ap.add_argument('--hold', type=int, default=8)
    ap.add_argument('--fp', type=float, default=0.03, help='share of real training frames let through as rattle')
    a = ap.parse_args()
    global FP
    FP = a.fp

    raw = {}
    for p in sorted(glob.glob(os.path.join(a.dir, 't*-*.bin'))):
        kind = os.path.basename(p)[:-4].split('-', 1)[1]
        if kind in KEYS + REAL + ('quiet',):
            raw[kind] = load(p)
    takes = {k: Take(x) for k, x in raw.items()}
    X, y = training_frames(takes, a.thr)
    model = lda_fit(X, y)
    tp = (X[y == 1] @ model[0] > model[1]).mean()
    print(f'trained on first halves: {int(y.sum())} rattle frames ({tp:.0%} caught), {int((1 - y).sum())} real '
          f'({a.fp:.0%} let through); thr {a.thr} dB, hold {a.hold} frames ({a.hold * F / FS * 1000:.0f} ms)')

    print('\nreal sound alone (second halves): LAeq raw -> filtered, frames replaced')
    for kind in REAL:
        if kind not in takes:
            continue
        t = takes[kind]
        r, f, share = apply(t, t.half(1), model, a.thr, a.hold)
        # the same with this kind left out of training: a sound the filter has never seen
        m2 = lda_fit(*training_frames(takes, a.thr, skip=(kind,)))
        _, f2, share2 = apply(t, t.half(1), m2, a.thr, a.hold)
        print(f'  {kind:8s} {r:6.1f} -> {f:6.1f} dBA ({f - r:+5.1f}, {share:4.1%})   '
              f'unseen: {f2:6.1f} ({f2 - r:+5.1f}, {share2:4.1%})')

    print('\nkeys on the case mixed into a background (second halves): LAeq over the background alone')
    for bg in ('quiet', 'music'):
        if bg not in raw:
            continue
        for keys in KEYS:
            if keys not in raw:
                continue
            for gain_db in (-20, -30) if bg == 'music' else (0,):
                xb, xk = raw[bg], raw[keys]
                n = min(len(xb), len(xk))
                g = 10 ** (gain_db / 20)
                tb, tm = Take(xb[:n] * g), Take(xb[:n] * g + xk[:n])
                s = tm.half(1)
                true, _, _ = apply(tb, s, model, a.thr, a.hold)
                r, f, share = apply(tm, s, model, a.thr, a.hold)
                ex_r, ex_f = r - true, f - true
                # share of the keys' excess energy removed
                e_t, e_r, e_f = 10 ** (true / 10), 10 ** (r / 10), 10 ** (f / 10)
                removed = (e_r - e_f) / (e_r - e_t) if e_r > e_t else float('nan')
                name = f'{bg}{gain_db:+d} dB' if gain_db else bg
                print(f'  {keys:6s} + {name:13s} bg {true:6.1f}  raw {r:6.1f} ({ex_r:+5.1f})  '
                      f'filtered {f:6.1f} ({ex_f:+5.1f})  excess removed {removed:5.0%}  frames {share:4.1%}')


if __name__ == '__main__':
    main()
