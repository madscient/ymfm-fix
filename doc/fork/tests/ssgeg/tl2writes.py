"""Convert a FMEngineTest patch timeline (dev/hwtest/opzref/timeline.py: "ms reg val" per line, hex reg/val,
all port 0) into an ssgeg_eg_cmp input, so that ymfm and Nuked-OPN2 can render a real-chip test patch.

usage: python tl2writes.py <timeline.txt> <writes.txt> [clock]
  clock: the chip clock in Hz (default 8000000, the YM2608 of the OPNA patches)

Run ssgeg_eg_cmp with a write gap of 32 cycles. With a gap of 2, Nuked-OPN2's operators stayed in the attack
at 3FFh and never sounded (the writes made while it is busy are probably lost; not checked).
"""
import sys

src, dst = sys.argv[1], sys.argv[2]
clock = int(sys.argv[3]) if len(sys.argv) > 3 else 8000000
with open(src, encoding='ascii') as f, open(dst, 'w', encoding='ascii', newline='\n') as o:
    o.write(f'#clock {clock}\n#unit 1000\n')
    for line in f:
        t, r, v = line.split()
        o.write(f"{t} 0 {r} {v}\n")
