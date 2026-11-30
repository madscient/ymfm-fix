"""Run an opna-analyze test script against rsopna_shim.exe instead of the serial device.

usage: python -I run_hyano.py <opna-analyze/test dir> <test.py> <rsopna_shim executable> [shim args...]

hyano's RsOPNA.py is loaded unchanged; only `serial` is replaced by a pipe to the
shim, poll_stat() is turned into "9,<ms>" (elapsed time), and time.sleep is a no-op.
"""
import importlib.util
import os
import runpy
import subprocess
import sys
import time
import types

sys.stdout.reconfigure(encoding="utf-8", newline="\n")
testdir, script, shim = sys.argv[1], sys.argv[2], sys.argv[3]
shim_args = sys.argv[4:]


class PipeSerial:
    def __init__(self, *args, **kwargs):
        self.p = subprocess.Popen([shim] + shim_args, stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def write(self, b):
        self.p.stdin.write(b.replace(b"\r", b"\n"))
        self.p.stdin.flush()
        return len(b)

    def read(self, n):
        b = self.p.stdout.read(n)
        if not b:
            raise RuntimeError("shim exited")
        return b

    def close(self):
        try:
            self.p.stdin.write(b"99\n")
            self.p.stdin.flush()
            self.p.stdin.close()
        except Exception:
            pass
        self.p.wait(timeout=30)


serial_stub = types.ModuleType("serial")
serial_stub.Serial = PipeSerial
sys.modules["serial"] = serial_stub

spec = importlib.util.spec_from_file_location("RsOPNA", os.path.join(testdir, "RsOPNA.py"))
mod = importlib.util.module_from_spec(spec)
sys.modules["RsOPNA"] = mod
spec.loader.exec_module(mod)

opened = []
orig_open = mod.RsOPNA.open


def fake_open(self):
    orig_open(self)
    opened.append(self)


def fake_poll_stat(self, wt):
    self.send("9,{:d}\r".format(int(round(wt * 1000))))
    return self


mod.RsOPNA.open = fake_open
mod.RsOPNA.poll_stat = fake_poll_stat
time.sleep = lambda *_: None

try:
    runpy.run_path(os.path.join(testdir, script), run_name="__main__")
finally:
    sys.stdout.flush()
    for rs in opened:
        rs.ser.close()
