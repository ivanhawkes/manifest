# Build and gates

How to build Manifest, run its suites, pass the gate, and stage the distribution.
Everything runs inside `devenv shell` or the shell direnv loads, which provides clang 21,
clang-format, clang-tidy, CMake, Ninja and yq. Much of the mechanism follows Jettison's
[build and gates](../../jettison/docs/build-and-gates.md); this page says how Manifest's differs.

## Quick start

```bash
cmake --preset clang-debug
cmake --build --preset clang-debug
ctest --preset clang-debug                                   # every suite
ctest --preset clang-debug -R '^console$'                    # one suite
./scripts/ci.sh --werror --log build/gate.log                 # the gate, a large section finished
./scripts/ci.sh --werror --full --log build/gate.log          # at a card's or stage's end
./scripts/ci.sh --werror --weekly --tidy --log build/gate.log # the weekly review's run: sanitisers, full suites
```

Binary assets (images, sounds, a model's `.bin`) are in Git LFS ([D-222](decision-ledger.md#d-222)),
by `.gitattributes`. The devenv shell runs `git lfs install` for you; a checkout without LFS has
pointer files of about 130 bytes in their place, which neither the cook nor the client can read.
Commits before 2026-12-25 hold them as plain blobs.

## The SDK and the shell

Manifest builds against one Jettison commit, the [pin](glossary.md#pin):
`MANIFEST_JETTISON_REVISION` in `source/external/CMakeLists.txt`. Configuring fetches that commit
into `build/<preset>/_deps/jettison-src`. To build against a local engine instead, configure with
`-DJETTISON_SOURCE_DIR=/path/to/jettison`. A gate run so counts when that checkout is clean and at the
very commit the pin then names, so a pin move is not gated twice; at any other commit, or with changes of
its own, it is development evidence only.

The shell is the engine's: `devenv.nix`, `devenv.yaml` and `devenv.lock` are byte for byte those
of the pinned commit ([D-006](decision-ledger.md#d-006), [D-054](decision-ledger.md#d-054)). A
pin move copies all three from that commit. `scripts/check-env-parity.sh` compares them against
the pin's committed files and never reads `JETTISON_SOURCE_DIR`; `scripts/test-env-parity.sh`
tests the checker itself. CI runs both first.

Beside the engine, `source/external/CMakeLists.txt` fetches one file for the client: Noto's
`NotoSansJP-Regular.otf` and its `LICENSE`, each by URL and SHA-256, never committed
([the Japanese font](client.md#languages)). A new font or other fetched file is pinned the same way and its licence read in the source repository's own file.

The engine is added with `EXCLUDE_FROM_ALL`: configuring loads its whole SDK, but a build compiles
only the engine modules Manifest links, plus the packer. `source/external/CMakeLists.txt` is also
the import boundary: configuring fails, naming each one, unless every engine target and helper
Manifest uses exists, whether the SDK was fetched, given by `JETTISON_SOURCE_DIR` or found in a
parent project. Do not configure Jettison's install or export path, which it does not support.

## Presets

Each preset has its own build tree under `build/<preset>/`, laid out as the distribution is: the
executables in `bin/` and the packed content in `share/manifest/manifest.pack`. So
`build/clang-debug/bin/manifest_tui` runs on its own build's pack.

| Preset | What it is for |
| --- | --- |
| `clang-debug` | Debug, with the tests and the TUI. The everyday build and the compile database for clangd and clang-tidy |
| `clang-notui` | Debug with `MANIFEST_BUILD_TUI=OFF` and the engine's `JETTISON_PRESENTATION=OFF`: proves the game's commands and queries build and pass without the terminal UI or the engine's renderer and UI; the console is built and tested there too |
| `clang-release` | Release with `MANIFEST_DISTRIBUTION=ON`: the build that is shipped ([the distribution](#the-distribution-and-the-bundle)) |
| `clang-asan` | Debug with the address and undefined-behaviour sanitisers, no recovery |
| `clang-fuzz` | `clang-asan` at `-O1` with `MANIFEST_FUZZ=ON`, without the TUI, the client or the engine's presentation: the [fuzz targets](#fuzzing) |
| `clang-tsan` | Debug at `-O1` with the thread sanitiser on the engine's and the game's own code (Jettison's `JETTISON_SANITIZE=thread`, which Manifest's targets take through `manifest_warnings`), without the TUI, the client or the engine's presentation: run weekly (`--tsan`, in `--weekly`) and on demand for work shared over [threads](architecture.md#threads). Its test preset runs the suites that share work over threads, `trade`, `procurement`, `company` and the `fixture` suites, and the journal's thread, `host` and `cli_serve` |

A top-level `build/` holding `CivSim*` files is an ignored tree from before the project's rename.
It is not a current build; remove it.

### Build options

| Option | Default | Effect |
| --- | --- | --- |
| `MANIFEST_BUILD_TESTS`, `BUILD_TESTING` | on at top level | Either off omits the suites. Off when another project consumes Manifest |
| `MANIFEST_BUILD_TUI` | on at top level | Off omits the TUI and FTXUI; the development console, on the engine's text console, is built either way |
| `MANIFEST_WERROR` | off | Makes project warnings fatal. The gate's `--werror` sets it |
| `MANIFEST_FUZZ` | off | Builds the [fuzz targets](#fuzzing) and registers their seed replays as tests. The `clang-fuzz` preset sets it |
| `MANIFEST_DISTRIBUTION` | off | Links the shipped executables to run outside the build's toolchain (`cmake/Distribution.cmake`) |
| `MANIFEST_CCACHE`, `JETTISON_CCACHE` | on | Off disables the compiler cache |

The presets set the test and TUI options on, so the gate builds that configuration only. C++
module scanning is off (`CMAKE_CXX_SCAN_FOR_MODULES`), since the project uses headers; this keeps
the compile commands usable by clangd and clang-tidy as they are.

### Content in the build

`data/build.sh` turns the authored YAML under `data/` into the engine's definition records, with
mikefarah/yq v4 (the shell's is 4.54.1). The build writes them into the build tree, then stages the
mod and packs it; the pack is validated with each scenario before the suites that read it run.
Without yq, configuring fails when the tests are enabled; with `-DBUILD_TESTING=OFF` the C++
libraries build, but packing still needs yq. Run by hand, `bash data/build.sh` writes to the
source tree's `data/definitions`, and `bash data/build.sh /absolute/path` to the directory given.
How content is authored and checked is in [content](content.md).

## Suites

The suites are CTest tests, named for what they test. `ctest --test-dir build/clang-debug -N`
lists them: 112 in Debug, the sharded suites counted by shard. A module's unit tests live in its `tests/` directory; the cross-module
suites live in `source/test/`.

| Suites | What they test | Source |
| --- | --- | --- |
| `types`, `progression`, `sim` | The [sandbox](sandbox.md) modules. `sim` pins the generated and replayed state's hash | `source/game/<module>/tests` |
| `space`, `content`, `world`, `command`, `travel`, `trade`, `company`, `procurement`, `policy`, `query`, `host`, `remote` | One per [hosted world](glossary.md#hosted-world) module | `source/game/<module>/tests` |
| `company_expeditions`, `company_stargates_ports` | The `company` module's cases that start the stargates world, minutes each in a Debug build: the expeditions' file, and three port cases. Suites of their own so they run beside `company`, which runs every other case; unlabelled, so the gate runs them. All three are [sharded](#sharded-suites) | `source/game/company/tests` |
| `shard_runner_empty_shard`, `_cannot_count`, `_failed_case` | The [sharded suites](#sharded-suites)' runner, `cmake/RunShard.cmake`: a shard past the last case passes, one that cannot count the cases or whose case fails fails | `source/test` |
| `effects` | The effect catalogue against the shipped tree, and a hull's stats from it | `source/test/EffectsIntegrationTests.cpp` |
| `client_model` | The graphical client's model: the first loop played through it, Phestos to Briseis, with no window | `source/apps/client/tests` |
| `client_screens`, `client_strings`, `client_smoke` | The client's screens loaded with no problem in each language, every string key in all four languages with English's placeholders, and the engine's render test played by the client offscreen on lavapipe, its cooked model drawn by meshlets. Not in `clang-notui` | `source/apps/client` |
| `fixture` and `fixture_cruise`, `_alone`, `_prices`, `_burn`, `_traffic`, `_governance`, `_development`, `_carrier` | Whole scenarios played through the host, from the content directory and the pack. The eight long cases are suites of their own so they run side by side; `fixture` runs every other case. `_alone`, `_prices`, `_development` and `_carrier` are the [balance check](#the-balance-check)'s | `source/test/FixtureTests.cpp` |
| `data`, `packaging`, `mod` | The generated records, the packer's refusals, and the staged mod and pack mounted through the engine's VFS | `source/test/` |
| `sdk_import` | Configures Manifest under a parent with stand-in SDK targets, complete and partial, without fetching or building | `source/test/sdk-import` |
| `cli_*`, `validate_*`, `token_*` | `manifest`, `manifest-validate` and `manifest-token` run from an unrelated directory with no display: both content forms start, and bad command lines fail. `cli_serve` starts the server with no client, kills it, restarts it from its journal, stops it with SIGINT and restores its backup (`serve-smoke.sh`); `bot_smoke` runs three `manifest-bot` players through the server killed and restarted (`bot-smoke.sh`) | `source/apps/manifest/CMakeLists.txt` |
| `bundle_smoke` | The build tree run as a distribution is, every place at its default, in a new HOME (`scripts/bundle-smoke.sh`) | `source/apps/manifest/CMakeLists.txt` |
| `console` | The development console's commands, completion, history, errors and the load, generate, tick and trade-planning workflow | `source/tools/console/tests` |
| `step-budget` | One [console](console.md) case, run alone: a cruising journey through the console's long step, timed | `source/tools/console/tests` |
| `distribution` | `clang-release` only: `scripts/check-distribution.sh` on the shipped executables | `CMakeLists.txt` |

`step-budget` times only in an optimised build without sanitisers, and not on CI, so in practice
in `clang-release` on Lythir, the machine its figure was measured on. It fails when the journey
takes over half as much again as that figure (`kJourneySeconds`). A change that makes the step
dearer on purpose measures it again and moves the figure.

### Sharded suites

A suite of many slow cases is registered as CTest tests `<suite>/1` .. `<suite>/<n>` (`manifest_add_sharded_tests`,
`cmake/ManifestModule.cmake`; `SHARDS` in `manifest_add_module`), so CTest runs its cases side by side:
`company` in 12, `company_expeditions` in 22 (a case each) and `company_stargates_ports` in 3. A shard is
`cmake/RunShard.cmake`: it asks the test executable how many cases its filters select (`--count`), then runs
the ones numbered `i`, `i+n`, `i+2n`, ... each in a process of its own (`--first=k --last=k`, 0.2 s to start
the stargates world). The names and the count are fixed at configure time, so a case added is run by a shard
and the gate's `-R` selection of suites (which `affected.py` makes before the build) never goes stale; a
change to the `company` module reaches every shard, they all run the one executable. Select a suite whole with
`-R '^company/'`, or `'^company'` for all three. Doctest's own summary line counts the filtered cases in
every shard (`test cases: 22 | 22 passed`), not the ones the shard ran: to count the cases run, compare the
assertions (summed over the shards, they equal the unsharded suite's).

A full `ctest -j 24` on the 3900X (Debug, every suite) took 956 s with the three suites whole, set by
`company_expeditions` alone (955 s), and 224 to 267 s sharded, set by the longest single case (a port case,
about 160 to 220 s with the machine full, the fixtures' singles ~150 s). The suites left over 100 s are single
cases (`fixture_*`) or too even to gain from it (`trade`, `client_model`, `travel`: the run is bound by
total CPU now, about 3,800 core-seconds over 24 threads).

## The gate

The [gate](glossary.md#gate-ci) is `scripts/ci.sh`: the local check every commit passes before a
push. CI does not run it ([CI](#ci)). Its stages, in order:

1. The Markdown's links (`lychee --offline --include-fragments` over every tracked `*.md`) and the
   [kanban](kanban/README.md)'s cards (Jettison's `scripts/kanban.py --root`, and its
   `test_kanban.py`), on every run, before the cache below is read: under a second, and the only
   stage that reads `*.md`. These checks and the gate's record are Jettison's `scripts/lib/gate.sh`,
   as are the lock, tidy and fuzzing below ([Jettison's scripts](#jettisons-scripts)).
2. The scope: what the change since the last gate that passed reaches, or everything
   ([what a gate runs](#what-a-gate-runs)).
3. The format check (`scripts/format-check.sh`, clang-format 21 over `source/`).
4. `clang-debug`: configure and build, then, with `--tidy` alone, clang-tidy over Manifest's own units in
   it (Jettison's `scripts/tidy.py`), then CTest.
5. `clang-notui`: its build, then the `smoke` suites alone ([below](#the-release-and-no-tui-passes)).
6. `clang-release`: its build, then the `fingerprint` and `smoke` suites alone, unless `--skip-release`.
7. `clang-asan`: the same as Debug, with `--asan` (in `--weekly`), less the long fixture loops. Its test preset
   leaves out `fixture` and the `fixture_*` suites but `fixture_governance`: under the sanitisers each took 230
   to 630 s (2026-11-27), the stage's whole length, repeating the code the shorter suites and
   `fixture_governance` already run sanitised. The other trees run them all, but for the
   [balance check](#the-balance-check)'s.
8. `clang-tsan`: the same, with `--tsan` (in `--weekly`), the suites that share work over threads.

With `--tidy`, tidy runs straight after the build that makes its database, before any suite
([D-052](decision-ledger.md#d-052)); it is off by default, being the first step of the weekly module
review since 2026-12-13 ([clang-tidy](#clang-tidy)). A stage that fails stops the gate, and
every run ends with a summary, a line per stage: run and timed, skipped and why, or failed. The gate
is `--werror`, run when a large section of work is finished, and `--werror --full` at the end of
a card or a stage, as in [Jettison](../../jettison/docs/build-and-gates.md#the-gate): every tree built with
`-Werror`, the format and link checks, the Debug suites the change reaches (the slow `company` suites among
them, [sharded](#sharded-suites)), and the release and no-TUI trees held to them by their fingerprint and
smoke suites. The sanitisers (ASan, UBSan and LSan, then TSan), the full release and no-TUI suites and
clang-tidy are the weekly module review's, `--weekly --tidy` (the user's, 2026-12-13); under ASan the travel
suite alone takes about 245 s. Anything less than a gate is a partial run, and is reported as one. Neither runs for each push, which needs only the
touched suites and the format check (the user's, 2026-12-09;
Jettison's [coding standards](../../jettison/docs/coding-standards.md#commits)).

### The release and no-TUI passes

`clang-release` and `clang-notui` are built in every gate, but run only the suites that carry a CTest label
(`set_tests_properties(... LABELS ...)`, as `balance` does), those the change reaches; `--weekly` runs the rest.
The server runs release, so its hashes have to be debug's.

| Label | Suites | Run in |
| --- | --- | --- |
| `fingerprint` | `fixture`, `fixture_cruise`, `_burn`, `_traffic`, `_governance`, and the balance check's `_alone`, `_prices`, `_development`, `_carrier`, `_climb`, `_power`: the whole scenarios that pin a state hash | `clang-release` |
| `smoke` | `cli_directory`, `cli_pack`, `cli_default_content` (start-up from the directory and from the pack), `bundle_smoke`, `cli_serve`, `bot_smoke`, `discord_smoke`, `client_smoke`, `client_serve` | `clang-release`; `clang-notui` less `client_*`, which it does not build |

The `balance` suites stay out of a gate, the fingerprint ones among them, unless `--balance` adds them.
A new suite that pins a hash or starts and serves a program takes its label where it is registered.

### Jettison's scripts

The gate's record, the lock (`heavy.sh`), `kanban.py`, `tidy.py`, `fuzz.sh`, `symbolise-crash.sh`
and the review prompts are Jettison's, run from the engine the build uses, so they always match it and
need no checkout beside this one (the user's, 2026-12-10). `scripts/lib/jettison.sh [preset]`
(`clang-debug` by default) prints its root from the preset's `CMakeCache.txt`: `JETTISON_SOURCE_DIR`
when set, else the pinned fetch under `FETCHCONTENT_BASE_DIR`. It fails, asking for
`cmake --preset <preset>`, until that preset is configured; `balance.sh` reads `clang-release`.

```bash
"$(scripts/lib/jettison.sh)/scripts/kanban.py" --root . check
```

### `ci.sh` options

| Flag | Effect |
| --- | --- |
| `--werror` | Configures every tree with `MANIFEST_WERROR=ON` |
| `--asan` | Adds the `clang-asan` stage (weekly: [the gate](#the-gate)) |
| `--tsan` | Adds the `clang-tsan` stage, the suites that share work over threads (weekly) |
| `--weekly` | The weekly review's run: `--full --asan --tsan`, and every suite of the release and no-TUI trees; `--tidy` is added beside it |
| `--tidy` | Adds clang-tidy (off by default; the weekly module review runs it) |
| `--balance` | Adds the [balance check](#the-balance-check)'s scenarios |
| `--skip-release` | Leaves out `clang-release`, for a shorter local pass |
| `--log FILE` | Writes the whole output to the file as well |
| `--force` | Runs even when the inputs are those of a gate that passed |
| `--full` | Builds and runs everything the gate runs, not only what the change reaches; the sanitisers and the full release and no-TUI suites are `--weekly`'s |

### The balance check

The long trade scenarios are not in the gate (the user's, 2026-12-09): they are run when the game's balance
changes. They are the tests labelled `balance`.

```bash
./scripts/balance.sh          # the scenarios, then 15 ships for 120 simulated hours, about an hour
./scripts/balance.sh 30 72    # 30 ships for 72 hours
./scripts/balance.sh 15 0     # the scenarios alone, about three minutes
```

The ships are bots trading an established `stargates` world, and the run prints how its regions, classes and
companies fare. `manifest-traders --monopoly <venue> --haul <bps> --handling <bps>` has a player hold one
station's [haul and handling](economy.md#the-haul) at those rates, to set beside a run at the tuning's. A change
that moves a world hash may fail a scenario's pin here that the gate does not see.

### A gate that passed is not run again

As in [Jettison](../../jettison/docs/build-and-gates.md#a-gate-that-passed-is-not-run-again), a
gate whose inputs match one that passed exits 0 at once. The key is a digest of the working
tree's files less `*.md`, the versions of clang, clang-format, clang-tidy and CMake, and the
options, recorded under `build/gate-passed` only if it is unchanged at the end of the run. The
engine enters the key by its pin, so a tree configured with `JETTISON_SOURCE_DIR` runs every time
and is never recorded.

### What a gate runs

As in [Jettison](../../jettison/docs/build-and-gates.md#the-gate), a gate runs only what its change
reaches: the files that differ from the tree of the last gate that passed with the same options and
toolchain, kept under `build/gate-passed`. Each tree is configured with a query for CMake's file
API, and Jettison's `scripts/affected.py` maps the files to their targets, then to every target that
depends on them, and picks the suites those reach. Each tree builds only those targets and runs only
those suites; a tree with nothing reached skips its build or its suites, and says so in the
summary. With `--tidy`, clang-tidy still runs over every unit, the unchanged ones from its cache.

A run builds and runs everything with `--full`, when no gate has passed with its options, against a
local engine (its changes are not in Manifest's diff), or when the change holds a file that reaches
every target without one of its own: affected.py's list (any `CMakeLists.txt`, the engine's pin
among them, `cmake/`, the presets, the Nix and devenv files, `.clang-tidy`, `.clang-format`) and
Manifest's own, in `ci.sh`: the game's content in `data/`, `mods/` and `art/`, which the build's
commands read with no target listing it, every script, and `flake.*`. A change of documents alone
runs the document checks and nothing else.

### clang-tidy

Jettison's `scripts/tidy.py --root <manifest> --sources 'source/.*\.(cpp|h)$'` runs clang-tidy with
the checks in `.clang-tidy` on the units under `source/` alone, over `build/clang-debug`, and fails
on any finding. It skips a unit that was clean and whose compile command, includes (from
`ninja -t deps`), clang-tidy and `.clang-tidy` are unchanged since; the record is Jettison's cache,
`~/.cache/jettison/tidy`. So a run after a small change pays for little tidy. It is not in the gate (the
user's, 2026-12-13): its findings were mostly niggles, and it cost some 15 minutes of a full gate. It is
the first step of the weekly module review, run over the whole repository from this worktree:

```bash
python3 "$(scripts/lib/jettison.sh)/scripts/tidy.py" --root "$PWD" --sources 'source/.*\.(cpp|h)$' \
  --jobs 24 --summary                                      # Lythir's width
```

The review's order (clang-tidy, the sanitisers, the local model, the fixes, then Codex) is Jettison's
([the module review](../../jettison/docs/build-and-gates.md#the-module-review)); a finding is fixed when it matters, and is not a gate failure.

### Machine-specific concurrency

Concurrency is set per machine ([D-051](decision-ledger.md#d-051)). `ci.sh` and its tidy default
to 24 workers each, Lythir's width (12 cores, 24 threads), where almost every build runs. On the laptop
pass its limit:

```bash
CMAKE_BUILD_PARALLEL_LEVEL=2 CTEST_PARALLEL_LEVEL=2 MANIFEST_TIDY_JOBS=2 \
  ./scripts/ci.sh --werror --log build/gate.log
```

The three settings are independent. Read `MemAvailable` first: the memory a full-width run needs,
and the user's local AI that can hold most of it, are in Jettison's
[machine-specific concurrency](../../jettison/docs/build-and-gates.md#machine-specific-concurrency).
Run nothing else beside a build or clang-tidy.

### Lanes

Work happens in four kept worktrees beside the engine's four. The primary checkout,
`~/projects/manifest`, stays on `feature-base` for merges; each task is written and checked in
`manifest.lane-b`, `manifest.lane-c` or `manifest.lane-d`, cut from `feature-base` and merged back by
fast-forward, so one lane can wait on a cross-review while the next tasks start in the others. Work runs in batches
across both repositories' lanes: a piece is ready to merge when it builds and its suites pass, and
the gate and the format check run once on `feature-base` after the batch is merged, before a
push (Jettison's [batches](../../jettison/docs/build-and-gates.md#batches)). The engine's
`scripts/lanes.sh` lists both repositories' lanes, and a task's plan warns of any clash with the
other lanes' work before it begins. A lane builds
against the engine's pin, or against the engine lane of its letter with
`-DJETTISON_SOURCE_DIR=~/projects/jettison.lane-<letter>`. Jettison's `scripts/heavy.sh <command>` holds the
lock every lane of both repositories shares, and `ci.sh` takes it itself, so builds, suites and
gates take turns. How the lanes are kept is in Jettison's
[lanes](../../jettison/docs/build-and-gates.md#lanes).

### Gating beside the work

On Lythir a commit can also be gated in a second checkout of its own lane, so the next change can be
written while the gate runs. `build/gate-tree` is a detached worktree with its own build trees,
made once with `git worktree add --detach build/gate-tree <commit>`. For each commit gated, run
`git -C build/gate-tree checkout --detach <commit>`, then `build/gate-tree/scripts/ci.sh` with the
gate's options. While it runs nothing else builds, runs tests or runs clang-tidy (the user's rule,
2026-11-21), so the work beside it is editing alone. A failure is fixed by a later commit, before
the push.

## Verification evidence

A gate is recorded, not implied. A task's record in [history](history.md) names the commit, the
presets and stages that ran, and the log path. Gate logs are build artefacts under `build/`,
never committed. A successful configure, equal mounted content or a documentation edit is not
verification, and a partial run is not a gate ([D-007](decision-ledger.md#d-007)).

Report CI from the exact commit's run and its fetched log, apart from local evidence. Confirm any
run ID or commit SHA against a second source (`gh api`, `git ls-remote`, the remote's commit
list) before writing it down: tool output here has invented both
([the 2026-11-16 analysis](history/project-analysis-2026-11-16.md#ci-failure-analysis--2026-11-16)).

## CI

CI is not the gate ([D-116](decision-ledger.md#d-116)): the full gate ran past the runner's hour on
its two workers. `.github/workflows/ci.yml` shows instead that a clean checkout builds the
distribution and that the bundle runs on a plain Ubuntu and Debian. On an Ubuntu 24.04 runner, within
45 minutes, it:

1. checks out with LFS, then checks the shell's parity (`test-env-parity.sh`, then `check-env-parity.sh`), before Nix;
2. installs Nix and devenv 2.4.0;
3. in the shell, stages the bundle (`scripts/stage-bundle.sh`: the release build, its
   `check-distribution.sh`, the tarball);
4. outside the shell, runs it on the runner's own system (`scripts/test-bundle.sh <tarball> host`);
5. runs it in an `ubuntu:24.04` container, then in a `debian:13` one, through the runner's Docker
   (`test-bundle.sh <tarball> ubuntu:24.04`, `debian:13`): a step each, so a failure names the
   distribution, and each runs once the bundle is staged, whatever the steps before it did;
6. uploads `build/ci.log`.

It runs on each push to `feature-base`, each pull request targeting it, and by hand
(`gh workflow run ci --ref <branch>`). A push to `main` or another branch runs nothing.

### Promoting to main

`feature-base` is the integration branch; `main` only fast-forwards to a commit already verified
there ([D-053](decision-ledger.md#d-053)). `scripts/promote.sh [--check] [commit]` does it, by
default to `origin/feature-base`; `--check` stops before the push. It refuses a commit that does
not descend from `origin/main` (integrate on `feature-base` and verify there), one not on
`origin/feature-base`, and one without a completed, successful CI run of its own from a
`feature-base` push. An ancestor's run, a pull request's or a manual run does not count; a
cancelled run is re-run from Actions.

The script is the procedure, not an enforcement. The repository's one rule is the ruleset "main:
fast-forward only", which blocks force pushes to `main` and its deletion. `feature-base` has none.

## The distribution and the bundle

`clang-release` is the build that ships as a [bundle](glossary.md#bundle): `manifest`,
`manifest-token`, `manifest-validate` and `manifest_tui`, linked to load through
`/lib64/ld-linux-x86-64.so.2` with `libstdc++` static and no `RUNPATH`. Its tests therefore need a
loader at that path: on NixOS, nix-ld. Its `distribution` test fails on any symbol newer than the
[glibc floor](glossary.md#glibc-floor), 2.39 ([D-114](decision-ledger.md#d-114)); a newer symbol
the toolchain brings is bound to an older version in `source/apps/distribution/GlibcFloor.cpp`.
What the bundle holds and where it writes is in [the host](host.md).

```bash
./scripts/stage-bundle.sh                       # from a clean checkout, into build/bundle
./scripts/test-bundle.sh build/bundle/manifest-*.tar.gz            # here, Ubuntu 24.04, Debian 13
./scripts/test-bundle.sh build/bundle/manifest-*.tar.gz host       # here only, as CI does
```

`stage-bundle.sh` refuses a checkout with changes, since a bundle names its commit. It strips the
bundle's programs and keeps their debug files beside it, by build ID, in `debug-<bundle>.tar.gz`,
for crash reports. The debug files hold line tables alone (`-gline-tables-only` in `clang-release`,
which leaves the machine code unchanged), so a symbolised frame names its function, file and line ([the host](host.md#staging-and-testing-the-bundle)).
`test-bundle.sh` unpacks the tarball into a read-only directory and runs `bundle-smoke.sh` on it
under `env -i`, on this machine and in the containers named (Docker).

## Cross-review

Codex reviews Manifest's code once a week, every module, after Jettison's (Jettison's
[module review](../../jettison/docs/build-and-gates.md#the-module-review), the user's, 2026-12-11). A stage's
commits are cross-reviewed only when the user asks for it ([cross-review](glossary.md#cross-review); Jettison's
[cross-review](../../jettison/docs/build-and-gates.md#cross-review) describes the method). Manifest
has no script for it: each round's prompt is written by hand and Codex run directly, and the
prompt, which opens with Jettison's context statement (`scripts/review-context.md`, [found
so](#jettisons-scripts)), the tree's state before, the review, the transcript and the exit status are kept under
`build/reviews/<stage>/` as `round-N.prompt`, `.before`, `.md`, `.log` and `.exit`. The tree
is checked unchanged after a round. Three rounds by default; the user settles what is still open.
Every round's prompt asks, beside the bugs, for DRY, YAGNI and wrappers over dependencies, in the words of
Jettison's prompt, `scripts/cross-review-prompt.md` (the user's, 2026-12-10).

## Editors

The tracked examples are `.vscode/tasks.json.example`, `.vscode/launch.json.example` and
`.vscode/settings.json.example` ([D-055](decision-ledger.md#d-055)); the personal copies without
`.example` are ignored.

### Editor setup

```sh
cp .vscode/tasks.json.example .vscode/tasks.json
cp .vscode/launch.json.example .vscode/launch.json
cp .vscode/settings.json.example .vscode/settings.json
devenv shell -- code .
```

Start the editor from the shell, so the tasks find `cmake`, `ctest` and clang on `PATH` and
inherit the concurrency settings. The tasks are shell tasks on the `clang-debug` presets:
`CMake: configure`, then `CMake: build` (the default build task), then `CTest: test` (the default
test task). Both launches build first:

| Launch | Program | Terminal |
| --- | --- | --- |
| Simulation unit tests | `build/clang-debug/source/game/sim/manifest_sim_tests` | the debug console |
| Development TUI | `build/clang-debug/bin/manifest_tui` | the integrated terminal, which the full-screen UI needs |

The debugger is CodeLLDB (`vadimcn.vscode-lldb`) with the shell's LLDB 21, which the settings
example names as `lldb.library`; it also points the C/C++ extension at the shell's clang. On NixOS
CodeLLDB's adapter is a generic Linux binary, so the system needs `programs.nix-ld.enable = true`;
without it the adapter fails with "Could not start dynamically linked executable".

## Fuzzing

Fuzzing runs on demand, never in the gate, and only over the project's own code: the target and the
modules it calls are built with libFuzzer's coverage and no library is, as in Jettison
([its fuzzing](../../jettison/docs/build-and-gates.md#fuzzing)). The targets are the Discord
endpoint's, which reads the internet (`source/apps/discord/fuzz`):

| Target | Its input |
| --- | --- |
| `discord_request` | A request's bytes: the head parsed and screened, as from the proxy, then the body under its own signature and under the application's |
| `discord_interaction` | An interaction's body, signed as Discord signs one, against accounts of an operator, a linked player, a locked one and a banned Discord ID |

Each answer is checked as well: its body printable ASCII, and the token it hands over in no line of
the log. Jettison's `scripts/fuzz.sh --root <manifest> --sources source/apps/discord/fuzz <target>
[seconds] [libFuzzer options...]` builds the target in the `clang-fuzz` tree, holding the heavy lock,
and runs it over its kept corpus, its seeds (`seeds/<target>`) and its dictionary
(`dictionaries/<target>.dict`); `-fork=<n>`
runs it on n cores. A finding is written beside the corpus, `build/clang-fuzz/fuzz/<target>/`. Run
the targets one after the other: two builds of the tree at once collide.

## Checks not yet built

- A Markdown link and heading-anchor check over `docs/`, `README.md` and `AGENTS.md`. A checker
  is in the analysis's
  [appendix](history/project-analysis-2026-11-16.md#appendix-documentation-link-and-anchor-checker),
  not yet in `scripts/` or CI.
- The CMake dependency-closure checks of the
  [boundary assessment](history/engine-game-boundary-assessment.md#enforcement-to-implement-later).
