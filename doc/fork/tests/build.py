"""Build one comparison tool against ymfm and, where it needs one, a reference implementation.

usage: python build.py <tool> [--ymfm DIR] [--out DIR] [--ref NAME=DIR ...]
       python build.py --list

--ymfm  ymfm's src directory (default: src/ of this repository). Point it at another
        checkout to run the same tool against another version of ymfm.
--out   output directory (default: <temp>/ymfm-fork-tests/<tool>)
--ref   location of a reference implementation clone; the same names are also read
        from the environment (NUKED_OPN2_DIR, NUKED_OPM_DIR, NUKED_OPL2_DIR, NUKED_OPL3_DIR,
        NUKED_OPLL_DIR, YM2414_LLE_DIR, YM3812_LLE_DIR, YMF262_LLE_DIR)

The reference implementations are licensed under the GPL or the LGPL and are not part
of this repository; they are compiled from the given clone. Every C++ translation unit
gets common/nodialog.h force-included and NDEBUG defined, so a failed assert or a crash
is reported on stderr instead of in a dialog.
Windows: MSVC is found with vswhere (or set VCVARS64 to vcvars64.bat, or run from a
developer prompt). Elsewhere: c++ and cc from PATH.
"""
import argparse
import locale
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
COMMON = os.path.join(HERE, "common")
REPO_SRC = os.path.normpath(os.path.join(HERE, "..", "..", "..", "src"))

OPN = ["ymfm_adpcm.cpp", "ymfm_opn.cpp", "ymfm_ssg.cpp"]
OPL = ["ymfm_adpcm.cpp", "ymfm_opl.cpp", "ymfm_pcm.cpp"]

