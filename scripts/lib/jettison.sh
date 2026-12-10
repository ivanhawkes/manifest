#!/usr/bin/env bash
#
# Prints the root of the Jettison a preset's build was configured with, so Manifest runs the engine's
# scripts (kanban.py, heavy.sh, tidy.py, fuzz.sh, lib/gate.sh) at the pin, or at the local checkout
# the cache names, and needs no sibling checkout.
#
# Usage: scripts/lib/jettison.sh [preset], clang-debug by default.
set -euo pipefail

preset="${1:-clang-debug}"
cache="$(cd "$(dirname "$0")/../.." && pwd)/build/$preset/CMakeCache.txt"
unconfigured() {
  echo "jettison.sh: $1: configure the $preset preset first: cmake --preset $preset" >&2
  exit 1
}
cached() { sed -n "s/^$1:[A-Z]*=//p" "$cache"; }

[[ -f "$cache" ]] || unconfigured "no $cache"
root="$(cached JETTISON_SOURCE_DIR)"
# FetchContent's source directory for a dependency is <base>/<name>-src.
[[ -n "$root" ]] || root="$(cached FETCHCONTENT_BASE_DIR)/jettison-src"
[[ -d "$root/scripts" ]] || unconfigured "no Jettison scripts in $root"
echo "$root"
