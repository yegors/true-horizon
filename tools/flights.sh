#!/usr/bin/env bash
# The end-to-end flights (tests/Flights.cpp), by hand: they need the full terrain store, at .build/terrain-na
# or wherever $TERRAIN says. Run from anywhere; everything goes under the project's .build/.
#
#   tools/flights.sh [only=a,b] [jobs=N]           fly them: log, timelines and pictures in .build/flights,
#                                                  the pictures as PNGs in .build/flights-png
#   tools/flights.sh diff [<rev>] [only=a,b]       fly them as they are and as they were at <rev> (HEAD by
#                                                  default: what the edits not yet committed change), and
#                                                  say what changed (tools/flightdiff.py)
#   tools/flights.sh summary                       the last run's alerts, short alerts and failures
#
# only=ci is the set tests/run.sh flies (its `flights` list). $TERRAIN may also be a region file: with
# TERRAIN=web/data/terrain.bin and only=ci, `diff` compares the Seattle cases.
# $PACK names an approach pack root (holding approach/) other than tests/data's.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$here"
terrain="${TERRAIN:-.build/terrain-na}"
pack="${PACK:--}"
[ -d "$terrain/terrain" ] || [ -f "$terrain" ] || { echo "no terrain store at $terrain (set TERRAIN)"; exit 2; }
# only=ci: the flights tests/run.sh flies over the showcase's region, as its list has them.
args=()
for a in "$@"; do
  if [ "$a" = only=ci ]; then
    a="only=$(sed -n '/^flights=(/,/)$/p' tests/run.sh | sed 's/^flights=(//; s/)$//' | tr -s ' \n' ',' | sed 's/^,//; s/,$//')"
  fi
  args+=("$a")
done
set -- ${args[@]+"${args[@]}"}
build() {  # build <project folder> <binary>
  "${CXX:-g++}" -std=c++17 -O1 -w -I "$1/tests/host" -I "$1/firmware/libraries/PodLink/src" -o "$2" "$1/tests/Flights.cpp"
}
fly() {  # fly <project folder> <binary> <out folder> [args]: from the project folder, as Flights expects
  local project="$1" binary="$2" out="$3"
  shift 3
  rm -rf "$out" && mkdir -p "$out"
  local status=0
  (cd "$project" && "$binary" "$(realpath "$here/$terrain")" "$out" "$pack" costs="$here/.build/flights-costs.txt" "$@") > "$out.log" 2>&1 || status=$?
  tail -1 "$out.log"
  return $status
}
mkdir -p .build
case "${1:-}" in
  diff)
    shift
    rev=HEAD
    if [ $# -gt 0 ] && [[ "$1" != *=* ]]; then rev="$1"; shift; fi
    git rev-parse --verify -q "$rev^{commit}" > /dev/null || { echo "no revision $rev"; exit 2; }
    base="$(mktemp -d /tmp/flights-base-XXXXXX)"
    trap 'git worktree remove --force "$base/tree" > /dev/null 2>&1 || true; rm -rf "$base"' EXIT
    git worktree add -q --detach "$base/tree" "$rev"
    sub="$(git rev-parse --show-prefix)"  # This project's folder within the repository.
    old="$base/tree/$sub"
    [ -f "$old/tests/Flights.cpp" ] || { echo "$rev has no tests/Flights.cpp to fly"; exit 2; }
    echo "building $rev and now"
    build "$old" "$base/Flights" &
    build_pid=$!
    build . .build/Flights
    wait "$build_pid"
    status=0
    echo -n "flying $rev: " && fly "$old" "$base/Flights" "$here/.build/flights-base" "$@" || status=$?
    echo -n "flying now: " && fly . "$here/.build/Flights" "$here/.build/flights" "$@" || status=$?
    # A run from before the timelines were written as data is read from its log.
    before=.build/flights-base
    [ -d "$before/timeline" ] || before=.build/flights-base.log
    python3 tools/flightdiff.py "$before" .build/flights | tee .build/flights-diff.txt
    exit "$status"
    ;;
  summary)
    python3 tools/flightdiff.py .build/flights
    ;;
  *)
    build . .build/Flights
    status=0
    fly . "$here/.build/Flights" "$here/.build/flights" "$@" || status=$?
    grep "^FAIL" .build/flights.log || true
    python3 tools/screens.py .build/flights .build/flights-png | tail -1
    exit $status
    ;;
esac
