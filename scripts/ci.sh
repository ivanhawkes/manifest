#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
werror=OFF
asan=false
tsan=false
weekly=false
release=true
log=''
tidy=false
force=false
balance=false
full=false
# The arguments as given, for the run that holds the lock: parsing below shifts them all away.
arguments=("$@")
# Lythir's width, where almost every build runs (D-051); a smaller machine sets these lower.
export CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-24}"
export CTEST_PARALLEL_LEVEL="${CTEST_PARALLEL_LEVEL:-24}"
while (($#)); do
  case "$1" in
    --werror) werror=ON ;;
    --asan) asan=true ;;
    --tsan) tsan=true ;;
    --weekly) weekly=true asan=true tsan=true full=true ;;
    --tidy) tidy=true ;;
    --skip-release) release=false ;;
    --balance) balance=true ;;
    --force) force=true ;;
    --full) full=true ;;
    --log) shift; log="${1:?--log requires a path}" ;;
    *) echo "Unknown argument: $1" >&2; exit 2 ;;
  esac
  shift
done
# Configures a tree, asking CMake's file API for the target graph scripts/affected.py reads.
configure() {
  mkdir -p "build/$1/.cmake/api/v1/query"
  touch "build/$1/.cmake/api/v1/query/codemodel-v2"
  cmake --preset "$1" -DMANIFEST_WERROR="$werror"
}
# One gate or build at a time across every worktree of both repositories (Jettison's heavy.sh). The
# build tree is configured first, so the scripts come from the engine the tree is about to build
# with, not from the previous pin's fetch.
if [[ -z "${JETTISON_HEAVY_HELD:-}" ]]; then
  configure clang-debug
  exec "$(scripts/lib/jettison.sh)/scripts/heavy.sh" scripts/ci.sh ${arguments[@]+"${arguments[@]}"}
fi
# The Jettison clang-debug is built against, whose scripts the gate runs with this repository's root.
jettison="$(scripts/lib/jettison.sh)"
if [[ -n "$log" ]]; then
  mkdir -p "$(dirname "$log")"
  exec > >(tee "$log") 2>&1
fi

