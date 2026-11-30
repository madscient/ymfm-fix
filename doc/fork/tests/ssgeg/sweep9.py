"""Upstream #9 synthetic sweep.

For each (pre_cycles, gap), generate the gen9.py sequence, run ssgeg_eg_cmp on it and
record, for every repetition, where the re-key-on attack of S1 starts in each core:
'L' = below 0x200 (key-on before the release crossed 0x200),
'H' = at or above 0x200 (the release had crossed and was snapped to 0x3ff).

usage: python sweep9.py <ssgeg_eg_cmp> <ssg> <ar> <rr> <toff> <gapmin> <gapmax> <reps> <period> <cmpgap> <pre,...> [ypre]
example: python sweep9.py ssgeg_eg_cmp.exe 0x0c 24 11 118 5 20 6 4000 32 0,24,48
"""
import os
import re
import subprocess
import sys
import tempfile

sys.stdout.reconfigure(encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
exe, ssg, ar, rr, toff = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5]
gmin, gmax, reps, period, cgap = int(sys.argv[6]), int(sys.argv[7]), sys.argv[8], sys.argv[9], sys.argv[10]
pres = [int(p) for p in sys.argv[11].split(",")]
ypre = sys.argv[12] if len(sys.argv) > 12 else "0"
cell = re.compile(r"Y (.)(...)(.)(...) N (.)(...)(.)(...)")
diffs = 0
total = 0
table = {}
with tempfile.TemporaryDirectory() as tmp:
    wpath = os.path.join(tmp, "w9.txt")
    tpath = os.path.join(tmp, "t9.txt")
    for pre in pres:
        for g in range(gmin, gmax + 1):
            subprocess.run([sys.executable, "-I", os.path.join(HERE, "gen9.py"), wpath, ssg, ar, rr, toff, str(g), reps, period], check=True)
            subprocess.run([exe, wpath, str(pre), cgap, tpath, "0", "0", "", ypre], check=True, stdout=subprocess.DEVNULL, timeout=120)
            cls = {0: [], 1: []}
            prev = None
            for line in open(tpath):
                c = cell.search(line.split("|")[1]).groups()
                cur = ((c[0], int(c[1], 16)), (c[4], int(c[5], 16)))
                if prev:
                    for e in (0, 1):
                        if prev[e][0] == "R" and cur[e][0] != "R":
                            cls[e].append(prev[e][1])
                prev = cur
            # key-on events alternate: first key-on of a repetition (from 0x3ff), then the re-key-on
            ys = "".join("L" if v < 0x200 else "H" for v in cls[0][1::2])
            ns = "".join("L" if v < 0x200 else "H" for v in cls[1][1::2])
            table[(pre, g)] = (ys, ns)
            total += len(ys)
            diffs += sum(1 for a, b in zip(ys, ns) if a != b) + abs(len(ys) - len(ns))
print("rows: pre(cycles) gap(samples)  ymfm | nuked   (one letter per repetition)")
for pre in pres:
    print("pre=%d" % pre)
    for g in range(gmin, gmax + 1):
        ys, ns = table[(pre, g)]
        print("  gap %2d  %s | %s%s" % (g, ys, ns, "" if ys == ns else "   <>"))
print("repetitions compared %d, differing %d" % (total, diffs))
