#!/usr/bin/env python3
"""Decode the dosimeter log that the rev B fob keeps in its NFC tag (see tag_log_* in b1/dbfob_b1.c).

The fob prints the log at power-on, one `taglog NN: 16 hex bytes` line per tag block:

    cd b1 && make flash PRINTF=debug && make monitor | tee night.txt    # Ctrl-C after `taglog end`
    python3 ../tools/tag_log.py night.txt [--bin night.bin] [dose_log.py's options: --all, --svg ...]

The log is in the tag, so flashing the debug build to read it does not lose it. This script
collects the blocks into the same binary layout as rev A's flash log and hands it to dose_log.py.
"""
import os, re, subprocess, sys, tempfile

FIRST_BLOCK = 3


def blocks(text):
    """The last complete dump in the text: {block number: 16 bytes}."""
    out, cur = {}, {}
    for line in text.splitlines():
        m = re.match(r'\s*taglog ([0-9a-f]{2}):((?: [0-9a-f]{2}){16})\s*$', line)
        if m:
            cur[int(m.group(1), 16)] = bytes.fromhex(m.group(2).replace(' ', ''))
        elif line.strip() == 'taglog end':
            if cur:
                out = cur
            cur = {}
    return out or cur


def main():
    args = sys.argv[1:]
    if not args or args[0].startswith('-'):
        sys.exit(__doc__)
    keep = None
    if '--bin' in args:
        i = args.index('--bin')
        keep = args[i + 1]
        del args[i:i + 2]
    text = open(args[0], errors='replace').read()
    if 'taglog: empty' in text and 'taglog 03:' not in text:
        sys.exit('the tag holds no log')
    b = blocks(text)
    if FIRST_BLOCK not in b:
        sys.exit('no `taglog` lines found: capture the monitor from power-on to `taglog end`')
    data = bytearray()
    n = FIRST_BLOCK
    while n in b:
        data += b[n]
        n += 1
    data += b'\xff' * 16                                   # never-written blocks are not printed
    path = keep or tempfile.mkstemp(suffix='.bin')[1]
    open(path, 'wb').write(data)
    try:
        tool = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'dose_log.py')
        sys.exit(subprocess.call([sys.executable, tool, path] + args[1:]))
    finally:
        if not keep:
            os.unlink(path)


if __name__ == '__main__':
    main()
