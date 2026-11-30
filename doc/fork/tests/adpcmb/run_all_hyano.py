"""Run every opna-analyze test/mem_rw*.py through rsopna_shim and compare with the logs.

usage: python run_all_hyano.py <opna-analyze clone> <out dir> NAME=<rsopna_shim> [NAME=<rsopna_shim> ...] [-- shim args...]

Each NAME is one build of rsopna_shim (for example one per ymfm version). Writes
<out dir>/<NAME>/<test>.txt and prints, per test and build, the comparison with
log/<test>_mden/<test>.txt: OK when nothing differs except status bit 6 (0x40),
which the hardware logs carry over from the data just read.
"""
import os
import re
import subprocess
import sys

sys.stdout.reconfigure(encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
args = sys.argv[1:]
shim_args = []
if "--" in args:
    k = args.index("--")
    args, shim_args = args[:k], args[k + 1:]
if len(args) < 3:
    sys.exit(__doc__)
hyano, outdir = os.path.abspath(args[0]), os.path.abspath(args[1])
builds = [a.split("=", 1) for a in args[2:]]
T = os.path.join(hyano, "test")
L = os.path.join(hyano, "log")
tests = sorted([f[:-3] for f in os.listdir(T) if re.match(r"mem_rw\d*\.py$", f)], key=lambda s: int(s[6:] or 0))

rows = []
for t in tests:
    hw = os.path.join(L, t + "_mden", t + ".txt")
    row = [t]
    for name, shim in builds:
        od = os.path.join(outdir, name)
        os.makedirs(od, exist_ok=True)
        outp = os.path.join(od, t + ".txt")
        errp = os.path.join(od, t + ".err")
        with open(outp, "wb") as fo, open(errp, "wb") as fe:
            try:
                r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "run_hyano.py"), T, t + ".py",
                                    os.path.abspath(shim)] + shim_args, stdout=fo, stderr=fe, timeout=300)
                ec = r.returncode
            except subprocess.TimeoutExpired:
                ec = "timeout"
        if not os.path.exists(hw):
            row.append("no log")
            continue
        c = subprocess.run([sys.executable, "-I", os.path.join(HERE, "classify_diff.py"), outp, hw],
                           capture_output=True, text=True, encoding="utf-8")
        m = re.search(r"'equal-tokens': (\d+), 'd6-only': (\d+), 'other': (\d+)", c.stdout)
        la = re.search(r"lines only in A: .* count (\d+)", c.stdout)
        lb = re.search(r"lines only in B: .* count (\d+)", c.stdout)
        if m:
            eq, d6, other = map(int, m.groups())
            ok = other == 0 and la and la.group(1) == "0" and lb and lb.group(1) == "0"
            row.append("%s eq=%d d6=%d other=%d onlyA=%s onlyB=%s" % (
                "OK" if ok else "NG", eq, d6, other, la.group(1) if la else "?", lb.group(1) if lb else "?"))
        else:
            row.append("exit=%s compare-failed" % ec)
    rows.append(row)

print("test      | " + " | ".join(n for n, _ in builds))
for r in rows:
    print("%-9s | %s" % (r[0], " | ".join(r[1:])))
