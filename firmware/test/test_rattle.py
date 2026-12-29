#!/usr/bin/env python3
"""Host test of firmware/src/rattle.c against its model, tools/rattle_fw.py.

  python3 firmware/test/test_rattle.py [recordings/2026-12-15]

1. rattle_undb against 10^(dB/10).
2. rattle_judge: band shares and verdict against the model's feats() on windows of a recording.
3. The whole filter on recordings (keys on the case, real sounds): events, rattle calls and the
   energy taken off, against the model run on the same frames. Skipped if the recordings are not
   there (they are not in git).
Exits nonzero on any failure.
"""
import ctypes, glob, os, subprocess, sys, tempfile
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', 'src')
sys.path.insert(0, os.path.join(HERE, '..', 'tools'))
import rattle as R, rattle_fw as W

fails = []


def check(name, ok, msg):
    print(f"{'ok  ' if ok else 'FAIL'} {name}: {msg}")
    if not ok:
        fails.append(name)


so = os.path.join(tempfile.mkdtemp(), 'librattle.so')
subprocess.run(['gcc', '-O2', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover',
                '-shared', '-fPIC', '-DDSP_RATTLE', '-I', SRC, os.path.join(SRC, 'rattle.c'), os.path.join(SRC, 'dsp.c'),
                os.path.join(HERE, 'rattle_host.c'), '-lm', '-o', so], check=True)
lib = ctypes.CDLL(so)
P = ctypes.POINTER
lib.feed.argtypes = [P(ctypes.c_int32), P(ctypes.c_uint64), ctypes.c_uint32, P(ctypes.c_uint64), P(ctypes.c_uint32)]
lib.judge.argtypes = [P(ctypes.c_int32), P(ctypes.c_int32), P(ctypes.c_int32)]
lib.judge.restype = ctypes.c_int
lib.undb.argtypes = [ctypes.c_int32]
lib.undb.restype = ctypes.c_uint64

# 1. undb
err = max(abs(lib.undb(q) / 10 ** (q / 2560) - 1) for q in range(30 * 256, 140 * 256, 37))
check('undb', err < 0.005, f'worst {err:.2%} from 30 to 140 dB (a frame energy is never under 40)')

rec = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, '..', '..', 'recordings', '2026-12-15')
takes = {os.path.basename(p)[:-4].split('-', 1)[1]: p for p in glob.glob(os.path.join(rec, 't*-*.bin'))}
if not takes:
    print('skip: no recordings in', rec)
    sys.exit(1 if fails else 0)


def ints(x):
    return np.round(np.asarray(x) * (1 << 18)).astype(np.int64)


# 2. the judgement on windows of the knocks take (every 37th frame)
x = R.load(takes['knocks'])
xi = ints(x)
agree, worst, n = 0, 0.0, 0
for k in range(1, len(x) // 64 - 8, 37):
    w = x[(k - 1) * 64:(k - 1) * 64 + 512]
    ww = xi[(k - 1) * 64:(k - 1) * 64 + 512].astype(np.int32)
    sh = (ctypes.c_int32 * 6)(); sc = ctypes.c_int32()
    v = lib.judge(ww.ctypes.data_as(P(ctypes.c_int32)), sh, ctypes.byref(sc))
    f = W.feats(w)
    worst = max(worst, np.max(np.abs(np.array(sh[:]) / 256 - f)))
    n += 1
# verdicts against the model with the header's own weights
import importlib.util
hdr = open(os.path.join(SRC, 'rattle_coef.h')).read()
wq = np.array([int(v) for v in hdr.split('rattle_w[RATTLE_NB] = {')[1].split('}')[0].split(',')]) / 256
cq = int(hdr.split('#define RATTLE_C_Q16')[1].split()[0]) / 65536
check('judge shares', worst < 0.1, f'{n} windows, worst band share {worst:.3f} dB from the model')

# 3. the whole filter
for kind in ('knocks', 'shake', 'claps', 'cutlery', 'glass', 'keysair', 'music'):
    if kind not in takes:
        continue
    x = R.load(takes[kind])
    xi = ints(x)
    y = R.a_weight(xi.astype(float))
    e = np.round(y * y).astype(np.uint64)
    rm = ctypes.c_uint64(); cnt = (ctypes.c_uint32 * 3)()
    lib.feed(xi.astype(np.int32).ctypes.data_as(P(ctypes.c_int32)), e.ctypes.data_as(P(ctypes.c_uint64)), len(xi),
             ctypes.byref(rm), cnt)
    EA = e[:len(e) // 64 * 64].reshape(-1, 64).sum(1).astype(float)
    ev, out = W.run(x, EA, W.RATTLE_THR if hasattr(W, 'RATTLE_THR') else 12, 0.1 * 26 / 25.6, (wq, cq))
    m_rm = (EA - out).sum()
    m_ev, m_r = len(ev), sum(e_[3] for e_ in ev)
    c_ev, c_r = cnt[0], cnt[1]
    ok = abs(c_ev - m_ev) <= max(2, 0.03 * m_ev) and abs(c_r - m_r) <= max(2, 0.05 * m_r) and cnt[2] == 0 \
        and abs(rm.value - m_rm) <= 0.05 * max(m_rm, EA.sum() * 1e-3)
    check(f'filter {kind}', ok, f'events C {c_ev} / model {m_ev}, rattle {c_r} / {m_r}, '
          f'removed {rm.value / EA.sum():.1%} / {m_rm / EA.sum():.1%} of the energy, lost {cnt[2]}')

sys.exit(1 if fails else 0)
