#!/usr/bin/env bash
# What the tests reach of the panel's firmware: line and branch coverage of firmware/panel over the desktop
# checks (tests/run.sh's) and the end-to-end flights over the full terrain store, and the largest blocks of
# the safety files that nothing runs (tools/coverage_report.py). Run from anywhere; everything goes under
# .build/coverage. Needs gcc and gcov, and uv for gcovr.
#
#   tools/coverage.sh [jobs=N] [only=a,b]     build with --coverage, run, report
#   tools/coverage.sh report                  the report again from the counters already written
#
# The flights run as forked processes: built with FLIGHTS_COVERAGE, each one zeroes the counters it was
# forked with and writes its own before it exits (tests/Flights.cpp), and libgcov merges them under a lock.
# $TERRAIN names a terrain store other than .build/terrain-na; without one the flights fly over the Seattle
# region in web/data, as CI's do. $PACK names an approach pack root other than tests/data's.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$here"
out=.build/coverage
jobs=8
only=""
report_only=0
for arg in "$@"; do
  case "$arg" in
    jobs=*) jobs="${arg#jobs=}" ;;
    only=*) only="$arg" ;;
    report) report_only=1 ;;
    *) echo "unknown argument $arg"; exit 2 ;;
  esac
done
terrain="${TERRAIN:-.build/terrain-na}"
[ -d "$terrain/terrain" ] || terrain=web/data/terrain.bin
pack="${PACK:--}"
gcovr() {  # gcovr <counters folder> <json>
  uv run --no-project --with gcovr gcovr --root . --filter 'firmware/panel/' --exclude-unreachable-branches \
    --exclude-throw-branches --gcov-ignore-parse-errors=all --json "$2" "$1" > "$2.log" 2>&1 ||
    { tail -20 "$2.log"; exit 1; }
}
report() {
  # Everything, and the flights alone: what the flights reach that no check was written for, and the reverse.
  gcovr "$out" "$out/coverage.json"
  gcovr "$out/flights" "$out/flights.json"
  python3 tools/coverage_report.py "$out/coverage.json" --flights "$out/flights.json" | tee "$out/report.txt"
}
if [ "$report_only" = 1 ]; then report; exit 0; fi
rm -rf "$out" && mkdir -p "$out/checks" "$out/flights"
flags=(-std=c++17 -O0 -g --coverage -UNDEBUG -w -I tests/host -I firmware/libraries/PodLink/src)
started=$(date +%s)
# The desktop checks, as tests/run.sh runs them.
for name in InstrumentChecks AhrsChecks MagChecks NavDataChecks GuidanceChecks ApproachChecks AirspaceChecks RenderScreens PhoneLinkChecks QrChecks; do
  g++ "${flags[@]}" -o "$out/checks/$name" "tests/$name.cpp" &
done
g++ "${flags[@]}" -DFLIGHTS_COVERAGE -o "$out/flights/Flights" tests/Flights.cpp &
wait
for name in InstrumentChecks AhrsChecks MagChecks NavDataChecks GuidanceChecks ApproachChecks AirspaceChecks RenderScreens PhoneLinkChecks QrChecks; do
  case "$name" in
    AirspaceChecks) "$out/checks/$name" .build/airspace-checks tests/data > "$out/checks/$name.log" 2>&1 ;;
    # With a full pack, every approach in it flown in the checks' closed loop too: the legs no flight flies.
    ApproachChecks) "$out/checks/$name" ${PACK:+"$PACK"} > "$out/checks/$name.log" 2>&1 ;;
    PhoneLinkChecks) "$out/checks/$name" tests/data/phone > "$out/checks/$name.log" 2>&1 ;;
    *) "$out/checks/$name" > "$out/checks/$name.log" 2>&1 ;;
  esac || { echo "$name failed: $out/checks/$name.log"; exit 1; }
done
echo "desktop checks run ($(( $(date +%s) - started )) s)"
status=0
"$out/flights/Flights" "$terrain" - "$pack" jobs="$jobs" timeline="$out/timeline" $only > "$out/flights.log" 2>&1 || status=$?
tail -1 "$out/flights.log"
[ "$status" = 0 ] || echo "(some flights failed: the coverage still counts what they ran)"
echo "flights flown ($(( $(date +%s) - started )) s)"
report
