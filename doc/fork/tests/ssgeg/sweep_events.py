"""Run ssgeg_eg_cmp on one write list at several start offsets and summarise the key-on events.

usage: python sweep_events.py <ssgeg_eg_cmp> <writes.txt> <gap> <chan> <pre> [<pre> ...]
example (upstream #49, channel 3): python sweep_events.py ssgeg_eg_cmp.exe w49.txt 32 2 0 8 16 24 48 72

For each offset prints events.py's per-operator summary: key-on counts in each core and
how often the attack starts on a different side of 0x200.
"""
import os
import subprocess
import sys
import tempfile

sys.stdout.reconfigure(encoding="utf-8")
HERE = os.path.dirname(os.path.abspath(__file__))
exe, writes, gap, chan = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
with tempfile.TemporaryDirectory() as tmp:
    for pre in sys.argv[5:]:
        trace = os.path.join(tmp, "t_p%s.txt" % pre)
        r = subprocess.run([exe, writes, pre, gap, trace, chan], stdout=subprocess.DEVNULL, timeout=600)
        print("=== pre=%s gap=%s" % (pre, gap))
        if r.returncode:
            print("ssgeg_eg_cmp failed (%d)" % r.returncode)
            continue
        ev = subprocess.run([sys.executable, "-I", os.path.join(HERE, "events.py"), trace, "0,1,2,3"],
                            capture_output=True, text=True, encoding="utf-8")
        print("\n".join(l for l in ev.stdout.splitlines() if not l.startswith("  #")))
