import sys, os, numpy as np
from multiprocessing import Pool
os.environ['OMP_NUM_THREADS'] = '1'
import horn_axi as H

BANDS = ((np.geomspace(500, 20e3, 50), 40.0), (np.geomspace(21e3, 100e3, 36), 22.0))
FREQS = np.concatenate([b[0] for b in BANDS])


ANGLES = (0.0, 30.0, 60.0, 90.0, 120.0, 150.0, 180.0)


def response(arg):
    wall, screen = arg
    out = []
    for fr, R in BANDS:
        md = H.Model(wall, fr[-1], R, screen)
        out.append(md.sweep(fr, ANGLES))
    return np.concatenate([o[0] for o in out]), np.concatenate([o[1] for o in out])


def diffuse(pb):
    """Power average over all directions (the angles are 30 degrees apart, weights sin)."""
    w = np.array([np.sin(np.radians(a)) if 0 < a < 180 else 2 * (1 - np.cos(np.radians(15))) / np.radians(30) for a in ANGLES])
    return 10 * np.log10((abs(pb) ** 2 * w).sum(1) / w.sum())


def a_weight(f):
    f2 = f * f
    ra = 12194 ** 2 * f2 * f2 / ((f2 + 20.6 ** 2) * np.sqrt((f2 + 107.7 ** 2) * (f2 + 737.9 ** 2)) * (f2 + 12194 ** 2))
    return ra / 0.7943


def pink_error(freqs, gain_db):
    """What the A-weighted level of pink noise (to 20 kHz) reads too high, dB."""
    f = np.geomspace(31.5, 20e3, 400)
    g = 10 ** (np.interp(f, freqs, gain_db, left=0.0) / 10)
    w = a_weight(f) ** 2                      # pink: equal power per log step
    return 10 * np.log10((w * g).sum() / w.sum())


if __name__ == '__main__':
    w = H.cone_wall(4.4, 0.9, 8.4)
    variants = {'m4.4 L8.4 open': (w, None)}
    for rayl in (100, 200, 400, 800):
        variants[f'  mouth screen {rayl} rayl'] = (w, (0.8, 1.6, rayl))
    for rayl in (200, 400, 800):
        variants[f'  mid screen {rayl} rayl'] = (w, (4.0, 4.8, rayl))
    for rayl in (400, 1600):
        variants[f'  throat screen {rayl} rayl'] = (w, (7.4, 8.2, rayl))
    marks = (1e3, 2e3, 4e3, 6e3, 8e3, 10e3, 12.5e3, 16e3, 20e3, 25e3, 31.5e3, 40e3, 50e3, 63e3, 80e3)
    print(' ' * 34 + ''.join(f'{m/1e3:6.1f}' for m in marks) + '   pinkA', flush=True)
    with Pool(6) as pool:
        res = dict(zip(variants, pool.map(response, list(variants.values()))))
    np.savez('axi_results.npz', freqs=FREQS, angles=ANGLES, **{k.replace(' ', '_'): v[0] for k, v in res.items()})
    for name, (pb, zh) in res.items():
        rows = [('on axis', 20 * np.log10(abs(pb[:, 0]))), ('90 deg', 20 * np.log10(abs(pb[:, 3]))), ('diffuse', diffuse(pb))]
        for lab, g in rows:
            print(f'{name[:24]:24s} {lab:8s} ' + ''.join(f'{np.interp(m, FREQS, g):6.1f}' for m in marks) + f'   {pink_error(FREQS, g):5.2f}', flush=True)
