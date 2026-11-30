"""Compare two adpcmtest-style logs token by token after aligning lines.

Each token like R5F:48 / W00:08 / S08 / O10:80 / I08:00 is split into kind, value, status.
Differences are classified as:
  d6-only   : same kind and value, status differs only in bit 0x40
  other     : anything else
Lines that exist only on one side are reported separately.
"""
import sys
import difflib
import re

sys.stdout.reconfigure(encoding="utf-8")
TOK = re.compile(r"^([RWIO])([0-9A-F]{2}):([0-9A-F]{2})$|^S([0-9A-F]{2})$")


def load(p):
    t = open(p, "rb").read().decode("ascii", "replace").replace("\r\n", "\n")
    lines = [" ".join(l.split()) for l in t.split("\n")]
    while lines and lines[-1] == "":
        lines.pop()
    return lines


def classify(x, y):
    mx, my = TOK.match(x), TOK.match(y)
    if not mx or not my:
        return "other"
    if mx.group(4) is not None or my.group(4) is not None:
        if mx.group(4) is not None and my.group(4) is not None:
            sx, sy = int(mx.group(4), 16), int(my.group(4), 16)
            return "d6-only" if (sx ^ sy) == 0x40 else "other"
        return "other"
    kx, vx, sx = mx.group(1), mx.group(2), int(mx.group(3), 16)
    ky, vy, sy = my.group(1), my.group(2), int(my.group(3), 16)
    if kx != ky or vx != vy:
        return "other"
    if kx in "RW" and (sx ^ sy) == 0x40:
        return "d6-only"
    return "other"


a = load(sys.argv[1])
b = load(sys.argv[2])
sm = difflib.SequenceMatcher(a=a, b=b, autojunk=False)
counts = {"equal-tokens": 0, "d6-only": 0, "other": 0}
only_a, only_b = [], []
others = []
d6_bit_check = {"hw_d6_eq_databit6": 0, "hw_d6_ne_databit6": 0}
for tag, i1, i2, j1, j2 in sm.get_opcodes():
    if tag == "equal":
        for k in range(i1, i2):
            counts["equal-tokens"] += len(a[k].split())
        continue
    if tag == "replace" and (i2 - i1) == (j2 - j1):
        for k in range(i2 - i1):
            ta, tb = a[i1 + k].split(), b[j1 + k].split()
            if len(ta) != len(tb):
                others.append((i1 + k + 1, "token count differs"))
                continue
            for p, q in zip(ta, tb):
                if p == q:
                    counts["equal-tokens"] += 1
                    continue
                c = classify(p, q)
                counts[c] += 1
                if c == "other":
                    others.append((i1 + k + 1, p, q))
        continue
    for k in range(i1, i2):
        only_a.append((k + 1, a[k]))
    for k in range(j1, j2):
        only_b.append((k + 1, b[k]))

# On the B side (hardware log), check whether status D6 equals bit6 of the data just read (R tokens only)
for line in b:
    for t in line.split():
        m = TOK.match(t)
        if m and m.group(1) == "R":
            data, st = int(m.group(2), 16), int(m.group(3), 16)
            if bool(st & 0x40) == bool(data & 0x40):
                d6_bit_check["hw_d6_eq_databit6"] += 1
            else:
                d6_bit_check["hw_d6_ne_databit6"] += 1

print("tokens:", counts)
print("lines only in A:", only_a[:5], "count", len(only_a))
print("lines only in B:", only_b[:5], "count", len(only_b))
print("other diffs (first 10):", others[:10], "count", len(others))
print("B-side R tokens, status D6 vs data bit6:", d6_bit_check)
