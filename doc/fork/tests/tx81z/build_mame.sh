#!/bin/sh
# Build MAME's tx81z subtarget with a given version of ymfm.
# usage: sh build_mame.sh <MAME source tree> <ymfm src dir> <output binary> [make jobs]
# The ymfm sources are copied over 3rdparty/ymfm/src of the MAME tree, so give
# it a copy of a MAME clone (a shallow clone is enough), not one in use. Set
# REGENIE=1 for the first build of a tree; later builds only recompile ymfm.
# Linux (SDL); see MAME's docs/source/initialsetup/compilingmame.rst for the
# packages it needs. The Qt debugger is left out.
M="$1"
Y="$2"
OUT="$3"
J="${4:-4}"
[ -f "$M/makefile" ] && [ -f "$Y/ymfm_opz.cpp" ] && [ -n "$OUT" ] || {
  echo "usage: sh build_mame.sh <MAME source tree> <ymfm src dir> <output binary> [make jobs]"; exit 2; }
cp "$Y"/* "$M/3rdparty/ymfm/src/" || exit 1
# NOWERROR: upstream ymfm warns with -Warray-bounds under GCC (upstream issue
# #60), which MAME's flags would turn into an error
make -C "$M" SUBTARGET=tx81z SOURCES=src/mame/yamaha/ymtx81z.cpp ${REGENIE:+REGENIE=1} \
  USE_QTDEBUG=0 NOWERROR=1 -j"$J" || exit 1
cp "$M/tx81z" "$OUT"
