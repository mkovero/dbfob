#!/usr/bin/env python3
"""Spectrum of the B1 mic's raw bits up to 100 kHz: is there anything above hearing to see?

    cd firmware/b1 && make flash ULTRA=1 PRINTF=debug && make monitor | tee ultra.log
    python3 ../tools/ultra_spectrum.py ultra.log --note 1=quiet 2=charger --svg ultra.svg

Each set (power-on, then every double click) holds four captures. Since 2026-12-10: 4.5 MHz (core
at 72 MHz) twice with the LEDs off, 4.5 MHz with all four LEDs at half duty (PWM at 72 kHz), and
3 MHz. Before that: 3 MHz twice, 3 MHz with the LEDs (PWM at 24 kHz), and 1.5 MHz. For
each capture: the level per band in dB relative to full scale, and the same plus the meter's
calibration (CAL_DB) as a rough dB SPL, unweighted. The mic is specified to 20 kHz only, so above
that the numbers are relative: what matters is a source standing above the quiet set's floor.
"""
import argparse, collections, math, re, sys
import numpy as np

CAL_DB = 131.0                     # CAL_DB_Q8 in firmware/b1: 0 dBFS (full-scale sine) = 131 dB SPL
NPERSEG = 8192
BANDS = [(1e3, 18e3), (18e3, 25e3), (25e3, 35e3), (35e3, 45e3), (45e3, 55e3), (55e3, 65e3), (65e3, 80e3),
         (80e3, 100e3)]


def captures(path):
    rx = re.compile(r'ultra set=(\d+) k=(\d+) clk=(\d+) leds=(\d) i=(\d+) ([0-9a-f]+)')
    acc = collections.defaultdict(dict)
    clk, leds = {}, {}
    for line in open(path, errors='replace'):
        m = rx.search(line)
        if m:
            key = int(m.group(1)), int(m.group(2))
            clk[key] = int(m.group(3))
            leds[key] = m.group(4) == '1'
            acc[key][int(m.group(5))] = bytes.fromhex(m.group(6))
    out = {}
    for key, parts in sorted(acc.items()):
        offs = sorted(parts)
        if offs[0] != 0 or any(b - a != 64 for a, b in zip(offs, offs[1:])):
            print(f'set {key[0]} capture {key[1]}: lines missing, skipped', file=sys.stderr)
            continue
        raw = np.frombuffer(b''.join(parts[i] for i in offs), np.uint8)
        bits = np.unpackbits(raw).astype(float) * 2 - 1     # MSB first in time
        out[key] = clk[key], leds[key], bits - bits.mean()
    return out


def psd(fs, x):
    """One-sided power spectral density (Welch, Hann), in full-scale units: a sine of amplitude 1
    (the PDM's full scale) integrates to 0.5."""
    w = np.hanning(NPERSEG)
    step = NPERSEG // 2
    segs = [x[i:i + NPERSEG] for i in range(0, len(x) - NPERSEG + 1, step)]
    p = np.mean([np.abs(np.fft.rfft(s * w)) ** 2 for s in segs], axis=0)
    p /= fs * np.sum(w ** 2)
    p[1:-1] *= 2
    return np.fft.rfftfreq(NPERSEG, 1 / fs), p


def band_db(f, p, lo, hi):
    m = (f >= lo) & (f < hi)
    e = np.sum(p[m]) * (f[1] - f[0])
    return 10 * math.log10(e / 0.5) if e > 0 else -999


def peaks(f, p, lo=18e3, hi=100e3, n=4):
    """Narrow lines above the local median floor (tones from devices or from the board itself)."""
    m = np.where((f >= lo) & (f < hi))[0]
    out = []
    for i in m[np.argsort(p[m])[::-1]]:
        if any(abs(i - j) < 4 for j, _ in out):
            continue
        floor = np.median(p[max(0, i - 40):i + 40])
        if p[i] > 10 * floor:
            out.append((i, 10 * math.log10(p[i] / floor)))
        if len(out) == n:
            break
    return [(f[i], d) for i, d in out]


