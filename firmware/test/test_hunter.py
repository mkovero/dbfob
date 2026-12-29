#!/usr/bin/env python3
"""Host test of firmware/src/hunter.c - the exact file the firmware builds.

  python3 firmware/test/test_hunter.py [ultra.log ...]

1. The C code against tools/design_hunter.py's integer reference, on random bytes and on tones.
2. The band: tones from a simulated PDM mic (2nd-order sigma-delta at 4.5 MHz) inside 22-62 kHz
   read at their level, less the CIC's droop (-3 dB at 55 kHz); loud tones outside it stay near
   the simulated modulator's own floor in the band (about -67 dBFS, far above the real mic's).
3. Linearity at 40 kHz over 40 dB.
4. With ultra.log files from the board (make flash ULTRA=1, 4.5 MHz sets): C against the
   reference on real captures, and the level of each, for choosing the bar's thresholds.
Exits nonzero on any failure.
"""
import ctypes, math, os, subprocess, sys, tempfile
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', 'src')
sys.path.insert(0, os.path.join(HERE, '..', 'tools'))
from design_hunter import reference, FS_IN

SKIP = 512
fails = []


def check(name, ok, msg):
    print(f"{'ok  ' if ok else 'FAIL'} {name}: {msg}")
    if not ok: fails.append(name)


def build():
    so = os.path.join(tempfile.mkdtemp(), 'libhunt.so')
    subprocess.run(['gcc', '-O2', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover',
                    '-shared', '-fPIC', '-I', SRC, os.path.join(SRC, 'hunter.c'), os.path.join(SRC, 'dsp.c'),
                    '-lm', '-o', so], check=True)
    lib = ctypes.CDLL(so)
    lib.hunter_level_q8.restype = ctypes.c_int32
    lib.hunter_level_q8.argtypes = [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]
    return lib


def pdm(f, amp, nbytes=8192, seed=0):
    rng = np.random.default_rng(seed)
    n = nbytes * 8
    u = amp * np.sin(2 * math.pi * f * np.arange(n) / FS_IN + rng.uniform(0, 6.28)) + 1e-4 * rng.standard_normal(n)
    v1 = v2 = 0.0; y = -1.0; bits = np.zeros(n, np.uint8)
    for i in range(n):
        v1 += u[i] - y; v2 += v1 - y; y = 1.0 if v2 >= 0 else -1.0; bits[i] = y > 0
    return np.packbits(bits).tobytes()


def main():
    lib = build()
    c_db = lambda b: lib.hunter_level_q8(b, len(b), SKIP) / 256

    rng = np.random.default_rng(1)
    rnd = rng.integers(0, 256, 4096, dtype=np.uint8).tobytes()
    tone = pdm(40e3, 0.01)
    errs = [abs(c_db(b) - reference(b, SKIP)[0]) for b in (rnd, tone)]
    check('C = reference', max(errs) < 0.02, f'worst {max(errs):.3f} dB (random bytes, 40 kHz tone)')

    floor = c_db(pdm(40e3, 0, seed=7))
    lv = {f: c_db(pdm(f, 0.01, seed=k)) for k, f in enumerate([25e3, 40e3, 55e3])}
    print('    ' + ', '.join(f'{f / 1e3:g} kHz {v:.1f}' for f, v in lv.items()), f'dBFS for -40 dBFS tones; floor {floor:.1f}')
    check('in band', all(-44 < v < -39 for v in lv.values()), 'within -4..+1 dB at 25, 40, 55 kHz')
    out = {f: c_db(pdm(f, 0.3, seed=k)) for k, f in enumerate([5e3, 12e3, 16e3, 100e3])}
    print('    ' + ', '.join(f'{f / 1e3:g} kHz {v:.1f}' for f, v in out.items()), 'dBFS for -10 dBFS tones')
    check('out of band', max(out[5e3], out[12e3], out[16e3]) < floor + 1 and out[100e3] < -60,
          'a -10 dBFS tone at 5, 12 or 16 kHz stays at the floor, at 100 kHz under -60')

    lin = [c_db(pdm(40e3, 10 ** (d / 20), seed=9)) - d for d in (-20, -40, -60)]
    check('linearity', max(lin) - min(lin) < 1.5, ' '.join(f'{v:+.2f}' for v in lin) + ' dB error at -20/-40/-60 dBFS')

    for path in sys.argv[1:]:
        import ultra_spectrum as u
        for (s, k), (fs, lit, x) in u.captures(path).items():
            if fs != FS_IN:
                continue
            b = np.packbits((x > 0).astype(np.uint8)).tobytes()
            c, r = c_db(b), reference(b, SKIP)[0]
            check(f'{os.path.basename(path)} set {s} k {k}', abs(c - r) < 0.02,
                  f'{c:.1f} dBFS{" LEDs on" if lit else ""} (reference {r:.1f})')

    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
