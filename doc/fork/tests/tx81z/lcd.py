"""Show what the TX81Z firmware puts on its LCD during a run.

usage: python lcd.py <opzlog.txt>

Rebuilds the two 16-character lines of the HD44780 from the L lines of the log
and prints them whenever they have stayed changed for 0.3 s (the firmware
writes one character at a time).
"""
import sys
ram = [32] * 0x80
addr = 0
shown = None
pending = None
pending_t = 0.0


def view():
    return (''.join(chr(c) if 32 <= c < 127 else '.' for c in ram[0x00:0x10]) + ' | ' +
            ''.join(chr(c) if 32 <= c < 127 else '.' for c in ram[0x40:0x50]))


if len(sys.argv) < 2:
    sys.exit(__doc__)
for line in open(sys.argv[1]):
    p = line.split()
    if len(p) < 4 or p[1] != 'L':
        continue
    t, reg, val = float(p[0]), int(p[2]), int(p[3], 16)
    if pending is not None and t - pending_t > 0.3 and pending != shown:
        print('%8.2f  %s' % (pending_t, pending))
        shown = pending
    if reg == 0:
        if val & 0x80:
            addr = val & 0x7f
        elif val == 0x01:
            ram = [32] * 0x80
            addr = 0
    else:
        ram[addr & 0x7f] = val
        addr += 1
    pending = view()
    pending_t = t
if pending is not None and pending != shown:
    print('%8.2f  %s' % (pending_t, pending))
