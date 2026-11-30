# Summarise S1 of a #50 trace: fraction of samples (in windows before/after the register change)
# where the inversion flag differs between cores, and where the effective attenuation differs by > 64.
import sys, re
sys.stdout.reconfigure(encoding="utf-8")
cell = re.compile(r"Y (.)(...)(.)(...) N (.)(...)(.)(...)")
tchg = int(sys.argv[2]) + 200
rows = []
for line in open(sys.argv[1]):
    c = cell.search(line.split("|")[1]).groups()
    rows.append((int(line[:8]), c[2] == "~", int(c[3], 16), c[6] == "~", int(c[7], 16), c[0], c[4]))
# expand change-compressed rows to per-sample
per = []
for i, r in enumerate(rows):
    end = rows[i + 1][0] if i + 1 < len(rows) else r[0] + 1
    for s in range(r[0], end): per.append((s,) + r[1:])
def stats(a, b):
    seg = [x for x in per if a <= x[0] < b]
    if not seg: return "empty"
    inv = sum(1 for x in seg if x[1] != x[3]); big = sum(1 for x in seg if abs(x[2] - x[4]) > 64)
    yi = sum(1 for x in seg if x[1]); ni = sum(1 for x in seg if x[3])
    return "samples %6d  inv differs %5.1f%%  |eff diff|>64 %5.1f%%  (ymfm inverted %5.1f%%, nuked inverted %5.1f%%)" % (
        len(seg), 100.0 * inv / len(seg), 100.0 * big / len(seg), 100.0 * yi / len(seg), 100.0 * ni / len(seg))
print("before change:", stats(260, tchg))
print("after change :", stats(tchg + 10, tchg + 20000))
