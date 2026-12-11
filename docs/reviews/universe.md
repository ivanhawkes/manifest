# Review: universe

Reviewed at `875b53b`, 2026-12-11, by Sol at high effort.

The module owns the loaded name pools and gives the sandbox a stable order for its seeded draw.
The most valuable change is to make each generated display name identify one world, since the
shipped pools can give two worlds the same name.

## Findings

### 1. [bug] [medium] Two generated worlds can have the same name

- **Where:** `source/game/universe/src/Universe.cpp:9` (`UniverseNamePools::AddPool`),
  `source/game/sim/src/Simulation.cpp:160` (`BuildNameDeck`), `:287` (`Generate`) and `:127`
  (`FindCivilisationIndex`).
- **Now:** The pools retain both copies of a name shared between them. The sandbox shuffles
  the entries together and cycles through ten suffixes, so two copies dealt ten places apart can
  receive the same suffix. The shipped Latin and Greek pools share 626 names under the lookup's
  ASCII case folding, including Julius (`data/universe/solar-system-names.yaml:1455` and `:4605`).
  `show "Julius Iota"` reaches only the earlier match even though `list` shows both worlds
  (`source/tools/console/ManifestConsole.cpp:763` and `:778`). This breaks the uniqueness described
  in `docs/content.md:341`. The uniqueness test at `source/game/sim/tests/SimulationTests.cpp:225`
  uses distinct names with different prefixes for each pool.
- **Better:** When assigning names in `Generate`, track display names folded with the same
  `ToLowerAscii` used by lookup. On a collision, append the new world's unique ID in parentheses.
  This keeps the seeded draw and each name's pool. Add a regression with the shipped pools that
  checks every displayed name resolves to its own world.
- **Checked:** The headless probe `build/reviews/modules/universe/name-probe` loaded the shipped
  pack and generated 500 worlds with seed 9. `Civ-50` (Greek) and `Civ-60` (Latin) both became
  `Julius Iota`. `FindCivilisation("Julius Iota")` returned `Civ-50`. The console uses that lookup.
- **Effort:** small, in sandbox name assignment and the shipped-content generation test.

**Fixed 2026-12-11** (with `docs/reviews/sim.md` finding 3: a name an earlier world has, folded as lookup folds it, gains the new world's id in parentheses, keeping the seeded draw and each name's pool; the data suite looks up all 500 shipped-pool names at seed 9, which failed on `Julius Iota` before).

### 2. [simplify] [medium] The pool API makes the generator look up every key it just copied

- **Where:** `source/game/universe/include/manifest/universe/Universe.h:16` (`UniverseNamePools`),
  `source/game/universe/src/Universe.cpp:9` to `:42`, and
  `source/game/sim/src/Simulation.cpp:165` (`BuildNameDeck`).
- **Now:** The only production caller of `PoolNames` copies the keys into a vector and calls
  `Find` on each, with the missing-pool fallback unreachable in that walk. The only production
  builder inserts one entry per checked registry record
  (`source/game/content/src/Content.cpp:336` and `:1841`). Its records already have unique keys.
  Pool replacement and the empty-vector fallback are exercised only by the universe suite. The
  replacement case at `source/game/universe/tests/UniverseTests.cpp:32` inserts identical values
  twice and would also pass if the second insert were ignored.
- **Better:** Use an owning ordered map for `UniverseNamePools`, following the value maps already
  in `source/game/content/include/manifest/content/Content.h:77`. Build it with `emplace` and
  traverse it once as `[pool, names]`. Keep the total-name count used by the console and preserve
  pool key order and the authored order inside each pool. Use the content and simulation tests
  to cover those behaviours.
- **Checked:** `rg 'UniverseNamePools|AddPool|PoolNames|(names|pools)[.]Find' source ../jettison/source`
  and a read of the name-pool hits. The open frontier and region supply cards (L12 and L42)
  call for generated places and leave the container API open.
- **Effort:** small, in the pool type, its content builder, the sandbox, console and tests.

**Fixed 2026-12-11** (`UniverseNamePools` is an ordered map of each pool's names with a free `NameCount`; content builds it with `emplace`, the sandbox walks it once as `[pool, names]`, and the content and simulation tests cover its order).

## Looked at and sound

- The locked `clang-debug` build and `universe` CTest suite passed.
- The content set owns the strings after its temporary registry is destroyed. Pool key order
  and in-pool order are stable, and the caller uses Jettison's PCG32 and Fisher–Yates as D-002 specifies.
