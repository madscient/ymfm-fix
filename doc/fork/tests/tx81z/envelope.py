"""Show the level of TX81Z runs around given times, side by side.

usage: python envelope.py <time,...> <before,after,step in ms> <run dir> [...]

For each time (emulated seconds, as in opzlog.txt and judge.py), prints the
level of the left side (dB, RMS over 4 ms centred on the row) every step ms
from `before` ms before to `after` ms after, one column per run; * marks the
row of a $08 write with operator bits (the key on from the interrupt handler).
Meant for one sounding channel (the mono scene); with several notes the
levels beat.
"""
import math
import struct
import sys


def load(path):
    d = open(path, 'rb').read()
    pos = 12
    rate = data = None
    while pos + 8 <= len(d):
        cid, size = d[pos:pos + 4], struct.unpack('<I', d[pos + 4:pos + 8])[0]
        if cid == b'fmt ':
            rate = struct.unpack('<I', d[pos + 12:pos + 16])[0]
        elif cid == b'data':
            data = d[pos + 8:pos + 8 + size]
        pos += 8 + size + (size & 1)
    n = len(data) // 4
    return rate, struct.unpack('<%dh' % (2 * n), data[:4 * n])[0::2]


def keyons(run):
    out = []
    for line in open(run + '/opzlog.txt'):
        p = line.split()
        if len(p) >= 4 and p[1] == 'W' and p[2] == '08' and int(p[3], 16) & 0x78:
            out.append(float(p[0]))
    return out


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    times = [float(x) for x in sys.argv[1].split(',')]
    before, after, step = [float(x) for x in sys.argv[2].split(',')]
    runs = [r.rstrip('/') for r in sys.argv[3:]]
    waves = [load(r + '/out.wav') for r in runs]
    kons = [keyons(r) for r in runs]
    for t in times:
        print('== around %.4f s; dB per row; columns: %s' % (t, ' | '.join(runs)))
        ms = -before
        while ms <= after:
            row = []
            for (rate, left), ko in zip(waves, kons):
                c = int((t + ms / 1000.0) * rate)
                half = int(0.002 * rate)
                seg = left[max(c - half, 0):c + half]
                v = math.sqrt(sum(x * x for x in seg) / len(seg)) if seg else 0.0
                mark = '*' if any(abs(k - (t + ms / 1000.0)) <= step / 2000.0 for k in ko) else ' '
                row.append('%7.1f%s' % (20 * math.log10(v / 32768.0), mark) if v > 0 else '   -inf%s' % mark)
            print('  %+7.1f ms %s' % (ms, ' '.join(row)))
            ms += step


main()
