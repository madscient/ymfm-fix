"""Compare TX81Z runs (run.sh) note by note.

usage: python judge.py <run dir> [...]

For each run: how many $08 writes carried operator bits (bits 6-3), how many
$14 writes and status reads with bit 5 there were. Then, for each key on
request of the firmware (a write of $20-$27 with bit 6 set): the delay until
the firmware keyed that channel on through $08 from its interrupt handler,
the delay until the sound rose above the level just before, and the level of
each side over the next 300 ms. The rise is coarse while other notes sound.
"""
import math
import struct
import sys


def load_wav(path):
    d = open(path, 'rb').read()
    pos = 12
    fmt = data = None
    while pos + 8 <= len(d):
        cid, size = d[pos:pos + 4], struct.unpack('<I', d[pos + 4:pos + 8])[0]
        if cid == b'fmt ':
            fmt = struct.unpack('<HHIIHH', d[pos + 8:pos + 24])
        elif cid == b'data':
            data = d[pos + 8:pos + 8 + size]
        pos += 8 + size + (size & 1)
    assert fmt and fmt[1] == 2 and fmt[5] == 16, fmt
    n = len(data) // 4
    s = struct.unpack('<%dh' % (2 * n), data[:4 * n])
    return fmt[2], s[0::2], s[1::2]


def db(x):
    return 20 * math.log10(x / 32768.0) if x > 0 else float('-inf')


def rms(a, i0, i1):
    seg = a[max(i0, 0):max(i1, 0)]
    return math.sqrt(sum(v * v for v in seg) / len(seg)) if seg else 0.0


def judge(run):
    writes, status = [], []
    for line in open(run + '/opzlog.txt'):
        p = line.split()
        if len(p) >= 3 and p[1] == 'W':
            writes.append((float(p[0]), int(p[2], 16), int(p[3], 16)))
        elif len(p) >= 3 and p[1] == 'S':
            status.append((float(p[0]), int(p[2], 16)))
    k08 = [w for w in writes if w[1] == 0x08]
    k08on = [w for w in k08 if w[2] & 0x78]
    print('== %s: $08 writes %d (with operator bits %d), $14 writes %d, status reads with bit 5 %d'
          % (run, len(k08), len(k08on), sum(1 for w in writes if w[1] == 0x14), sum(1 for s in status if s[1] & 0x20)))
    rate, left, right = load_wav(run + '/out.wav')
    step = rate // 1000
    print('   request  ch   $08 on after   sound after    L dB    R dB')
    for t, reg, val in writes:
        if not (0x20 <= reg <= 0x27 and val & 0x40):
            continue
        ch = reg & 7
        on = next((w for w in k08on if w[0] >= t and (w[2] & 7) == ch), None)
        i0 = int(t * rate)
        floor = max(rms(left, i0 - rate // 20, i0), rms(right, i0 - rate // 20, i0))
        rise = '-'
        for k in range(0, rate // 5, step):
            if max(rms(left, i0 + k, i0 + k + step), rms(right, i0 + k, i0 + k + step)) > max(4 * floor, 30):
                rise = '%d ms' % (k // step)
                break
        print('  %8.3f  %d  %13s  %12s  %6.1f  %6.1f' % (
            t, ch, '%.2f ms' % ((on[0] - t) * 1000) if on else '-', rise,
            db(rms(left, i0, i0 + int(0.3 * rate))), db(rms(right, i0, i0 + int(0.3 * rate)))))


if len(sys.argv) < 2:
    sys.exit(__doc__)
for r in sys.argv[1:]:
    judge(r.rstrip('/'))
