#!/usr/bin/env python3
"""Turn a dosimeter log into the address the rev B fob puts in its NFC tag, or back.

    python3 tools/tag_url.py dose.bin          # a log in rev A's layout -> the address
    python3 tools/tag_url.py 'https://...#C..' [--all]   # an address -> the run's summary (and every sample)

The fob prints its tag's address at power-on (`tagurl` line): `make flash PRINTF=debug && make monitor` in b1/.
Opening the address in a browser draws the same run.

The part after '#' (see docs/index.html, which draws it):
  C, the period in units of 10 s, how the run ended (A running, B stopped, C auto-off, D low
  battery, E no run yet), the last spot check (its level as a sample, then 12 bits in two digits:
  how many samples the run had when it was taken, 2047 = not during this run, plus 2048 once it is
  a minute old; '...' = none), then one base64url digit per sample: 0 invalid, 1..62 = 37 + n dBA,
  63 = 100 dBA or more, or overloaded. Format D (2026-12-13) adds after every 10 samples two
  digits for those 10 minutes: the cell under load (0 none, else 700 + 20 n mV) and the MCU's
  temperature (0 none, else n - 30 C). Format E (2026-12-15) adds a third: the level of those 10
  before the key-rattle filter, coded as a sample. Format F (2026-12-15) adds a fourth spot digit:
  the fob's temperature at the spot check (0 none, else n - 30 C). Format G (2026-12-17) adds after
  the spot the weighting (bit 0: the run's, 1 = C; bit 1: the spot's differs; so A = both A,
  B = both C, C = run A and spot C, D = run C and spot A) and the run's start in 4 digits, minutes since
  2026-01-01 00:00 UTC ('....' = the fob's clock was not set). Format H (2026-12-18): the spot's
  level in two digits (12 bits: 0 invalid, n / 2 dB, 4095 overloaded), so the spot has 5 digits,
  and samples (and the raw level) on 1.5 dB steps: 36.5 + 1.5 n dB, 63 = 130 or more. Format I
  (2026-12-18) adds after the weighting the earplugs' allowance in dB as set on the fob. Format J
  (2026-12-19): as I, but the extras come after every 60 samples and are two, the cell and the
  temperature (no raw level). Format K (2026-12-20): as J, with 5 kept spot checks of 8 digits
  after the start, newest first: level (2 digits, as the spot's), time (4, minutes since
  2026-01-01 UTC, '....' = unknown), temperature, weighting (0 A, 1 C); '........' = empty. Format B is C with the spot always old; format A, written
  before 2026-12-12, has no spot check.
"""
import datetime, math, struct, sys

ABC = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_'
PAGE = 'https://fob.mui.fi/'


def code(dba, overload=False):
    if dba is None:
        return 0
    if overload:
        return 63
    return min(63, max(1, round(dba) - 37))


