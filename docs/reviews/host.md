# Review: area 04, the `host` module, whole

Reviewed at HEAD, 2026-12-12, by the local model (pi), whole module. `source/game/host` in full: its five public
headers, its sources, both test files, the overlay and script test data, its CMakeLists, its callers
in `source/apps/manifest`, `source/game/remote`, `source/test` and the tools. The suite passes
(`host`, 12.25 s). The module is in good shape: the journal, recovery, backup and restore paths are
tight, their invariants are checked at every read, and the tests exercise the seams a crash leaves.
One documentation omission is worth fixing.

## Findings

### F1 [minor] [confirmed] The initial-state lists omit `Trade::Stagger`

- Where: `source/game/host/include/manifest/host/Start.h:63-67` (`Start`'s comment) and
  `docs/host.md:56` (the phase table); the code at `source/game/host/src/Start.cpp:142`.
- Code:

  Start.h:65-67:
  > // scenario's state (Manifest::World::CreateInitialState), its stations (Manifest::Travel::OpenStations)
  > // the brokers' first quotes (Manifest::Trade::Quote) and its NPC traders
  > // (Manifest::Policy::ProvisionTraders).

  Start.cpp:139-143:
  > World::CreateInitialState(world, *m_pIdentities, m_content);
  > Travel::OpenStations(world, *m_pFleet);
  > Trade::Quote(world, *m_pIdentities, m_content);
  > Trade::Stagger(world, *m_pIdentities, m_content);
  > Policy::ProvisionTraders(world, *m_pRequests, *m_pIdentities, m_content);

  docs/host.md:56:
  > | Initial state | `Game::CreateInitialState` | `World::CreateInitialState`, `Travel::OpenStations`, `Trade::Quote`, `Policy::ProvisionTraders` |

- Why: `Game::CreateInitialState` calls `Trade::Stagger`, which starts every employer's first
  production batches part done (L76; `docs/economy.md:104` documents it as part of a new world's
  start). Both lists of what the initial state holds omit it, so a reader of the host's own
  documents would not know the initial economy is staggered, and would rebuild the hook from an
  incomplete description. `rg -n "Stagger" docs/host.md docs/persistence.md
  source/game/host/include/manifest/host/Start.h` finds no mention in either document.
- Verified: read Start.h:60-70, Start.cpp:137-144 and docs/host.md:50-56 with sed; ran the rg above.
**Fixed 2026-12-12** (`Trade::Stagger` is in `Start.h`'s comment and `docs/host.md`'s phase table,
51af2cf).

## What I tried that held

- `Journal::Recover`'s snapshot fallback: it throws only when the oldest of exactly two named
  snapshots fails, and replays from the world's start below two; `Prune` runs only once the
  catalogue names two, so the batches a start needs are always there (Journal.cpp:398-405, :465-470;
  the suite's one-snapshot and two-snapshot cases pass).
- The replay chain checks: world, sequence, previous identity, the batch's step against the world's
  clock, each `ran.step` inside its batch, and the head's identity; a damaged, missing, swapped or
  truncated batch or catalogue is refused by name (Journal.cpp:410-445; JournalTests' chain cases).
- A clean stop loses nothing: `Snapshot` flushes first, so a newest snapshot at `m_at` implies the
  head is at `m_at`, and `Stop` skips only in that case (Journal.cpp:552-559).
- One long `Advance` keeps the cadence a short one does: it stops at every flush and snapshot due,
  and the suite's long-versus-short case reaches the same state hash.
- The batch bound: the `static_assert` ties `kMaxBatchBytes` to the request limits, and `Flush`
  verifies the record against it (Journal.cpp:63-70, :500).
- `HostTests.cpp`'s hand-parsed pack index matches `jettison/vfs/Pack.h`'s layout: count at 12,
  index offset at 16, and a 25-byte stored entry (1 + 8 + 8 + 8).
- `Within`/`Apart`: `Core::IsWithin` includes the directory itself, so a backups path given with a
  trailing separator is refused; `Apart` is checked again after the backups directory is made, and
  both the trailing-slash and the symlink-after-".." cases are tested (Journal.cpp:236-260; the suite).
- `Validate` catches only `std::invalid_argument`, and `World::PeriodsOf`/`MarketStepsOf` throw only
  that (Periods.cpp:23-60); the content review's fix for the market cadence is in place.
- The journal's "nothing but requests may be queued" holds: the only producers of queued commands
  are `Requests::Admit` (`Requests.cpp:170`) and the journal's own replay; scripts send no command
  (D-004), and the engine's `ScriptHost` path cannot fire for Manifest's grants.
- `ActivityLog`: lines wait until `journal.Step()` passes them, so a crash takes back no written
  line; a server turn steps at most 60 (`kMostStepsATurn`, main.cpp:73), so the game day never jumps
  more than one and `CloseDay` attributes goods to the right day.
- `Restore`: refuses another build's or another world's backup before writing anything, checks every
  file twice, writes the catalogue last, and removes what it wrote on failure (Journal.cpp:640-700;
  the suite's damaged-backup cases).
- The whole `host` suite passes: `../jettison/scripts/heavy.sh ctest --test-dir build/clang-debug
  -j 4 -R '^host$' --output-on-failure` (12.25 s).

## Verdict

approve
