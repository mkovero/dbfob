#!/usr/bin/env python3
"""Host test of firmware/src/tagmsg.c - the exact file the B1 firmware builds.

  python3 firmware/test/test_tagmsg.py

1. The settings record: CRC-16/CCITT-FALSE check value, the page's test vector, ranges, flags.
2. Parsing what the page writes (Web NFC: a URL record, then the mui.fi:c record), in the
   encodings a phone might use: long or short records, prefix 04 or the scheme written out,
   short or long TLV length, a NULL TLV in front, an ID field.
3. Rewriting it in the fob's own layout: the part after '#' kept byte for byte, padded with '.',
   the record and the TLV lengths right, the result parsed again.
4. Refusals: cut short, lengths past the end, another address, chunked records.
Exits nonzero on any failure.
"""
import ctypes, os, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', 'src')
URL = b'fob.mui.fi/#'
MAX = 864
fails = []


def check(name, ok, msg=''):
    print(f"{'ok  ' if ok else 'FAIL'} {name}{': ' + msg if msg else ''}")
    if not ok: fails.append(name)


class Msg(ctypes.Structure):
    _fields_ = [('hash_at', ctypes.c_int32), ('hash_n', ctypes.c_uint32), ('cfg_at', ctypes.c_int32)]


class Cfg(ctypes.Structure):
    _fields_ = [('flags', ctypes.c_uint8), ('time', ctypes.c_uint32), ('period10', ctypes.c_uint8),
                ('max_h', ctypes.c_uint8), ('trim', ctypes.c_int8), ('plug_db', ctypes.c_uint8), ('modes', ctypes.c_uint8),
                ('hunt_lo', ctypes.c_uint8), ('hunt_hi', ctypes.c_uint8)]


def build():
    so = os.path.join(tempfile.mkdtemp(), 'libtagmsg.so')
    subprocess.run(['gcc', '-O2', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover',
                    '-shared', '-fPIC', '-I', SRC, os.path.join(SRC, 'tagmsg.c'), '-o', so], check=True)
    return so


def crc(b):
    c = 0xFFFF
    for x in b:
        c ^= x << 8
        for _ in range(8):
            c = (c << 1 ^ 0x1021) & 0xFFFF if c & 0x8000 else c << 1 & 0xFFFF
    return c


def record(tnf, typ, payload, first, last, short=None, rid=b''):
    short = len(payload) < 256 if short is None else short
    h = tnf | (0x80 if first else 0) | (0x40 if last else 0) | (0x10 if short else 0) | (0x08 if rid else 0)
    out = bytes([h, len(typ)]) + (bytes([len(payload)]) if short else len(payload).to_bytes(4, 'big'))
    if rid: out += bytes([len(rid)])
    return out + typ + rid + payload


def tlv(msg, long=None, pre=b''):
    long = len(msg) >= 255 if long is None else long
    return pre + (b'\x03\xff' + len(msg).to_bytes(2, 'big') if long else bytes([3, len(msg)])) + msg + b'\xfe'


def uri(hash_, scheme=False, **kw):
    p = (b'\x00https://' if scheme else b'\x04') + URL + hash_
    return record(1, b'U', p, **kw)


def cfgrec(p, **kw):
    return record(4, b'mui.fi:c', p, **kw)


def area(b):
    return (b + bytes(MAX))[:MAX]


