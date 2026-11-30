# Synthetic sequence for #50: one carrier (ch1 S1, ALG 7) keyed on with SSG-EG mode A,
# and at time `tchg` (samples after key-on) only the SSG-EG register is rewritten to mode B.
# Operator rates follow the module's wub1 operator (AR 31, DR 15, SL 15, RR 15).
# usage: gen50.py <out> <modeA> <modeB> <tchg> [dr] [hold]
import sys
out, ma, mb, tchg = sys.argv[1], int(sys.argv[2], 0), int(sys.argv[3], 0), int(sys.argv[4])
dr = int(sys.argv[5]) if len(sys.argv) > 5 else 15
hold = int(sys.argv[6]) if len(sys.argv) > 6 else 30000
w = []
def put(t, a, d): w.append((t, 0, a, d))
for a, d in ((0x22, 0), (0x27, 0), (0x28, 0x00), (0xB0, 0x07), (0xB4, 0xC0), (0xA4, 0x12), (0xA0, 0x69)):
    put(0, a, d)
for off, tl in ((0x0, 0x00), (0x4, 0x7f), (0x8, 0x7f), (0xC, 0x7f)):
    put(0, 0x30 + off, 0x01); put(0, 0x40 + off, tl); put(0, 0x50 + off, 0x1f)
    put(0, 0x60 + off, dr); put(0, 0x70 + off, 0x00); put(0, 0x80 + off, 0xFF)
    put(0, 0x90 + off, ma if off == 0 else 0)
t0 = 200
put(t0, 0x28, 0x10)
put(t0 + tchg, 0x90, mb)
put(t0 + hold, 0x28, 0x00)
with open(out, "w") as f:
    f.write("#clock 7670454\n#unit 0\n")
    for t, p, a, d in w:
        f.write("%d %d %02x %02x\n" % (t, p, a, d))
