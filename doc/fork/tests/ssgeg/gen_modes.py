"""Write an ssgeg_eg_cmp input that plays one SSG-EG mode on the carrier (S4) of channel 1.

usage: python gen_modes.py <mode 8-15> <ar> <dr> <out.txt> [rewrite]
  Key on for 300 ms and off for 100 ms, four times, at block 3 (KSR adds 1 with KS 0), SL 15, RR 15.
  rewrite: an SSG-EG value written 150 ms into each note (the mode is written again before each key on).
Compare the cores with: ssgeg_eg_cmp <out.txt> 0 32 - 0 (the line for op S4 counts the samples where the
effective envelope of ymfm and Nuked-OPN2 differ, at the best lag).
"""
import sys

mode, ar, dr, out = int(sys.argv[1], 0), int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
rewrite = int(sys.argv[5], 0) if len(sys.argv) > 5 else None
w = []


def reg(t, r, v):
    w.append((t, r, v))


reg(0, 0x22, 0x00)
reg(0, 0x27, 0x00)
reg(0, 0x2B, 0x00)
reg(0, 0xB0, 0x07)
reg(0, 0xB4, 0xC0)
for o in (0x00, 0x04, 0x08):
    reg(0, 0x40 + o, 0x7F)
    reg(0, 0x50 + o, 0x1F)
    reg(0, 0x80 + o, 0x0F)
reg(0, 0x3C, 0x01)
reg(0, 0x4C, 0x10)
reg(0, 0x5C, ar)
reg(0, 0x6C, dr)
reg(0, 0x7C, 0x00)
reg(0, 0x8C, 0xFF)
reg(0, 0xA4, (3 << 3) | (1557 >> 8))
reg(0, 0xA0, 1557 & 0xFF)
t = 20
for _ in range(4):
    reg(t, 0x9C, mode)
    reg(t + 5, 0x28, 0x80)
    if rewrite is not None:
        reg(t + 155, 0x9C, rewrite)
    reg(t + 305, 0x28, 0x00)
    t += 400
with open(out, 'w', encoding='ascii', newline='\n') as f:
    f.write('#clock 8000000\n#unit 1000\n')
    for tt, r, v in w:
        f.write(f"{tt} 0 {r:x} {v:x}\n")
