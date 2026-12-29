#!/usr/bin/env python3
"""Raw audio from the B1 fob (make flash PCM=1 in b1/), for designing a key-rattle filter.

    python3 tools/pcm.py capture.bin [-o out.wav] [--bytes 3] [--labels takes.txt]

capture.bin is the USART1 byte stream as received (1.5 Mbaud 8N1): packets of 64 samples,
A5 5A, a sequence byte, the packet's clipped-sample count, then the samples little-endian,
--bytes each (3: the DSP's x as is, full scale +-2^18; 2: x / 8). x is taken after the
A-weighting's four first-order high-pass sections (poles 20.6, 20.6, 107.7, 737.9 Hz, dsp.c), before
its correction biquad: so not flat, bass and low mids already cut. A lost packet (sequence gap)
becomes 64 zero samples, so the timing holds. The WAV is 32-bit float at 23,437.5 Hz written as
23,438 (WAV wants an integer), 1.0 = the DSP's full scale (DSP_FS), so 0 dBFS = 131 dB SPL as
the firmware's CAL_DB_Q8. Prints gaps, resyncs, clipped samples and a level per second
(of x as streamed, so high-passed as above: dB(HP), not dB(Z)).
"""
import argparse, math, struct, sys, wave

FS = 23437.5
N = 64
DSP_FS = 1 << 18
CAL_DB = 131.0


def parse(data, nbytes):
    pkt = 4 + N * nbytes
    out, i, seq, gaps, resync, clips = [], 0, None, 0, 0, 0
    scale = 1.0 / DSP_FS * (8 if nbytes == 2 else 1)
    while i + pkt <= len(data):
        if data[i] != 0xA5 or data[i + 1] != 0x5A:
            j = data.find(b'\xa5\x5a', i + 1)
            if j < 0:
                break
            resync += 1
            i = j
            continue
        # a real header is followed by another one a packet later (or by the end)
        if i + pkt + 2 <= len(data) and data[i + pkt:i + pkt + 2] != b'\xa5\x5a':
            i += 1
            resync += 1
            continue
        s = data[i + 2]
        if seq is not None:
            lost = (s - seq - 1) & 255
            if lost:
                gaps += lost
                out.extend([0.0] * (N * lost))
        seq = s
        clips += data[i + 3]
        b = data[i + 4:i + pkt]
        if nbytes == 3:
            for k in range(0, len(b), 3):
                v = b[k] | b[k + 1] << 8 | b[k + 2] << 16
                if v & 0x800000:
                    v -= 1 << 24
                out.append(v * scale)
        else:
            out.extend(v * scale for v in struct.unpack('<%dh' % N, b))
        i += pkt
    return out, gaps, resync, clips


def write_wav(path, x):
    with wave.open(path, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(4)
        w.setframerate(round(FS))
        # wave writes PCM headers only: write float32 by hand afterwards
        w.writeframes(struct.pack('<%df' % len(x), *x))
    # patch format tag 1 (PCM) -> 3 (IEEE float)
    with open(path, 'r+b') as f:
        f.seek(20)
        f.write(struct.pack('<H', 3))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('bin')
    ap.add_argument('-o', '--out')
    ap.add_argument('--bytes', type=int, default=3, choices=(2, 3))
    ap.add_argument('-q', '--quiet', action='store_true', help='no per-second levels')
    a = ap.parse_args()
    data = open(a.bin, 'rb').read()
    x, gaps, resync, clips = parse(data, a.bytes)
    secs = len(x) / FS
    print(f'{len(data)} bytes, {len(x)} samples = {secs:.1f} s, lost packets {gaps}, resyncs {resync}, '
          f'clipped samples {clips}')
    if not a.quiet:
        step = int(FS)
        for k in range(0, len(x) - step + 1, step):
            seg = x[k:k + step]
            m = sum(seg) / step
            ms = sum((v - m) ** 2 for v in seg) / step
            pk = max(abs(v) for v in seg)
            lvl = 10 * math.log10(ms * 2) + CAL_DB if ms > 0 else float('-inf')   # vs full-scale sine
            print(f'{k / FS:7.1f} s  {lvl:6.1f} dB(HP) peak {20 * math.log10(pk) if pk else -999:6.1f} dBFS')
    if a.out:
        write_wav(a.out, x)
        print('wrote', a.out)


if __name__ == '__main__':
    main()