def from_log(data):
    magic, cal, tick_ms, tps, sample_ms = struct.unpack_from('<HHIHH', data)
    if magic != 0xDB01:
        sys.exit('not a dose log')
    period = max(1, min(63, round(tick_ms * tps / 10000)))
    end, out, ovl = 0, [], False
    for b in data[12:]:
        if b == 0xFB: ovl = True; continue
        if b == 0xFF: break
        if b in (0xFC, 0xFD, 0xFE): end = {0xFD: 1, 0xFE: 2, 0xFC: 3}[b]; break
        out.append(code(None if b == 0 else b / 2 + 20, ovl)); ovl = False
    return PAGE + '#C' + ABC[period] + ABC[end] + '...' + ''.join(ABC[c] for c in out)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    a = sys.argv[1]
    if '#' in a:
        f = a.split('#', 1)[1]
        period = ABC.index(f[1]) * 10
        head = 3 if f[0] == 'A' else 7 if f[0] == 'F' else 12 if f[0] == 'G' else 13 if f[0] == 'H' else 14 if f[0] in 'IJ' else 54 if f[0] == 'K' else 6
        H = f[0] in 'HIJK'
        plug = ABC.index(f[9]) if f[0] in 'IJK' and len(f) > 9 and f[9] in ABC else 12
        lvl = (lambda v: 130 if v == 63 else 36.5 + 1.5 * v) if H else (lambda v: 37 + v)
        top = 130 if H else 100
        sp = 1 if H else 0                          # the spot's extra level digit
        w = ABC.index(f[7 + sp]) & 3 if f[0] in 'GHIJK' and len(f) > 7 + sp and f[7 + sp] in ABC else 0
        if f[0] != 'A' and all(c in ABC for c in f[3:6 + sp]):
            v, at = ABC.index(f[3]), ABC.index(f[4 + sp]) * 64 + ABC.index(f[5 + sp])
            fresh = f[0] in 'CDEFGHIJK' and not at & 2048
            at &= 2047
            u = f' dB{"AC"[(w & 1) ^ (w >> 1)]}'
            if H:
                v = v * 64 + ABC.index(f[4])
                lv = 'invalid' if v == 0 else 'overloaded (130+)' + u if v == 4095 else f'{v / 2:.1f}' + u
            else:
                lv = 'invalid' if v == 0 else f'{37 + v}{"+" if v == 63 else ""}' + u
            when = 'not during this run' if at == 2047 else f'during the run, after {at} samples ({at * period / 3600:.2f} h)'
            tv = ABC.index(f[6 + sp]) if f[0] in 'FGHIJK' and f[6 + sp] in ABC else 0
            print(f'last spot check: {lv}, {when}' + (f', {tv - 30} C' if tv else '') + (', under a minute old' if fresh else ''))
        elif f[0] != 'A':
            print('no spot check yet')
        unit = 'dBA'
        if f[0] == 'K':
            for k in range(5):
                e = f[14 + 8 * k:22 + 8 * k]
                if len(e) < 8 or not all(c in ABC for c in e[:2]): continue
                v = ABC.index(e[0]) * 64 + ABC.index(e[1])
                lv = 'invalid' if v == 0 else 'overloaded (130+)' if v == 4095 else f'{v / 2:.1f}'
                if all(c in ABC for c in e[2:6]):
                    m = 0
                    for c in e[2:6]: m = m * 64 + ABC.index(c)
                    tm = f'{datetime.datetime(2026, 1, 1, tzinfo=datetime.timezone.utc) + datetime.timedelta(minutes=m):%Y-%m-%d %H:%M} UTC'
                else: tm = 'time unknown'
                tk = ABC.index(e[6]) if e[6] in ABC else 0
                wk = 'AC'[ABC.index(e[7]) & 1] if e[7] in ABC else 'A'
                print(f'kept spot {k + 1}: {lv} dB{wk}, {tm}' + (f', {tk - 30} C' if tk else ''))
        if f[0] in 'GHIJK':
            unit = 'dBC' if w & 1 else 'dBA'
            st0 = 8 + sp + (f[0] in 'IJK')
            st = f[st0:st0 + 4]
            if all(c in ABC for c in st):
                m = 0
                for c in st: m = m * 64 + ABC.index(c)
                t0 = datetime.datetime(2026, 1, 1, tzinfo=datetime.timezone.utc) + datetime.timedelta(minutes=m)
                print(f'weighting {unit[2]}, run started {t0:%Y-%m-%d %H:%M} UTC')
            else:
                print(f'weighting {unit[2]}, start time unknown (the clock was not set)')
        levels, extras = [], []                    # extras: (after sample, cell mV, temp C, raw dBA)
        body = f[head:]
        raw = f[0] in 'EFGHI'                           # a third extra: the level before the rattle filter
        every = 60 if f[0] in 'JK' else 10              # samples between the extras
        g = every + (3 if raw else 2)
        for i, c in enumerate(body):
            if c not in ABC: break                         # '.' = not written
            if f[0] in 'DEFGHIJK' and i % g >= every:
                if i % g == g - 1:
                    cv, tv = ABC.index(body[i - g + every + 1]), ABC.index(body[i - g + every + 2])
                    rv = ABC.index(c) if raw else 0
                    extras.append((len(levels), 700 + 20 * cv if cv else None, tv - 30 if tv else None,
                                   lvl(rv) if rv else None))
                continue
            v = ABC.index(c)
            levels.append(None if v == 0 else lvl(v))
        ends = ('running when read', 'stopped by long press', 'auto-off', 'low battery', 'no run yet', 'cut off (power lost)')
        print(f'a sample every {period} s, {len(levels)} samples, {len(levels) * period / 3600:.2f} h, '
              f'{ends[ABC.index(f[2])]}')
        valid = [l for l in levels if l is not None]
        if valid:
            laeq = 10 * math.log10(sum(10 ** (l / 10) for l in valid) / len(valid))
            hours = len(levels) * period / 3600
            for name, off in (('bare ear', 0), (f'with plugs, {plug} dB', plug)):
                print(f'L{unit[2]}eq {laeq - off:.1f} {unit}  dose {100 * 10 ** ((laeq - off - 85) / 10) * hours / 8:.1f} %  ({name})'
                      + ('  (C-weighted: not the regulation dose)' if unit == 'dBC' else ''))
            print(f'min {min(valid):g}  max {max(valid):g} {unit}' + (f'  (top code = {top} or more)' if max(valid) >= lvl(63) else ''))
        if extras:
            print('cell under load, temperature' + (', level before / after the rattle filter' if raw else '')
                  + f', each over the {every} samples before:')
            for n, c, t, r in extras:
                line = f'  {n * period / 3600:5.2f} h  {"-" if c is None else f"{c / 1000:.2f}"} V  {"-" if t is None else t} C'
                if raw:
                    lv = [l for l in levels[max(0, n - 10):n] if l is not None]
                    after = 10 * math.log10(sum(10 ** (l / 10) for l in lv) / len(lv)) if lv else None
                    line += f'  {"-" if r is None else r} / {"-" if after is None else f"{after:.0f}"} {unit}'
                print(line)
        if '--all' in sys.argv:
            for i, l in enumerate(levels):
                t = i * period
                print(f'{t // 3600}:{t % 3600 // 60:02d}:{t % 60:02d}  {"-" if l is None else f"{top}+" if l >= lvl(63) else f"{l:g}"}')
    else:
        print(from_log(open(a, 'rb').read()))


if __name__ == '__main__':
    main()