# Each stage is timed, and the run ends with a line per stage, run, skipped or failed.
summary=()
current=''
started=$SECONDS
stage_start=$SECONDS
stage() {
  end_stage
  current="$1"
  stage_start=$SECONDS
  echo "==> $1"
}
end_stage() {
  [[ -z "$current" ]] || summary+=("$(printf 'ok   %5ds  %s' $((SECONDS - stage_start)) "$current")")
  current=''
}
skip() {
  end_stage
  summary+=("$(printf 'skip         %s (skipped: %s)' "$1" "$2")")
  echo "==> $1: skipped: $2"
}
complete=false
finish() {
  local status=$?
  # A signal ends the run with the status of the last command that finished, which is often 0.
  "$complete" || ((status != 0)) || status=143
  if ((status == 0)); then
    end_stage
  elif [[ -n "$current" ]]; then
    summary+=("$(printf 'FAIL %5ds  %s' $((SECONDS - stage_start)) "$current")")
  fi
  echo "--- gate summary ($((SECONDS - started)) s)"
  ((${#summary[@]} == 0)) || printf '%s\n' "${summary[@]}"
  if ((status != 0)); then
    echo "gate FAILED (exit $status)"
  elif [[ "$key" == local-engine ]]; then
    echo "gate passed, against a local engine: not recorded as passed"
  else
    gate_record_passed "$key" "${options[@]}"
  fi
  exit "$status"
}

# The gate's bookkeeping is Jettison's (scripts/lib/gate.sh): a gate that passed is not run again on
# the same inputs (--force runs it), the Markdown's links and the kanban's cards are checked on every
# run, and a pass records its tree, the base the next run's change is measured from. The engine is in
# the key by its pin; a preset built against a local engine (JETTISON_SOURCE_DIR) is not, so such a
# gate always runs everything and is not kept.
# shellcheck source=/dev/null
source "$jettison/scripts/lib/gate.sh"
options=("$werror" "$asan" "$tsan" "$weekly" "$release" "$tidy" "$balance")
local_engine() {
  grep -qs '^JETTISON_SOURCE_DIR:PATH=.' build/clang-{debug,release,asan,notui,tsan}/CMakeCache.txt
}
gate_doc_checks
head="$(gate_tree)"
key=local-engine
local_engine || key="$(gate_key_of "$head" "${options[@]}")"
if ! "$force" && [[ "$key" != local-engine ]] && gate_passed_before "$key"; then
  exit 0
fi
trap finish EXIT

# What the change since the last gate that passed with these options reaches (Jettison's
# scripts/affected.py), or everything. The game's content (data, mods, art) is read by commands no
# target lists it in, and the scripts are the gate's and the suites', so each of them reaches every
# target; the engine's pin is a CMakeLists.txt, which does already.
affected() {
  python3 "$jettison/scripts/affected.py" --root "$PWD" --base "$base" --head "$head" \
    --everything 'data/*' --everything 'mods/*' --everything 'art/*' --everything 'scripts/*' \
    --everything 'flake.*' "$@"
}
everything=true
if local_engine; then
  reach='everything: built against a local engine (JETTISON_SOURCE_DIR), whose changes no diff here shows'
elif "$full"; then
  reach='everything: --full'
elif ! base="$(gate_base "${options[@]}")"; then
  reach='everything: no gate has passed with these options and this toolchain'
else
  found="$(affected --print scope changed)"
  reach="${found%%$'\n'*}"
  if [[ "$reach" == some ]]; then
    everything=false
    read -ra changed <<<"${found#*$'\n'}"
    reach="what changed since the gate passed on tree ${base::12} reaches (${#changed[@]} files)"
  fi
fi
stage "scope: $reach"
if [[ "$reach" == documents ]]; then
  skip 'format, builds, clang-tidy and suites' 'only documents changed'
  complete=true
  exit 0
fi

stage 'format check (scripts/format-check.sh)'
./scripts/format-check.sh
# The trade scenarios (the tests labelled balance) are scripts/balance.sh's, run when the game's balance
# changes, and the gate's only with --balance.
labels=(-LE '^balance$')
if "$balance"; then
  labels=()
fi
# A tree's stages: configure, then build what the change reaches in it, then, once the command given
# after the preset and its label has run (clang-tidy, or :), its suites the change reaches; each skipped
# when it reaches none. The label is a CTest label regex, or empty: a tree that runs only the suites
# it labels (the fingerprint and smoke suites of the release and no-TUI trees in a gate).
build_and_test() {
  local preset="$1" only="$2" found targets=() suites=() filter=() select=("${labels[@]}")
  shift 2
  [[ -z "$only" ]] || select+=(-L "$only")
  stage "configure: $preset"
  configure "$preset"
  if "$everything"; then
    stage "build: $preset"
    cmake --build --preset "$preset"
  else
    found="$(affected --build-dir "build/$preset" --print targets tests)"
    {
      read -ra targets
      read -ra suites || true
    } <<<"$found"
    if ((${#targets[@]})); then
      stage "build: $preset (${#targets[@]} targets reached)"
      cmake --build --preset "$preset" --target "${targets[@]}"
    else
      skip "build: $preset" 'nothing it covers changed'
    fi
    filter=(-R "^($(IFS='|'; echo "${suites[*]}"))\$")
  fi
  "$@"
  # The suites reached that the preset and the labels leave out are not run either.
  if ! "$everything" && { ((${#suites[@]} == 0)) ||
    [[ "$(ctest --preset "$preset" "${select[@]}" "${filter[@]}" -N)" == *$'\nTotal Tests: 0'* ]]; }; then
    skip "tests: $preset" 'nothing they cover changed'
  else
    stage "tests: $preset${only:+ -L $only}${suites[*]+ (${suites[*]})}"
    ctest --preset "$preset" --no-tests=error "${select[@]}" "${filter[@]}"
  fi
}
# Only Manifest translation units, using the SDK's compile commands and tidy rules. Straight after the
# build that makes its database, before the suites: its findings are the gate's commonest failure.
# A unit unchanged since it was clean is not checked again (tidy.py's cache).
run_tidy() {
  if "$tidy"; then
    stage 'clang-tidy (Manifest units, clang-debug database)'
    python3 "$jettison/scripts/tidy.py" --root "$PWD" --sources 'source/.*\.(cpp|h)$' \
      --jobs "${MANIFEST_TIDY_JOBS:-24}"
  else
    skip clang-tidy 'no --tidy'
  fi
}
# The release and no-TUI trees run, in a gate, their builds and the suites that hold them to the debug tree's:
# the fingerprint suites that pin state hashes (the server runs release, so its hashes are debug's) and the
# smoke suites that start and serve the programs. --weekly runs every suite in both.
release_only='^(fingerprint|smoke)$'
notui_only='^smoke$'
if "$weekly"; then
  release_only=''
  notui_only=''
fi
build_and_test clang-debug '' run_tidy
# The game's command and query coverage with the development terminal interface left out.
build_and_test clang-notui "$notui_only" :
if "$release"; then
  build_and_test clang-release "$release_only" :
else
  skip clang-release '--skip-release'
fi
if "$asan"; then
  build_and_test clang-asan '' :
else
  skip clang-asan 'no --asan or --weekly'
fi
if "$tsan"; then
  build_and_test clang-tsan '' :
else
  skip clang-tsan 'no --tsan or --weekly'
fi
complete=true