# tool: (sources under doc/fork/tests, ymfm sources, {reference: [C files]})
TOOLS = {
    "opn2_port_cmp": (["opn2/port_cmp.cpp"], OPN, {"NUKED_OPN2_DIR": ["ym3438.c"]}),
    "ssgeg_eg_cmp": (["ssgeg/eg_cmp.cpp"], OPN, {"NUKED_OPN2_DIR": ["ym3438.c"]}),
    "opm_timer_cmp": (["timer/opm_cmp.cpp"], ["ymfm_opm.cpp"], {"NUKED_OPM_DIR": ["opm.c"]}),
    "opz_timer_cmp": (["timer/opz_cmp.cpp"], ["ymfm_opz.cpp"], {"YM2414_LLE_DIR": ["opz_lle.c"]}),
    "opp_cmp": (["opm/opp_cmp.cpp"], ["ymfm_opm.cpp"], {"NUKED_OPM_DIR": ["opm.c"]}),
    "opm_lfo_cmp": (["opm/lfo_cmp.cpp"], ["ymfm_opm.cpp"], {"NUKED_OPM_DIR": ["opm.c"]}),
    "opm_sum_cmp": (["opm/sum_cmp.cpp"], ["ymfm_opm.cpp", "ymfm_opz.cpp"], {"NUKED_OPM_DIR": ["opm.c"]}),
    "opl_timer_cmp": (["timer/opl_cmp.cpp"], OPL, {"NUKED_OPL2_DIR": ["opl2.c"]}),
    "csm_cmp": (["csm/csm_cmp.cpp", "csm/csm_refs.cpp"], OPL + ["ymfm_opn.cpp", "ymfm_ssg.cpp", "ymfm_opm.cpp"],
                {"NUKED_OPN2_DIR": ["ym3438.c"], "NUKED_OPM_DIR": ["opm.c"], "NUKED_OPL2_DIR": ["opl2.c"]}),
    "eg_decay_cmp": (["eg/decay_cmp.cpp", "eg/refs.cpp"], OPL + ["ymfm_opn.cpp", "ymfm_ssg.cpp", "ymfm_opm.cpp", "ymfm_opz.cpp"],
                     {"NUKED_OPN2_DIR": ["ym3438.c"], "NUKED_OPM_DIR": ["opm.c"], "NUKED_OPL2_DIR": ["opl2.c"],
                      "NUKED_OPL3_DIR": ["opl3.c"], "NUKED_OPLL_DIR": ["opll.c"], "YM2414_LLE_DIR": ["opz_lle.c"]}),
    "y8950_probe": (["adpcmb/y8950_probe.cpp"], OPL, {}),
    "ym2608_eos": (["adpcmb/ym2608_eos.cpp"], OPN, {}),
    "rsopna_shim": (["adpcmb/rsopna_shim.cpp"], OPN, {}),
    "opz_pg_cmp": (["opz/pg_cmp.cpp"], ["ymfm_opz.cpp"], {"YM2414_LLE_DIR": ["opz_lle.c"]}),
    "opz_eg_cmp": (["opz/eg_cmp.cpp"], ["ymfm_opz.cpp"], {"YM2414_LLE_DIR": ["opz_lle.c"]}),
    "opz_out_cmp": (["opz/out_cmp.cpp"], ["ymfm_opz.cpp"], {"YM2414_LLE_DIR": ["opz_lle.c"]}),
    "opz_csm_cmp": (["opz/csm_cmp.cpp"], ["ymfm_opz.cpp"], {"YM2414_LLE_DIR": ["opz_lle.c"]}),
    "opz_ramp_cmp": (["opz/ramp_cmp.cpp"], ["ymfm_opz.cpp"], {"YM2414_LLE_DIR": ["opz_lle.c"]}),
    "opz_lfo_cmp": (["opz/lfo_cmp.cpp"], ["ymfm_opz.cpp"], {"YM2414_LLE_DIR": ["opz_lle.c"]}),
    "opz_level_cmp": (["opz/level_cmp.cpp"], ["ymfm_opz.cpp"], {"YM2414_LLE_DIR": ["opz_lle.c"]}),
    "opz_irq_cmp": (["opz/irq_cmp.cpp"], ["ymfm_opz.cpp"], {"YM2414_LLE_DIR": ["opz_lle.c"]}),
    "opl_pitch_cmp": (["opl/pitch_cmp.cpp"], OPL, {"NUKED_OPL2_DIR": ["opl2.c"], "NUKED_OPLL_DIR": ["opll.c"]}),
    "opl_rhythm_check": (["opl/rhythm_check.cpp"], OPL, {}),
    "opl_test_cmp": (["opl/test_cmp.cpp"], OPL, {"YM3812_LLE_DIR": ["fmopl2.c"], "YMF262_LLE_DIR": ["fmopl3.c"]}),
    "opll_eg_cmp": (["opll/eg_cmp.cpp"], OPL, {"NUKED_OPLL_DIR": ["opll.c"]}),
    "opll_reg_cmp": (["opll/reg_cmp.cpp"], OPL, {"NUKED_OPLL_DIR": ["opll.c"]}),
    "opll_test_cmp": (["opll/test_cmp.cpp"], OPL, {"NUKED_OPLL_DIR": ["opll.c"]}),
    "opll2_reg_cmp": (["opll/opll2_reg_cmp.cpp"], OPL, {"NUKED_OPLL_DIR": ["opll.c"]}),
    "y8950_read_cmp": (["adpcmb/y8950_read_cmp.cpp"], OPL + ["ymfm_opn.cpp", "ymfm_ssg.cpp"], {}),
    "adpcmb_save_cmp": (["adpcmb/save_cmp.cpp"], OPL + ["ymfm_opn.cpp", "ymfm_ssg.cpp"], {}),
    "adpcmb_rom_ram_check": (["adpcmb/rom_ram_check.cpp"], OPL + ["ymfm_opn.cpp", "ymfm_ssg.cpp"], {}),
    "y8950_64k_check": (["adpcmb/y8950_64k_check.cpp"], OPL, {}),
    "awm_probe": (["awm/awm_probe.cpp"], OPL, {}),
    "outputs_check": (["regress/outputs_check.cpp"], [], {}),
    "keyon_bits_check": (["regress/keyon_bits_check.cpp"], ["ymfm_opm.cpp", "ymfm_opz.cpp"], {}),
    "phase_reset_check": (["regress/phase_reset_check.cpp"], OPL + ["ymfm_opn.cpp", "ymfm_ssg.cpp", "ymfm_opm.cpp", "ymfm_opz.cpp"], {}),
    "fm_hash": (["regress/fm_hash.cpp"], OPL + ["ymfm_opn.cpp", "ymfm_ssg.cpp", "ymfm_opm.cpp", "ymfm_opz.cpp", "ymfm_misc.cpp"], {}),
    "state_hash": (["regress/state_hash.cpp"], OPL + ["ymfm_opn.cpp", "ymfm_ssg.cpp", "ymfm_opm.cpp", "ymfm_opq.cpp", "ymfm_opz.cpp", "ymfm_misc.cpp"], {}),
}


