#!/usr/bin/env bash
# Build and run the desktop checks: the same set as tests/run.ps1, for Linux and macOS.
# Uses $CXX if set, else g++ or clang++, else zig from PyPI (python3 -m pip install ziglang).
# Run from anywhere.
#
#   tests/run.sh --coverage    the same checks, built to count the lines they run, into
#                              .build/line-coverage, then the lines of firmware/panel they ran
#                              (tools/line_coverage.py). Needs g++ and its gcov, version 9 or later;
#                              $CXX names another g++.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
out="$root/.build"
coverage=()
if [ "${1:-}" = --coverage ]; then
  out="$root/.build/line-coverage"
  rm -rf "$out"
  # Not optimised, so a line is a line; and every function kept, so one that no check calls counts as
  # lines not run instead of leaving the figures. -MMD lists the files each check compiles.
  coverage=(-O0 --coverage -fkeep-inline-functions -fkeep-static-functions -MMD -DLINE_COVERAGE)
  : "${CXX:=g++}"
  "$CXX" --version 2>/dev/null | grep -q "Free Software Foundation" || { echo "--coverage needs g++: set CXX to one"; exit 2; }
elif [ $# -gt 0 ]; then
  echo "usage: tests/run.sh [--coverage]"
  exit 2
fi
mkdir -p "$out"
if [ -n "${CXX:-}" ]; then cxx=("$CXX")
elif command -v g++ >/dev/null; then cxx=(g++)
elif command -v clang++ >/dev/null; then cxx=(clang++)
else cxx=(python3 -m ziglang c++)
fi
flags=(-std=c++17 -O1 -UNDEBUG -Wall -Wno-unused-function
       -I "$root/tests/host" -I "$root/firmware/libraries/PodLink/src" ${coverage[@]+"${coverage[@]}"})
cd "$root"
for name in InstrumentChecks AhrsChecks MagChecks CompassChecks HeadingChecks NavDataChecks GuidanceChecks TawsConformance SimValidation ApproachChecks AirspaceChecks RenderScreens PhoneLinkChecks QrChecks GroundChecks PodChecks; do
  "${cxx[@]}" "${flags[@]}" -o "$out/$name" "tests/$name.cpp"
  if [ "$name" = AirspaceChecks ]; then
    # Relative paths: the store reader, like the panel's, takes a path of under 128 characters.
    "$out/$name" .build/airspace-checks tests/data
  elif [ "$name" = GroundChecks ]; then
    # The phone's cache works in a folder of its own, which it empties first.
    "$out/$name" .build/ground-checks
  elif [ "$name" = PhoneLinkChecks ]; then
    # The example packets the app's own checks read too (app/android: WireTest).
    "$out/$name" tests/data/phone
  else
    "$out/$name"
  fi
done
# The terrain store's checksums, between the tool that writes them and the reader the panel has: a small
# store written as before the sums and read; sealed by tools/terrain.py and read again, every sum checked and
# every kind of damage found; and the damage that leaves, which the tool's own `verify` must refuse.
"${cxx[@]}" "${flags[@]}" -o "$out/TerrainStoreChecks" tests/TerrainStoreChecks.cpp
rm -rf .build/terrain-checks
"$out/TerrainStoreChecks" write .build/terrain-checks
python3 tools/terrain.py seal .build/terrain-checks --jobs 1
python3 tools/terrain.py verify .build/terrain-checks --jobs 1
mv .build/terrain-checks/terrain/1/50.pk .build/terrain-checks/terrain/1/50.gone
if python3 tools/terrain.py verify .build/terrain-checks --jobs 1 > /dev/null 2>&1; then
  echo "FAIL tools/terrain.py verify passed a store with a file lost"
  exit 1
fi
mv .build/terrain-checks/terrain/1/50.gone .build/terrain-checks/terrain/1/50.pk
"$out/TerrainStoreChecks" read .build/terrain-checks
if python3 tools/terrain.py verify .build/terrain-checks --jobs 1 > /dev/null 2>&1; then
  echo "FAIL tools/terrain.py verify passed a store with a changed height"
  exit 1
fi
# The airspace store's checksum, between the tool that writes it and the reader the panel has: the stores in
# the repository hold theirs, the file AirspaceChecks wrote and sealed in C++ is one the tool accepts, and the
# tool refuses, as the panel does, that file with one point moved and the one written before the seal.
python3 tools/airspace.py verify tests/data/airspace/airspace.bin tests/data/toronto/airspace/airspace.bin web/data/airspace.bin \
  .build/airspace-checks/made/airspace/airspace.bin
for damaged in nudged limit name sum dated old; do
  if python3 tools/airspace.py verify ".build/airspace-checks/$damaged/airspace/airspace.bin" > /dev/null 2>&1; then
    echo "FAIL tools/airspace.py verify passed the airspace store AirspaceChecks calls $damaged"
    exit 1
  fi
done
# The end-to-end flights the showcase's Seattle region holds (web/data/terrain.bin, 2 MB: CI has no full
# terrain store), from every group: departures, approaches to a landing, en route, sensor faults, the pages,
# upsets, the alert rules and the phases. Each name takes the flights it begins. tools/flights.sh flies all of
# them over the full store. Needs fork, as on Linux and macOS.
flights=(dep-bfi dep-goaround dep-mode3 dep-slow dep-engine dep-baro pae-touch-go bfi-rnav-14r pae-low-slow
         pae-sink-rate pae-go-around pae-high-fast class-b direct-past map-turn abn-gps-final abn-pitot-climb
         abn-static-desc abn-link-final abn-laser-final abn-baro-300 abn-baro-cold abn-baro-hot abn-baro-drift
         abn-baro-gps abn-engine-flat sys-baro sys-glide sys-map sys-mute sys-jump ups-director ups-stall-off ups-spiral ups-inverted ups-secondary std- pattern-kawo
         xwind-kawo xwind-hdg pae-step-early wind-shear pae-circle cov-sea-rnp-arcs cov-pae-dme-arc cov-inverted cov-vertical
         cov-att-disagree cov-terrain-fail cov-fd-revert ups-nose-high ups-knife-edge abn-att-climb abn-jam-final flt-)
"${cxx[@]}" -std=c++17 -O1 -UNDEBUG -w -I "$root/tests/host" -I "$root/firmware/libraries/PodLink/src" \
  ${coverage[@]+"${coverage[@]}"} -o "$out/Flights" tests/Flights.cpp
rm -rf "$out/ci-timeline" "$out/ci-timeline-alone"
"$out/Flights" web/data/terrain.bin - - "only=$(IFS=,; echo "${flights[*]}")" timeline="$out/ci-timeline" \
  > "$out/flights-ci.log" 2>&1 || {
  grep -E "^FAIL|^==== " "$out/flights-ci.log" | grep -B1 "^FAIL"
  tail -1 "$out/flights-ci.log"
  exit 1
}
tail -1 "$out/flights-ci.log"
# What the flights met of what the panel can show, say and do (tools/traceability.py): one line, and an alert
# the flights raised before and raise no longer fails, as does the harness's list of actions out of step.
python3 tools/traceability.py "$out/ci-timeline" --check --baseline tests/traceability-alerts.txt
# A flight goes the same way alone as beside the others: one after another, three of them must write the
# timelines the pool wrote, to the byte. Anything that read the real clock or another flight's state would
# part them.
"$out/Flights" web/data/terrain.bin - - only=dep-slow,ups-secondary,abn-pitot-climb jobs=1 \
  timeline="$out/ci-timeline-alone" > /dev/null 2>&1
for f in "$out"/ci-timeline-alone/*.tsv; do
  cmp -s "$f" "$out/ci-timeline/$(basename "$f")" || {
    echo "FAIL $(basename "$f" .tsv) flew otherwise alone than beside the others"
    exit 1
  }
done
echo "Flown alone, $(ls "$out"/ci-timeline-alone/*.tsv | wc -l) flights went as they did in the pool."
# And the flights written as text (tests/scenarios, read by tests/flights/Scenarios.h), over the same region.
"$out/Flights" web/data/terrain.bin - - "scenario=$(ls tests/scenarios/*.txt | paste -sd, -)" > "$out/scenarios-ci.log" 2>&1 || {
  grep -E "^FAIL" "$out/scenarios-ci.log"
  exit 1
}
# The simulated panel on UDP, for the app without a panel (tools/phone/README.md). Built, not run.
"${cxx[@]}" "${flags[@]}" -o "$out/replay" tools/phone/replay.cpp
# RenderScreens recorded a simulated flight beside itself; the decoder must read every record.
python3 tools/blackbox.py check "$out/blackbox-sim.BIN" --expect ATT,AIR,GPS,IMU,MAG,ENV,POD,NAV,ALRT,MSG,EV,PERF,HLTH,PANL,BOOT
# And that recording names its firmware: the version in FirmwareVersion.h, in the BOOT record and the start-up report.
python3 tools/version.py --check "$out/blackbox-sim.BIN"
# The drive report runs on a log, with the pod and without it.
python3 tools/blackbox.py drive "$out/blackbox-sim.BIN" --trim 0 > /dev/null
python3 tools/blackbox.py drive "$out/blackbox-sim.BIN" --trim 0 --no-pod > /dev/null
# And flown again through the panel from its records (tools/replay.sh, tests/flights/Replay.h), every monitor
# watching. Only that it flies here: this log is RenderScreens' scenes, jumps between them and all. That a
# replay gives a flight's alerts back is checked on a whole flight's log over the full store:
# .build/Flights .build/terrain-na <out> - only=sys-blackbox, then tools/replay.sh <out>/sys-blackbox.BIN.
rm -rf "$out/replay-ci"
python3 tools/blackbox.py replay "$out/blackbox-sim.BIN" "$out/replay-ci" --name replay-sim > /dev/null
"$out/Flights" web/data/terrain.bin - - replay="$out/replay-ci/replay-sim.feed" timeline="$out/replay-ci/timeline" \
  > "$out/replay-ci.log" 2>&1 || { grep -E "^FAIL" "$out/replay-ci.log"; exit 1; }
grep "^REPLAY" "$out/replay-ci.log"
# The phone link's messages, as the panel and the app have them, are what tools/phonelink.py writes.
# The aircraft profiles the firmware carries are the files in firmware/panel/aircraft/.
python3 tools/aircraft.py --check
python3 tools/phonelink.py --check
# Every link in the Markdown resolves, and every docs/ path the code names exists.
python3 tools/check_docs.py
python3 tools/trace.py --check  # Each numbered requirement has its test, and each "Proves" names a real one.
# The certification scoreboard is what the rows of its two lists add up to.
python3 tools/cert_progress.py --check
# With --coverage: what all of that ran of the panel's firmware.
if [ ${#coverage[@]} -gt 0 ]; then python3 tools/line_coverage.py "$out" --cxx "${cxx[@]}"; fi
# No log, track or position of the panel's own is tracked, and the drives page holds no coordinate.
python3 tests/test_privacy.py
python3 tools/check_private.py
# The terrain page's readiness scoreboard is what its rows give.
python3 tools/terrain_readiness.py --check
echo 'All desktop checks passed.'
