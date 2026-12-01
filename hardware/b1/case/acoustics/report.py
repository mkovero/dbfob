# Puts the 3D results (results/*.npz, from horn_3d.py) together: a table, response.png, and what
# the firmware's A-weighted reading of pink noise would be off by.
#   python report.py
import glob, os, numpy as np
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
import mic

HERE = os.path.dirname(os.path.abspath(__file__))
CASES = {'open': 'no plug', 'f400': 'felt 400 Pa s/m', 'f800': 'felt 800 Pa s/m', 'f1600': 'felt 1600 Pa s/m'}
FS = 23437.5            # the firmware's sample rate after the CIC


def load(case):
    f, pb, zh = [], [], []
    for p in sorted(glob.glob(os.path.join(HERE, 'results', f'{case}_*.npz'))):
        d = np.load(p)
        f += list(d['freqs']); pb += list(d['pb']); zh += list(d['zh']); dirs = list(d['dirs'])
    o = np.argsort(f)
    return np.array(f)[o], np.array(pb)[o], np.array(zh)[o], dirs


def a_weight(f):
    f2 = f * f
    return 12194 ** 2 * f2 * f2 / ((f2 + 20.6 ** 2) * np.sqrt((f2 + 107.7 ** 2) * (f2 + 737.9 ** 2)) * (f2 + 12194 ** 2)) / 0.7943


def pink_error(freqs, gain_db):
    """What the A-weighted level of pink noise reads too high, dB, in the firmware's band."""
    f = np.geomspace(31.5, FS / 2, 400)
    g = 10 ** (np.interp(np.log(f), np.log(freqs), gain_db, left=0.0) / 10)
    w = a_weight(f) ** 2
    return 10 * np.log10((w * g).sum() / w.sum())


if __name__ == '__main__':
    fig, axs = plt.subplots(1, 2, figsize=(13, 4.6), dpi=130, sharey=True)
    marks = (1e3, 2e3, 4e3, 6.3e3, 8e3, 10e3, 12.5e3, 16e3, 20e3, 25e3, 31.5e3, 40e3, 50e3)
    print(f"{'':28s}" + ''.join(f'{m/1e3:6.1f}' for m in marks) + '  pink A')
    for case, label in CASES.items():
        f, pb, zh, dirs = load(case)
        if not len(f): continue
        db = 20 * np.log10(abs(pb))
        side = 10 * np.log10((abs(pb[:, dirs.index('back')]) ** 2 + abs(pb[:, dirs.index('front')]) ** 2) / 2)
        for name, g in (('nose at the source', db[:, dirs.index('nose')]), ('side on (back, front)', side)):
            row = ''.join(f'{np.interp(np.log(m), np.log(f), g):6.1f}' if m <= f[-1] else '      ' for m in marks)
            print(f'{label[:16]:16s} {name[:11]:11s}' + row + f'  {pink_error(f, g):+5.1f}')
        axs[0].semilogx(f, db[:, dirs.index('nose')], label=label, marker='.', ms=3)
        axs[1].semilogx(f, side, label=label, marker='.', ms=3)
        # how much the hole and the mic behind it change that (mic.py's assumptions): small
        if case == 'open':
            loaded = np.array([mic.mic_over_source(fi, pb[i, 0], zh[i]) / mic.mic_over_source(fi, 1.0, mic.piston_mass(fi, mic.BOARD_HOLE[0])) for i, fi in enumerate(f)])
            print('  (the same, with the hole and mic loading the port: differs by at most',
                  f'{abs(20 * np.log10(abs(loaded)) - db[:, 0]).max():.1f} dB)')
    for ax, t in zip(axs, ('nose pointing at the source', 'side on (mean of back and front)')):
        ax.axvline(FS / 2, color='gray', lw=0.6, ls=':'); ax.grid(which='both', lw=0.2)
        ax.set_title(t, fontsize=9); ax.set_xlabel('Hz'); ax.set_xlim(500, 50e3)
    axs[0].set_ylabel('pressure at the sound hole over free field, dB'); axs[0].legend(fontsize=8)
    fig.suptitle('B1 case, mic port: 3D model (rigid walls; the mic and its hole not included)', fontsize=10)
    fig.savefig(os.path.join(HERE, 'response.png'), bbox_inches='tight')
