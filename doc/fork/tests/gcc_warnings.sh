#!/bin/sh
# Compile each ymfm translation unit alone (no host code) with -Wall and list the
# out-of-bounds diagnostics (-Warray-bounds, -Wstringop-overflow) and the warnings
# about C++17 extensions. Upstream #60 and #72 are warnings of this kind.
# usage: sh gcc_warnings.sh <ymfm src dir> [std]      std defaults to c++14 (ymfm's README)
# The compiler comes from $CXX (default g++); CXX=clang++ works the same way.
D="$1"
STD="${2:-c++14}"
CXX="${CXX:-g++}"
[ -f "$D/ymfm.h" ] || { echo "usage: sh gcc_warnings.sh <ymfm src dir> [std]"; exit 2; }
echo "### $($CXX --version | head -1), -std=$STD"
for opt in -O2 -O3; do
  for tu in "$D"/ymfm_*.cpp; do
    out=$($CXX -std="$STD" $opt -DNDEBUG -Wall -c "$tu" -o /dev/null 2>&1)
    rc=$?
    n=$(printf '%s\n' "$out" | grep -c 'warning:')
    echo "$opt $(basename "$tu"): rc=$rc warnings=$n"
    printf '%s\n' "$out" | grep -E 'Warray-bounds|Wstringop-overflow|Wc\+\+17-extensions|C\+\+17' | sed 's#^.*/##' | sort -u | head -8 | sed 's/^/    /'
  done
done
