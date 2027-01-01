"""Write an ssgeg_eg_cmp input with random notes on the four operators of channel 1.

usage: python gen_rand.py <out.txt> <seed> <ssg 0|1> <rewrite 0|1> [notes]
  Each note: random D1R, D2R, SL and RR for each operator (AR 31), key on for 120 ms and off for 60 ms.
  ssg: every operator gets a random SSG-EG mode (8 to 15) as well; otherwise SSG-EG is off.
  rewrite: three times in each note, one operator gets another SL.
Compare the cores with: ssgeg_eg_cmp <out.txt> 0 32 - 0 (|diff|>64 counts the samples where the envelopes
are more than 6 dB apart).
"""
import random
import sys

out, seed, ssg, rewrite = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
notes = int(sys.argv[5]) if len(sys.argv) > 5 else 40
r = random.Random(seed)
w = []


def reg(t, a, v):
    w.append((t, a, v))


for a, v in ((0x22, 0), (0x27, 0), (0x28, 0), (0x2B, 0), (0xB0, 7), (0xB4, 0xC0), (0xA4, 0x1E), (0xA0, 0x15)):
    reg(0, a, v)
t = 20
for _ in range(notes):
    rr = [r.randrange(6, 16) for _ in range(4)]
    for i, o in enumerate((0x0, 0x8, 0x4, 0xC)):
        reg(t, 0x30 + o, 1)
        reg(t, 0x40 + o, 0x10)
        reg(t, 0x50 + o, 31)
        reg(t, 0x60 + o, r.randrange(8, 32))
        reg(t, 0x70 + o, r.choice((0, 0, r.randrange(0, 20))))
        reg(t, 0x80 + o, r.randrange(0, 16) << 4 | rr[i])
        reg(t, 0x90 + o, r.randrange(8, 16) if ssg else 0)
    reg(t + 5, 0x28, 0xF0)
    if rewrite:
        for k in range(3):
            i = r.randrange(4)
            reg(t + 15 + 35 * k + r.randrange(0, 30), 0x80 + (0x0, 0x8, 0x4, 0xC)[i], r.randrange(0, 16) << 4 | rr[i])
    reg(t + 125, 0x28, 0x00)
    t += 185
with open(out, 'w', encoding='ascii', newline='\n') as f:
    f.write('#clock 8000000\n#unit 1000\n')
    for tt, a, v in w:
        f.write(f"{tt} 0 {a:x} {v:x}\n")
