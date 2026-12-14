#!/usr/bin/env bash
# A recorded blackbox flown again through the panel as it is now (tests/flights/Replay.h): its sensors'
# records fed to the panel's processing at the times they came, with every flight monitor watching (text
# that is no number, an alert that flickers, a warning on the ground...), and what the panel does now set
# beside what it did then (tools/flightdiff.py). Run from anywhere; everything goes under .build/replays.
#
#   tools/replay.sh <log.BIN> [<log.BIN> ...]
#
# .build/replays/replay.log   each replay's REPLAY line (alerts, airspeed losses and altitude sources, then
#                            and now; how far the altitude and vertical speed shown now are from then's)
#                            and any monitor's FAIL
# .build/replays/diff.txt     then against now: alerts, phrases and the sensors' losses
# .build/replays/png          each alert's first frame, and a frame every 30 s
# .build/replays/*-air.tsv    altitude, vertical speed and airspeed, then and now, at each AIR record
#
# The terrain is the full store at .build/terrain-na, or $TERRAIN (a store folder or a region .bin). The
# logs stay where they are: one may hold where its owner lives, so none belongs in the repository.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
[ $# -gt 0 ] || { sed -n '2,17p' "${BASH_SOURCE[0]}"; exit 2; }
logs=()
for log in "$@"; do logs+=("$(realpath "$log")"); done
cd "$here"
terrain="${TERRAIN:-.build/terrain-na}"
[ -d "$terrain/terrain" ] || [ -f "$terrain" ] || { echo "no terrain at $terrain (set TERRAIN)"; exit 2; }
out=.build/replays
rm -rf "$out" && mkdir -p "$out/feeds"
feeds=()
for log in "${logs[@]}"; do
  n="$(basename "$log")"
  n="replay-$(echo "${n%.*}" | tr '[:upper:]' '[:lower:]')"
  python3 tools/blackbox.py replay "$log" "$out/feeds" --name "$n" > /dev/null
  feeds+=("$out/feeds/$n.feed")
done
g++ -std=c++17 -O1 -w -I tests/host -I firmware/libraries/PodLink/src -o .build/Flights tests/Flights.cpp
status=0
list="$(IFS=,; echo "${feeds[*]}")"
.build/Flights "$terrain" "$out" - replay="$list" > "$out/replay.log" 2>&1 || status=$?
grep -E '^(REPLAY|FAIL)' "$out/replay.log" || tail -5 "$out/replay.log"
python3 tools/screens.py "$out" "$out/png" | tail -1
python3 tools/flightdiff.py "$out/feeds/then" "$out/timeline" --kinds ALERT,SAYS,SENSOR > "$out/diff.txt"
tail -2 "$out/diff.txt"
echo "then against now: $out/diff.txt"
exit $status
