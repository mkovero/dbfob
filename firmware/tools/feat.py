#!/usr/bin/env python3
"""Feature frames from the B1 fob (make flash FEAT=1 PRINTF=debug in b1/), for tuning a key-rattle filter.

    python3 tools/feat.py keys.log [--svg out.svg] [--thr 12] [--hf 6] [--hold 11]

The log holds one or more captures ("feat start" .. "feat end"), each 30 s of frames of 64 samples
(2.7 ms): the A-weighted, the first-difference (high frequencies) and the unweighted mean square,
each as (dBFS + 120) * 2, and the count of clipped samples. For every capture this prints the level
as the dosimeter would log it (LAeq over the capture), the same with the rattle filter, and how much
of the time the filter replaced.

The filter (a prototype, to port to the firmware once it separates keys from music):
  - reference: the running median of the frame level over the last second, and of the frame's
    high-frequency share (first-difference level minus A-weighted level);
  - a frame is rattle if its level is --thr dB over the reference AND its high-frequency share is
    --hf dB over its reference, or if it clipped;
  - a rattle frame and the --hold frames after it (the metal's ring) get the reference level
    instead of their own, so the period keeps its length.
--svg draws each capture: level (black), high-frequency share (grey), replaced frames (red).
"""
import bisect, math, sys

FRAME = 64
FS = 23437.5


def parse(path):
    caps, cur = [], None
    for line in open(path, errors='replace'):
        line = line.strip()
        if line.startswith('feat start'):
            kv = dict(t.split('=') for t in line.split()[2:])
            cur = {'cal': int(kv['cal_q8']) / 256, 'frames': []}
        elif line.startswith('F ') and cur is not None:
            h = line[2:]
            for k in range(0, len(h) - 7, 8):
                cur['frames'].append(tuple(int(h[k + j:k + j + 2], 16) for j in range(0, 8, 2)))
        elif line.startswith('feat end') and cur is not None:
            kv = dict(t.split('=') for t in line.split()[2:])
            cur['drop'] = int(kv['drop'])
            caps.append(cur)
            cur = None
    return caps


def db(q):
    return None if q == 0 else q / 2 - 120


def leq(levels):
    v = [10 ** (l / 10) for l in levels if l is not None]
    return 10 * math.log10(sum(v) / len(v)) if v else None


class RunMedian:
    def __init__(self, n):
        self.n, self.q, self.s = n, [], []

    def add(self, v):
        self.q.append(v)
        bisect.insort(self.s, v)
        if len(self.q) > self.n:
            self.s.pop(bisect.bisect_left(self.s, self.q.pop(0)))

    def get(self):
        return self.s[len(self.s) // 2] if self.s else None


def rattle(frames, cal, thr=12.0, hf=6.0, hold=11, ref_s=1.0):
    n = int(ref_s * FS / FRAME)
    m_lv, m_hf = RunMedian(n), RunMedian(n)
    out, flags, left = [], [], 0
    for a, d, x, clip in frames:
        la, ld = db(a), db(d)
        if la is None:
            out.append(None); flags.append(False); continue
        la += cal
        share = (ld + cal - la) if ld is not None else 0.0
        r_lv, r_hf = m_lv.get(), m_hf.get()
        hit = clip > 0 or (r_lv is not None and la > r_lv + thr and share > r_hf + hf)
        if hit:
            left = hold + 1
        if left:
            left -= 1
            out.append(r_lv if r_lv is not None else la); flags.append(True)
        else:
            out.append(la); flags.append(False)
            m_lv.add(la); m_hf.add(share)          # the reference learns from clean frames only
    return out, flags


def svg(caps, results, path):
    W, H, L, T = 900, 220, 40, 12
    parts = []
    for i, (c, (out, flags)) in enumerate(zip(caps, results)):
        oy = i * (H + 20)
        fr = c['frames']
        lv = [None if db(a) is None else db(a) + c['cal'] for a, d, x, k in fr]
        hfv = [None if db(d) is None or db(a) is None else db(d) - db(a) for a, d, x, k in fr]
        n = len(fr)
        x = lambda k: L + (W - L - 10) * k / max(1, n)
        y = lambda v: oy + T + (H - T - 20) * (110 - max(20, min(110, v))) / 90
        parts.append(f'<rect x="{L}" y="{oy + T}" width="{W - L - 10}" height="{H - T - 20}" fill="#fafafa" stroke="#ccc"/>')
        for v in range(30, 111, 20):
            parts.append(f'<text x="{L - 4}" y="{y(v) + 4:.1f}" text-anchor="end" font-size="10">{v}</text>')
        for k, f in enumerate(flags):
            if f:
                parts.append(f'<rect x="{x(k):.1f}" y="{oy + T}" width="1" height="{H - T - 20}" fill="#f4b4b4"/>')
        for vals, col in ((hfv, '#999'), (lv, '#111')):
            step = max(1, n // 2000)
            pts = ' '.join(f'{x(k):.1f},{y(v + (60 if col == "#999" else 0)):.1f}' for k, v in enumerate(vals) if v is not None and k % step == 0)
            parts.append(f'<polyline points="{pts}" fill="none" stroke="{col}" stroke-width=".6"/>')
        parts.append(f'<text x="{L + 4}" y="{oy + T + 12}" font-size="11">capture {i + 1}: level dBA (black), high-frequency share + 60 dB (grey), replaced (red)</text>')
    open(path, 'w').write(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{len(caps) * (H + 20)}" '
                          f'font-family="sans-serif">' + ''.join(parts) + '</svg>')


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    opt = lambda k, d: float(sys.argv[sys.argv.index(k) + 1]) if k in sys.argv else d
    thr, hf, hold = opt('--thr', 12.0), opt('--hf', 6.0), int(opt('--hold', 11))
    caps = parse(sys.argv[1])
    if not caps:
        sys.exit('no captures in the log')
    results = []
    for i, c in enumerate(caps):
        fr = c['frames']
        raw = [None if db(a) is None else db(a) + c['cal'] for a, d, x, k in fr]
        out, flags = rattle(fr, c['cal'], thr, hf, hold)
        results.append((out, flags))
        clipped = sum(1 for f in fr if f[3])
        a, b = leq(raw), leq(out)
        print(f'capture {i + 1}: {len(fr) * FRAME / FS:.1f} s, {c["drop"]} frames dropped, {clipped} with clipping; '
              f'LAeq {a:.1f} dBA, filtered {b:.1f} dBA ({b - a:+.1f}), {100 * sum(flags) / len(flags):.1f} % of frames replaced')
    if '--svg' in sys.argv:
        svg(caps, results, sys.argv[sys.argv.index('--svg') + 1])


if __name__ == '__main__':
    main()