def main():
    lib = ctypes.CDLL(build())
    lib.tagcfg_crc.restype = ctypes.c_uint16
    buf = lambda b: (ctypes.c_uint8 * len(b)).from_buffer_copy(b)

    # 1. the record
    check('crc check value', lib.tagcfg_crc(buf(b'123456789'), 9) == 0x29B1, hex(lib.tagcfg_crc(buf(b'123456789'), 9)))
    page = bytes.fromhex('01 03 b7 b4 ce 01 06 08 fb 0c 01 36 fc')
    c = Cfg()
    ok = lib.tagcfg_decode(buf(page), ctypes.byref(c))
    check('page test vector', ok and c.flags == 3 and c.time == 0x01ceb4b7 and c.period10 == 6 and c.max_h == 8 and
          c.trim == -5 and c.plug_db == 12 and c.modes == 1,
          f'ok={ok} time={c.time} ({c.time / 86400:.2f} days) period={c.period10} h={c.max_h} trim={c.trim} plug={c.plug_db} modes={c.modes}')
    check('version 1: the range at its defaults', c.hunt_lo == 50 and c.hunt_hi == 100, f'{c.hunt_lo}-{c.hunt_hi}')
    out = (ctypes.c_uint8 * 15)()
    c.hunt_lo, c.hunt_hi = 40, 90
    lib.tagcfg_encode(ctypes.byref(c), out)
    v2 = page[:1] .replace(b'\x01', b'\x02') + page[1:11] + bytes([40, 90])
    v2 += crc(v2).to_bytes(2, 'little')
    check('encode writes version 2', bytes(out) == v2, bytes(out).hex())
    c2 = Cfg()
    check('version 2 decodes', lib.tagcfg_decode(buf(v2), ctypes.byref(c2)) and c2.hunt_lo == 40 and c2.hunt_hi == 90 and
          c2.time == c.time and c2.modes == 1 and c2.trim == -5)
    print('version 2 test vector (period 60 s, 8 h, trim -0.5, plugs 12, C, hunter 40-90):', v2.hex(' '))

    def rec(flags=3, time=0x01ceb4b7, period=6, h=8, trim=0, plug=12, modes=0, version=1, bad_crc=False, lo=50, hi=100):
        p = bytes([version, flags]) + time.to_bytes(4, 'little') + bytes([period, h, trim & 255, plug, modes])
        if version == 2: p += bytes([lo, hi])
        k = crc(p) ^ (1 if bad_crc else 0)
        return p + k.to_bytes(2, 'little')

    cases = [('time only, zero settings', rec(flags=1, period=0, h=0, plug=0), 1),
             ('settings only, no time', rec(flags=2, time=0), 1),
             ('bad crc', rec(bad_crc=True), 0), ('version 2', rec(version=2), 1), ('version 3', rec(version=3), 0),
             ('v2 bad crc', rec(version=2, bad_crc=True), 0), ('v2 range 30-42', rec(version=2, lo=30, hi=42), 1),
             ('v2 range 29', rec(version=2, lo=29, hi=60), 0), ('v2 range 110-130', rec(version=2, lo=110, hi=130), 1),
             ('v2 range 111', rec(version=2, lo=111, hi=130), 0), ('v2 span 11', rec(version=2, lo=50, hi=61), 0),
             ('v2 hi 131', rec(version=2, lo=100, hi=131), 0),
             ('v2 time only, range zero', rec(version=2, flags=1, period=0, h=0, plug=0, lo=0, hi=0), 1),
             ('no flags', rec(flags=0), 0), ('unknown flag', rec(flags=7), 0),
             ('time before mid-2026', rec(flags=1, time=1000), 0),
             ('period 0', rec(period=0), 0), ('period 63', rec(period=63), 1), ('period 64', rec(period=64), 0),
             ('25 h', rec(h=25), 0), ('0 h', rec(h=0), 0), ('plug 31', rec(plug=31), 0), ('plug 30', rec(plug=30), 1),
             ('trim -128', rec(trim=-128), 1), ('modes 3', rec(modes=3), 1), ('modes 4, treble hunter', rec(modes=4), 1),
             ('modes 5, C and treble', rec(modes=5), 1), ('modes 6, two hunters', rec(modes=6), 0), ('modes 8', rec(modes=8), 0)]
    for name, p, want in cases:
        check(f'record: {name}', lib.tagcfg_decode(buf(p), ctypes.byref(Cfg())) == want)

    # 2./3. what a phone writes, then the fob's layout
    hashes = {'short log': b'GGA' + b'....' + b'A....' + b'abc',
              'padded log': b'GGB' + b'Rk_L' + b'AbCdE' + bytes(b'H' * 200) + b'.' * 25,
              'long log': b'GGB' + b'Rk_L' + b'AbCdE' + bytes((b'ABCDEFGHIJ' + b'xyz') * 60),
              'empty': b''}
    for rc in (rec(), rec(version=2, lo=45, hi=95)):
     for hname, h in hashes.items():
        variants = {'long records, long TLV': tlv(uri(h, first=1, last=0, short=False) + cfgrec(rc, first=0, last=1), long=True),
                    'short where it fits': tlv(uri(h, first=1, last=0) + cfgrec(rc, first=0, last=1)),
                    'scheme written out': tlv(uri(h, scheme=True, first=1, last=0) + cfgrec(rc, first=0, last=1)),
                    'NULL TLV first, ID on the record': tlv(uri(h, first=1, last=0, rid=b'x') + cfgrec(rc, first=0, last=1), pre=b'\x00'),
                    'settings record first': tlv(cfgrec(rc, first=1, last=0) + uri(h, first=0, last=1)),
                    'no settings record': tlv(uri(h, first=1, last=1))}
        for vname, raw in variants.items():
            if len(raw) > MAX: continue
            m = buf(area(raw))
            r = Msg()
            ok = lib.tagmsg_parse(m, MAX, URL, ctypes.byref(r))
            got = bytes(m)[r.hash_at:r.hash_at + r.hash_n] if r.hash_at >= 0 else None
            want_cfg = vname != 'no settings record'
            cfg_ok = (r.cfg_at >= 0) == want_cfg and (not want_cfg or bytes(m)[r.cfg_at:r.cfg_at + len(rc)] == rc)
            check(f'parse {hname} / {vname}', ok == 1 and got == h and cfg_ok, f'ok={ok} hash_n={r.hash_n} cfg_at={r.cfg_at}')
            for min_n in (0, 255 - 8 - 12 - 12):
                m = buf(area(raw))
                n = lib.tagmsg_canon(m, MAX, URL, r.hash_at, r.hash_n, min_n)
                body = h + b'.' * max(0, min_n - len(h))
                want = tlv(uri(body, first=1, last=1, short=False), long=True)
                r2 = Msg()
                ok2 = lib.tagmsg_parse(m, MAX, URL, ctypes.byref(r2))
                check(f'  canon min {min_n}', n == len(want) and bytes(m)[:n] == want and ok2 and
                      bytes(m)[r2.hash_at:r2.hash_at + r2.hash_n] == body and r2.cfg_at < 0, f'n={n} want {len(want)}')

    # the fob's own layout, as tag_head writes it, parses
    h = hashes['padded log']
    own = bytes([3, 0xff]) + (7 + 1 + len(URL) + len(h)).to_bytes(2, 'big') + bytes([0xC1, 1, 0, 0]) + \
          (1 + len(URL) + len(h)).to_bytes(2, 'big') + b'U\x04' + URL + h + b'\xfe'
    r = Msg()
    check("the fob's own message", lib.tagmsg_parse(buf(area(own)), MAX, URL, ctypes.byref(r)) == 1 and r.hash_at == 24 and r.hash_n == len(h))

    # too big for the area
    r = Msg()
    m = buf(area(tlv(uri(b'G' * 800, first=1, last=1))))
    ok = lib.tagmsg_parse(m, MAX, URL, ctypes.byref(r))
    check('canon refuses what does not fit', ok and lib.tagmsg_canon(m, 800, URL, r.hash_at, r.hash_n, 0) == 0)

    # a record whose length does not match its version is not taken as the settings
    for name, p in (('v2 header on 13 bytes', b'\x02' + rec()[1:]), ('v1 header on 15 bytes', b'\x01' + rec(version=2)[1:])):
        r = Msg()
        ok = lib.tagmsg_parse(buf(area(tlv(uri(b'GGA', first=1, last=0) + cfgrec(p, first=0, last=1)))), MAX, URL, ctypes.byref(r))
        check(f'parse: {name}', ok == 1 and r.cfg_at < 0, f'ok={ok} cfg_at={r.cfg_at}')

    # 4. refusals
    good = tlv(uri(b'GGA....', first=1, last=0) + cfgrec(rc, first=0, last=1))
    bad = {'cut short (TLV past the area)': (good[:40], 40),
           'TLV length past the records': (good[:1] + bytes([good[1] + 5]) + good[2:], MAX),
           'no last record': (tlv(uri(b'GGA', first=1, last=0)), MAX),
           'payload length past the end': (tlv(record(1, b'U', b'\x04' + URL, 1, 1)[:2] + b'\x40' + (b'\x04' + URL)), MAX),
           'chunked': (tlv(bytes([0xB1]) + uri(b'G', first=1, last=1)[1:]), MAX),
           'not an NDEF TLV': (b'\x05\x00' + good, MAX), 'blank tag': (b'', MAX)}
    for name, (raw, n) in bad.items():
        r = Msg()
        check(f'refuse: {name}', lib.tagmsg_parse(buf(area(raw)), n, URL, ctypes.byref(r)) == 0)
    r = Msg()
    other = tlv(record(1, b'U', b'\x04example.com/#GGA', 1, 1))
    check('another address: parses, no log', lib.tagmsg_parse(buf(area(other)), MAX, URL, ctypes.byref(r)) == 1 and r.hash_at < 0)

    print(f"\n{len(fails)} failure(s)" if fails else '\nall passed')
    sys.exit(1 if fails else 0)


main()
