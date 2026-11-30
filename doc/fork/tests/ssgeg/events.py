# Key-on events per operator from a cmp.exe trace.
# A key-on event = state goes from R to A.  For each engine record the raw level and
# inversion flag on the last sample before the key-off (the held level), and the raw
# level on the first attack sample.  Events of the two engines are paired by order.
import sys, re
sys.stdout.reconfigure(encoding="utf-8")
path = sys.argv[1]
ops = [int(x) for x in sys.argv[2].split(",")] if len(sys.argv) > 2 else [0, 1, 2, 3]
verbose = len(sys.argv) > 3
cell = re.compile(r"Y (.)(...)(.)(...) N (.)(...)(.)(...)")

def parse(line):
    s = int(line[:8])
    cells = line[8:].split("|")[1:]
    out = []
    for c in cells:
        m = cell.search(c)
        ys, ya, yi, ye, ns, na, ni, ne = m.groups()
        out.append(((ys, int(ya, 16), yi == "~"), (ns, int(na, 16), ni == "~")))
    return s, out

ev = {(k, e): [] for k in range(4) for e in (0, 1)}
prev = None
held = {(k, e): None for k in range(4) for e in (0, 1)}
with open(path, encoding="utf-8") as f:
    for line in f:
        s, cur = parse(line)
        if prev is not None:
            for k in range(4):
                for e in (0, 1):
                    st, lv, inv = cur[k][e]
                    pst, plv, pinv = prev[k][e]
                    if pst != "R" and st == "R":
                        held[(k, e)] = (plv, pinv, pst)
                    if pst == "R" and st != "R":
                        ev[(k, e)].append((s, held[(k, e)], plv, lv, inv))
        prev = cur

for k in ops:
    a, b = ev[(k, 0)], ev[(k, 1)]
    print("S%d key-on events: ymfm %d nuked %d" % (k + 1, len(a), len(b)))
    diff = 0
    for i in range(max(len(a), len(b))):
        def fmt(x):
            if x is None: return "-" * 38
            s, h, plv, lv, inv = x
            hs = "%s%03x%s" % (h[2], h[0], "~" if h[1] else " ") if h else "----"
            return "%8d held %s from %03x" % (s, hs, plv)
        x = a[i] if i < len(a) else None
        y = b[i] if i < len(b) else None
        cls = lambda e: None if e is None else ("high" if e[2] >= 0x200 else "low")
        mark = "" if cls(x) == cls(y) else "  <-- start level class differs"
        if mark: diff += 1
        if verbose or mark:
            print("  #%3d Y %s | N %s%s" % (i, fmt(x), fmt(y), mark))
    print("  events with different attack start class (>=0x200 or <0x200): %d" % diff)
    for e, name in ((a, "ymfm"), (b, "nuked")):
        hist = {}
        for x in e:
            if x[1] is None: continue
            key = "%s%03x%s->%s" % (x[1][2], x[1][0], "~" if x[1][1] else "", "high" if x[2] >= 0x200 else "low")
            hist[key] = hist.get(key, 0) + 1
        print("  %s held-level -> start class: %s" % (name, sorted(hist.items())))
    import os
    if os.environ.get("EVCSV"):
        # note index = key-on index - 1 (the held level belongs to the note before the key-off)
        with open(os.environ["EVCSV"] + "_S%d.csv" % (k + 1), "w") as w:
            w.write("note,ymfm_held,nuked_held\n")
            for i in range(1, min(len(a), len(b))):
                w.write("%d,%d,%d\n" % (i - 1, a[i][1][0] if a[i][1] else -1, b[i][1][0] if b[i][1] else -1))
