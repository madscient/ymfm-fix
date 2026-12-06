"""Write the test MIDI file for the TX81Z.

usage: python mkmidi.py <out.mid> [--start SECONDS]

Volume and expression at 127 on all 16 channels, then on channel 1: four
single notes, a four-note chord and twelve fast repeats of one note. MAME's
midiin starts a MIDI file 10 s after the machine starts, and played the file at
half speed in the runs recorded in plan.md, so a note at file time t comes at
about 10 + 2t s. --start (default 4.0) leaves time for the panel presses of
panel_cfg.lua before the first note.
"""
import struct
import sys


def vlq(n):
    b = [n & 0x7f]
    n >>= 7
    while n:
        b.append(0x80 | (n & 0x7f))
        n >>= 7
    return bytes(reversed(b))


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    t = 4.0
    if '--start' in sys.argv:
        t = float(sys.argv[sys.argv.index('--start') + 1])
    events = []  # (seconds, message)
    for c in range(16):
        events.append((0.05, bytes([0xb0 | c, 7, 127])))
        events.append((0.05, bytes([0xb0 | c, 11, 127])))
    for note in (60, 64, 67, 72):
        events.append((t, bytes([0x90, note, 100])))
        events.append((t + 0.5, bytes([0x80, note, 0])))
        t += 1.0
    for note in (60, 64, 67, 71):
        events.append((t, bytes([0x90, note, 100])))
        events.append((t + 1.0, bytes([0x80, note, 0])))
    t += 2.0
    for k in range(12):
        events.append((t + 0.1 * k, bytes([0x90, 62, 100])))
        events.append((t + 0.1 * k + 0.05, bytes([0x80, 62, 0])))
    events.sort(key=lambda e: e[0])
    track = b''
    last = 0
    for tm, data in events:
        tick = int(round(tm * 960))  # 480 per quarter at 120 bpm
        track += vlq(tick - last) + data
        last = tick
    track += vlq(960) + b'\xff\x2f\x00'
    smf = b'MThd' + struct.pack('>IHHH', 6, 0, 1, 480) + b'MTrk' + struct.pack('>I', len(track)) + track
    open(sys.argv[1], 'wb').write(smf)
    print('%d events, last at %.1f s of the file' % (len(events), events[-1][0]))


main()
