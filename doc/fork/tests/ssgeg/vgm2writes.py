"""Convert the YM2612 writes of a .vgm / .vgz into the input of ssgeg_eg_cmp.

usage: python vgm2writes.py <in.vgm|in.vgz> <out.txt>

Output: "#clock <YM2612 clock>", "#unit 44100", then "<time> <port> <addr> <data>"
(time in vgm samples, addr/data hex). Only commands 0x52/0x53 are kept; the other
commands are skipped by their length so that the timing stays right.
"""
import gzip
import struct
import sys

raw = open(sys.argv[1], "rb").read()
if raw[:2] == b"\x1f\x8b":
    raw = gzip.decompress(raw)
if raw[:4] != b"Vgm ":
    sys.exit("not a vgm file")
u32 = lambda o: struct.unpack_from("<I", raw, o)[0]
ver = u32(8)
clock = u32(0x2c) & 0x3fffffff
if not clock:
    sys.exit("no YM2612 in this vgm")
p = 0x40 if ver < 0x150 else 0x34 + u32(0x34)
t = 0
out = ["#clock %d" % clock, "#unit 44100"]
while p < len(raw):
    c = raw[p]
    if c in (0x52, 0x53):
        out.append("%8d %d %02x %02x" % (t, c - 0x52, raw[p + 1], raw[p + 2]))
        p += 3
    elif c == 0x61:
        t += struct.unpack_from("<H", raw, p + 1)[0]
        p += 3
    elif c == 0x62:
        t += 735
        p += 1
    elif c == 0x63:
        t += 882
        p += 1
    elif 0x70 <= c <= 0x7f:
        t += (c & 15) + 1
        p += 1
    elif 0x80 <= c <= 0x8f:
        t += c & 15
        p += 1
    elif c == 0x66:
        break
    elif c == 0x67:
        p += 7 + u32(p + 3)
    elif c in (0x4f, 0x50, 0x94):
        p += 2
    elif c == 0xe0:
        p += 5
    elif c in (0x90, 0x91, 0x95):
        p += 5
    elif c == 0x92:
        p += 6
    elif c == 0x93:
        p += 11
    else:
        sys.exit("unknown vgm command %02x at %x" % (c, p))
with open(sys.argv[2], "w", newline="\n") as f:
    f.write("\n".join(out) + "\n")
print("%d writes, %d samples" % (len(out) - 2, t))