def find_vcvars():
    if os.environ.get("VCVARS64"):
        return os.environ["VCVARS64"]
    vswhere = os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
                           "Microsoft Visual Studio", "Installer", "vswhere.exe")
    if not os.path.exists(vswhere):
        sys.exit("MSVC not found: set VCVARS64 to vcvars64.bat or run from a developer prompt")
    r = subprocess.run([vswhere, "-latest", "-products", "*", "-requires",
                        "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
                       capture_output=True, text=True)
    path = r.stdout.strip().splitlines()[0] if r.stdout.strip() else ""
    bat = os.path.join(path, "VC", "Auxiliary", "Build", "vcvars64.bat")
    if not path or not os.path.exists(bat):
        sys.exit("MSVC not found: set VCVARS64 to vcvars64.bat or run from a developer prompt")
    return bat


def q(p):
    return '"%s"' % p


def build_msvc(tool, srcs, ymfm, refs, out):
    exe = os.path.join(out, tool + ".exe")
    lines = ["@echo off"]
    if not shutil.which("cl"):
        lines.append("call %s >nul || exit /b 1" % q(find_vcvars()))
    objs, incs = [], []
    for name, (d, files) in refs.items():
        incs.append("/I" + q(d))
        for c in files:
            obj = os.path.join(out, "ref_" + os.path.splitext(c)[0] + ".obj")
            lines.append("cl /nologo /c /O2 /DNDEBUG /W3 /Fo%s %s || exit /b 1" % (q(obj), q(os.path.join(d, c))))
            objs.append(q(obj))
    cxx = ["cl", "/nologo", "/O2", "/DNDEBUG", "/EHsc", "/std:c++17", "/W3", "/wd4996",
           "/FI" + q(os.path.join(COMMON, "nodialog.h")), "/I" + q(COMMON), "/I" + q(ymfm)] + incs
    # a directory for /Fo ends in a backslash; doubled so that it does not escape the closing quote
    cxx += ["/Fo" + q(out + "\\\\"), "/Fe" + q(exe)]
    cxx += [q(os.path.join(HERE, s)) for s in srcs] + [q(os.path.join(ymfm, s)) for s in TOOLS[tool][1]] + objs
    lines.append(" ".join(cxx) + " || exit /b 1")
    cmd = os.path.join(out, "build.cmd")
    with open(cmd, "w", encoding="mbcs", newline="\r\n") as f:
        f.write("\n".join(lines) + "\n")
    r = subprocess.run(["cmd.exe", "/d", "/c", cmd], capture_output=True)
    return r.returncode, (r.stdout + r.stderr).decode(locale.getpreferredencoding(False), "replace"), exe


def build_posix(tool, srcs, ymfm, refs, out):
    exe = os.path.join(out, tool)
    log = []
    objs, incs = [], []
    for name, (d, files) in refs.items():
        incs.append("-I" + d)
        for c in files:
            obj = os.path.join(out, "ref_" + os.path.splitext(c)[0] + ".o")
            r = subprocess.run(["cc", "-c", "-O2", "-DNDEBUG", "-o", obj, os.path.join(d, c)], capture_output=True, text=True)
            log.append(r.stdout + r.stderr)
            if r.returncode:
                return r.returncode, "".join(log), exe
            objs.append(obj)
    cmd = ["c++", "-std=c++17", "-O2", "-DNDEBUG", "-include", os.path.join(COMMON, "nodialog.h"),
           "-I" + COMMON, "-I" + ymfm] + incs + ["-o", exe]
    cmd += [os.path.join(HERE, s) for s in srcs] + [os.path.join(ymfm, s) for s in TOOLS[tool][1]] + objs
    r = subprocess.run(cmd, capture_output=True, text=True)
    log.append(r.stdout + r.stderr)
    return r.returncode, "".join(log), exe


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("tool", nargs="?")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--ymfm", default=REPO_SRC)
    ap.add_argument("--out")
    ap.add_argument("--ref", action="append", default=[])
    a = ap.parse_args()
    if a.list or not a.tool:
        for t, (srcs, _, refs) in TOOLS.items():
            print("%-14s %s  needs: %s" % (t, " ".join(srcs), ", ".join(refs) or "-"))
        return 0
    if a.tool not in TOOLS:
        sys.exit("unknown tool %s (see --list)" % a.tool)
    srcs, _, need = TOOLS[a.tool]
    given = dict(x.split("=", 1) for x in a.ref)
    refs = {}
    for name, files in need.items():
        d = given.get(name) or os.environ.get(name)
        if not d:
            sys.exit("%s needs %s: pass --ref %s=<clone> or set it in the environment" % (a.tool, name, name))
        d = os.path.abspath(d)
        for c in files:
            if not os.path.exists(os.path.join(d, c)):
                sys.exit("%s: %s not found" % (name, os.path.join(d, c)))
        refs[name] = (d, files)
    ymfm = os.path.abspath(a.ymfm)
    if not os.path.exists(os.path.join(ymfm, "ymfm.h")):
        sys.exit("--ymfm: ymfm.h not found in " + ymfm)
    out = os.path.abspath(a.out or os.path.join(tempfile.gettempdir(), "ymfm-fork-tests", a.tool))
    os.makedirs(out, exist_ok=True)
    build = build_msvc if os.name == "nt" else build_posix
    rc, log, exe = build(a.tool, srcs, ymfm, refs, out)
    keep = [l for l in log.splitlines() if l.strip() and not l.strip().endswith((".cpp", ".c"))]
    if keep:
        print("\n".join(keep[-40:]))
    if rc:
        print("build failed (%d)" % rc)
        return 1
    print(exe)
    return 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
