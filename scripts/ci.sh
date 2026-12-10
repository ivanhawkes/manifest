#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
werror=OFF
asan=false
release=true
log=''
tidy=false
force=false
balance=false
# The arguments as given, for the run that holds the lock: parsing below shifts them all away.
arguments=("$@")
# Keep local builds modest; CI can override these limits.
export CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
export CTEST_PARALLEL_LEVEL="${CTEST_PARALLEL_LEVEL:-2}"
while (($#)); do
  case "$1" in
    --werror) werror=ON ;;
    --asan) asan=true ;;
    --tidy) tidy=true ;;
    --skip-release) release=false ;;
    --balance) balance=true ;;
    --force) force=true ;;
    --log) shift; log="${1:?--log requires a path}" ;;
    *) echo "Unknown argument: $1" >&2; exit 2 ;;
  esac
  shift
done
# One gate or build at a time across every worktree of both repositories (Jettison's heavy.sh). The
# build tree is configured first, so the scripts come from the engine the tree is about to build
# with, not from the previous pin's fetch.
if [[ -z "${JETTISON_HEAVY_HELD:-}" ]]; then
  cmake --preset clang-debug -DMANIFEST_WERROR="$werror"
  exec "$(scripts/lib/jettison.sh)/scripts/heavy.sh" scripts/ci.sh ${arguments[@]+"${arguments[@]}"}
fi
# The Jettison clang-debug is built against, whose scripts the gate runs with this repository's root.
jettison="$(scripts/lib/jettison.sh)"
if [[ -n "$log" ]]; then
  mkdir -p "$(dirname "$log")"
  exec > >(tee "$log") 2>&1
fi

# The gate's bookkeeping is Jettison's (scripts/lib/gate.sh): a gate that passed is not run again on
# the same inputs (--force runs it), and the Markdown's links and the kanban's cards are checked on
# every run. The engine is in the key by its pin; a preset built against a local engine
# (JETTISON_SOURCE_DIR) is not, so such a gate always runs and is not kept.
# shellcheck source=/dev/null
source "$jettison/scripts/lib/gate.sh"
options=("$werror" "$asan" "$release" "$tidy" "$balance")
local_engine() {
  grep -qs '^JETTISON_SOURCE_DIR:PATH=.' build/clang-{debug,release,asan,notui}/CMakeCache.txt
}
gate_doc_checks
key=local-engine
local_engine || key="$(gate_key "${options[@]}")"
if ! "$force" && [[ "$key" != local-engine ]] && gate_passed_before "$key"; then
  exit 0
fi
./scripts/format-check.sh
# The trade scenarios (the tests labelled balance) are scripts/balance.sh's, run when the game's balance
# changes, and the gate's only with --balance.
suites=(-LE '^balance$')
if "$balance"; then
  suites=()
fi
build() {
  cmake --preset "$1" -DMANIFEST_WERROR="$werror"
  cmake --build --preset "$1"
}
run_tests() {
  ctest --preset "$1" --no-tests=error "${suites[@]}"
}
build_and_test() {
  build "$1"
  run_tests "$1"
}
build clang-debug
# Only Manifest translation units, using the SDK's compile commands and tidy rules. Straight after the
# build that makes its database, before the suites: its findings are the gate's commonest failure.
if "$tidy"; then
  python3 "$jettison/scripts/tidy.py" --root "$PWD" --sources 'source/.*\.(cpp|h)$' \
    --jobs "${MANIFEST_TIDY_JOBS:-2}"
fi
run_tests clang-debug
# The game's command and query coverage with the development terminal interface left out.
build_and_test clang-notui
if "$release"; then
  build_and_test clang-release
fi
if "$asan"; then
  build_and_test clang-asan
fi
if [[ "$key" == local-engine ]]; then
  echo "gate passed, against a local engine: not recorded as passed"
else
  gate_record_passed "$key" "${options[@]}"
fi
