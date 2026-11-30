# Synthetic sequence for #9 (author's description): one carrier with an inverted SSG-EG
# mode keyed on; key-off near the end of the attack; key-on again after `gap` samples.
# The pattern is repeated `reps` times, `period` samples apart.  Times are chip samples (#unit 0).
# usage: gen9.py <out> <ssg> <ar> <rr> <toff> <gap> [reps] [period]
import sys
out, ssg, ar, rr, toff, gap = sys.argv[1], int(sys.argv[2], 0), int(sys.argv[3]), int(sys.argv[4]), int(sys.argv[5]), int(sys.argv[6])
reps = int(sys.argv[7]) if len(sys.argv) > 7 else 8
period = int(sys.argv[8]) if len(sys.argv) > 8 else 4000
w = []
def put(t, a, d): w.append((t, 0, a, d))
t = 0
for a, d in ((0x22, 0), (0x27, 0), (0x28, 0x00), (0xB0, 0x07), (0xB4, 0xC0), (0xA4, 0x22), (0xA0, 0x69)):
    put(t, a, d)
for off, tl in ((0x0, 0x00), (0x4, 0x7f), (0x8, 0x7f), (0xC, 0x7f)):
    put(t, 0x30 + off, 0x01); put(t, 0x40 + off, tl)
    put(t, 0x50 + off, ar & 0x1f); put(t, 0x60 + off, 0x05); put(t, 0x70 + off, 0x00)
    put(t, 0x80 + off, 0xF0 | (rr & 0x0f)); put(t, 0x90 + off, ssg if off == 0 else 0)
start = 200
for k in range(reps):
    t0 = start + k * period
    put(t0, 0x28, 0x10)              # S1 on
    put(t0 + toff, 0x28, 0x00)       # S1 off
    put(t0 + toff + gap, 0x28, 0x10) # S1 on again
    put(t0 + period - 400, 0x28, 0x00)
with open(out, "w") as f:
    f.write("#clock 7670454\n#unit 0\n")
    for t, p, a, d in w:
        f.write("%d %d %02x %02x\n" % (t, p, a, d))
