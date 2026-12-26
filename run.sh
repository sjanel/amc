#!/bin/bash
# Look-ahead of the big dense amc hash maps in operator==, erase_if and merge, on a noisy machine: the three versions run in
# turn, the order changes at each round, and combine.py takes one value per machine.
#   control  the headers before the fix of erase(first, last): same code for these three operations, it measures the error
#   off      the current headers (look-ahead from 65 536 groups)
#   on       the same with the look-ahead from 4 096 groups
# Environment: ROUNDS (6, a multiple of 3), RANGE (set: also erase(first, last), with TYPES="... flat32"), PASSES (3), CXX (c++), OUT, TYPES. Written for the bash 3.2 of macOS.
set -euo pipefail
ROUNDS=${ROUNDS:-6}
PASSES=${PASSES:-3}
CXX=${CXX:-c++}
OUT=${OUT:-$HOME/amc-mac-runners-run}
VERSIONS="control off on"
TYPES=${TYPES:-"u32 u64 string"}

die() {
  echo "error: $*" >&2
  exit 1
}

pkg=$(cd "$(dirname "$0")" && pwd)
for tool in python3 "$CXX"; do
  command -v "$tool" >/dev/null || die "$tool not found (install the command line tools: xcode-select --install)"
done
if [ "$(uname -s)" = Darwin ]; then
  [ "$(uname -m)" = arm64 ] || die "not a native arm64 shell (Rosetta?): open a native terminal"
  if [ "$(pmset -g | awk '$1 == "lowpowermode" { print $2 }')" = 1 ]; then
    die "Low Power Mode is on: turn it off (System Settings > Battery)"
  fi
  pmset -g batt | grep "'AC Power'" >/dev/null || echo "warning: on battery, plug the Mac in" >&2
fi
[ ! -e "$OUT" ] || die "$OUT exists: delete it, or set OUT to another directory"
mkdir -p "$OUT/results"
OUT=$(cd "$OUT" && pwd)
if command -v caffeinate >/dev/null; then
  caffeinate -i -w $$ &
fi

{
  echo "date: $(date '+%Y-%m-%d %H:%M')"
  echo "rounds=$ROUNDS passes=$PASSES"
  if [ "$(uname -s)" = Darwin ]; then
    sw_vers
    sysctl machdep.cpu.brand_string hw.model hw.perflevel0.name hw.perflevel0.physicalcpu hw.perflevel0.l2cachesize \
      hw.perflevel1.name hw.perflevel1.physicalcpu hw.perflevel1.l2cachesize hw.pagesize 2>/dev/null || true
  fi
  "$CXX" --version | head -2
} >"$OUT/system.txt"

echo "== building ($(date '+%H:%M'))"
pids=""
for v in $VERSIONS; do
  "$CXX" -std=c++17 -O3 -DNDEBUG -I"$pkg/src-$v/include" "$pkg/bench.cpp" -o "$OUT/bench-$v" 2>"$OUT/build-$v.log" &
  pids="$pids $!"
done
for p in $pids; do
  wait "$p" || die "a build failed, please send back $OUT/build-*.log"
done

set -- $VERSIONS
r=1
while [ "$r" -le "$ROUNDS" ]; do
  for t in $TYPES; do
    for v in "$@"; do
      "$OUT/bench-$v" "$t" "$PASSES" >"$OUT/results/$r.$v.$t.txt" || die "bench-$v $t failed"
    done
  done
  echo "round $r / $ROUNDS done ($(date '+%H:%M'))"
  first=$1
  shift
  set -- "$@" "$first"
  r=$((r + 1))
done

python3 "$pkg/combine.py" "$OUT" >"$OUT/summary.txt"
cat "$OUT/summary.txt"
b=$(basename "$OUT")
tar -czf "$OUT-results.tar.gz" -C "$(dirname "$OUT")" "$b/results" "$b/summary.txt" "$b/system.txt"
echo
echo "== please send back $OUT-results.tar.gz (then $OUT can be deleted)"
