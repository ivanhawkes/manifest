#!/usr/bin/env bash
# Checks a change of the game's balance: the trade scenarios the gate leaves out (the tests labelled
# balance), then bots trading an established stargates world, whose regions, classes and companies it
# prints every six simulated hours.
# Usage: scripts/balance.sh [ships] [hours], 15 ships for 120 hours by default, about an hour; 0 hours runs
# the scenarios alone. The output is kept in build/balance/<ships>-ships.log.
set -euo pipefail
cd "$(dirname "$0")/.."
ships="${1:-15}"
hours="${2:-120}"
jobs="$(nproc)"
[[ -f build/clang-release/CMakeCache.txt ]] || cmake --preset clang-release
jettison="$(scripts/lib/jettison.sh clang-release)"
"$jettison/scripts/heavy.sh" cmake --build --preset clang-release -j "$jobs"
ctest --preset clang-release --no-tests=error -L '^balance$' -j "$jobs"
((hours > 0)) || exit 0

# On copies, so a build meanwhile changes nothing under the run.
run="$(mktemp -d "${TMPDIR:-/tmp}/manifest-balance.XXXXXX")"
trap 'rm -rf "$run"' EXIT
cp -rL build/clang-release/mods/manifest "$run/content"
cp build/clang-release/source/apps/manifest/manifest-traders "$run/"
mkdir -p build/balance
"$run/manifest-traders" --content "$run/content" --scenario stargates --players "$ships" --hours "$hours" \
  --every 6 --established 10000 | tee "build/balance/$ships-ships.log" |
  grep -E '^(region|classes|world|hour)'