def svg(path, curves, notes):
    W, H, L, B = 760, 420, 60, 40
    fmax, dbmin, dbmax = 100e3, -150, -60
    X = lambda fr: L + (W - L - 20) * fr / fmax
    Y = lambda db: 20 + (H - B - 20) * (dbmax - db) / (dbmax - dbmin)
    col = ['#1f6feb', '#d1242f', '#1a7f37', '#9a6700', '#8250df', '#57606a']
    o = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" font-family="sans-serif" font-size="11">',
         '<rect width="100%" height="100%" fill="white"/>']
    for fr in range(0, 100001, 10000):
        o.append(f'<line x1="{X(fr):.0f}" y1="20" x2="{X(fr):.0f}" y2="{H - B}" stroke="#ddd"/>'
                 f'<text x="{X(fr):.0f}" y="{H - B + 14}" text-anchor="middle">{fr // 1000}</text>')
    for db in range(dbmin, dbmax + 1, 10):
        o.append(f'<line x1="{L}" y1="{Y(db):.0f}" x2="{W - 20}" y2="{Y(db):.0f}" stroke="#ddd"/>'
                 f'<text x="{L - 4}" y="{Y(db) + 4:.0f}" text-anchor="end">{db}</text>')
    o.append(f'<text x="{(L + W) / 2:.0f}" y="{H - 6}" text-anchor="middle">kHz</text>'
             f'<text x="14" y="{H / 2:.0f}" transform="rotate(-90 14 {H / 2:.0f})" text-anchor="middle">dBFS/Hz</text>')
    for n, (label, f, p) in enumerate(curves):
        k = 8                                            # smooth over 8 bins for a readable line
        ps = np.convolve(p, np.ones(k) / k, mode='same')
        pts = ' '.join(f'{X(fr):.1f},{Y(max(dbmin, 10 * math.log10(v + 1e-30))):.1f}'
                       for fr, v in zip(f[1:], ps[1:]) if fr <= fmax)
        c = col[n % len(col)]
        o.append(f'<polyline fill="none" stroke="{c}" stroke-width="1" points="{pts}"/>'
                 f'<text x="{W - 24}" y="{34 + 14 * n}" text-anchor="end" fill="{c}">{label}</text>')
    o.append('</svg>')
    open(path, 'w').write('\n'.join(o))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('log')
    ap.add_argument('--note', nargs='*', default=[], help='set=label, e.g. 1=quiet 2=charger')
    ap.add_argument('--svg', help='draw the 3 MHz LEDs-off spectrum of each set')
    a = ap.parse_args()
    notes = dict(n.split('=', 1) for n in a.note)
    caps = captures(a.log)
    if not caps:
        sys.exit('no ultra lines in ' + a.log)
    head = ''.join(f'{lo / 1e3:>4.0f}-{hi / 1e3:<3.0f}k' for lo, hi in BANDS)
    print(f'band levels, dBFS (add {CAL_DB:.0f} for a rough dB SPL; above 20 kHz uncalibrated)')
    print(f'{"set":>4} {"capture":<15}{head}  lines above 18 kHz (kHz, dB over local floor)')
    curves = []
    for (s, k), (fs, lit, x) in caps.items():
        f, p = psd(fs, x)
        lv = ''.join(f'{band_db(f, p, lo, hi) if hi <= fs / 2 else float("nan"):9.1f}' for lo, hi in BANDS)
        pk = ', '.join(f'{fr / 1e3:.1f} +{d:.0f}' for fr, d in peaks(f, p, hi=min(100e3, fs / 2)))
        what = f'{fs / 1e6:g} MHz' + (' LEDs on' if lit else '')
        print(f'{s:>4} {what:<15}{lv}  {pk}')
        if k == 0:
            curves.append((f'set {s} {fs / 1e6:g} MHz {notes.get(str(s), "")}'.strip(), f, p))
    if a.svg:
        svg(a.svg, curves, notes)
        print('wrote', a.svg)


if __name__ == '__main__':
    main()
