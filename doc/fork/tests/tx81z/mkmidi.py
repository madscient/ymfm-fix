"""Write a test MIDI file for the TX81Z.

usage: python mkmidi.py <out.mid> [--scene notes|steal|mono] [--start SECONDS]

All scenes set volume and expression to 127 on the 16 channels, then play on
channel 1 from --start (file time):
  notes  four single notes, a four-note chord and twelve fast repeats of one
         note (default start 4.0)
  steal  note 60 held and struck twice more without a note off (poly mode
         gives each strike a free channel), released; then eight held notes
         and a ninth, which takes a sounding channel (default start 4.0)
  mono   for mono mode: note 60 held and released, note 62 struck 0.05 s
         later, during the release, and released; note 64 struck at the tick
         of that release (default start 9.0, after panel_mono_rr5.lua)
MAME's midiin starts a MIDI file 10 s after the machine starts, and played the
file at half speed in the runs recorded in plan.md, so a note at file time t
comes at about 10 + 2t s. The default starts leave time for the panel presses.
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


def on(t, note):
    return (t, bytes([0x90, note, 100]))


def off(t, note):
    return (t, bytes([0x80, note, 0]))


def notes(t):
    ev = []
    for note in (60, 64, 67, 72):
        ev += [on(t, note), off(t + 0.5, note)]
        t += 1.0
    for note in (60, 64, 67, 71):
        ev += [on(t, note), off(t + 1.0, note)]
    t += 2.0
    for k in range(12):
        ev += [on(t + 0.1 * k, 62), off(t + 0.1 * k + 0.05, 62)]
    return ev


def steal(t):
    ev = [on(t, 60), on(t + 1.0, 60), on(t + 2.0, 60), off(t + 3.0, 60)]
    held = (48, 50, 52, 53, 55, 57, 59, 62)
    ev += [on(t + 4.0 + 0.05 * k, n) for k, n in enumerate(held)]
    ev.append(on(t + 5.5, 64))
    ev += [off(t + 6.5, n) for n in held + (64,)]
    return ev


def mono(t):
    return [on(t, 60), off(t + 1.0, 60), on(t + 1.05, 62), off(t + 2.0, 62), on(t + 2.0, 64), off(t + 3.0, 64)]


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    args = sys.argv[2:]
    scene = args[args.index('--scene') + 1] if '--scene' in args else 'notes'
    scenes = {'notes': (notes, 4.0), 'steal': (steal, 4.0), 'mono': (mono, 9.0)}
    if scene not in scenes:
        sys.exit(__doc__)
    make, start = scenes[scene]
    if '--start' in args:
        start = float(args[args.index('--start') + 1])
    events = []
    for c in range(16):
        events.append((0.05, bytes([0xb0 | c, 7, 127])))
        events.append((0.05, bytes([0xb0 | c, 11, 127])))
    events += make(start)
    # a stable sort keeps a note off before a note on at the same tick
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
    print('%s: %d events, last at %.1f s of the file' % (scene, len(events), events[-1][0]))


main()
