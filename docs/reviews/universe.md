# Review: universe

Reviewed at `40a81d22`, 2026-12-20, by Sol 6.2 at high effort.

The ordered name pools give the sandbox a repeatable draw, and the shipped-pool test confirms that
each world in the collision case can be found by name. The useful simplification is to put the
pool type with the configuration types its callers already share.

## Findings

### 3. [simplify] [medium] Fold the name-pool library into config

**Fixed 2026-12-20.**

- **Where:** `source/game/universe/include/manifest/universe/Universe.h:18` (`UniverseNamePools`),
  `source/game/universe/src/Universe.cpp:6` (`NameCount`), and
  `source/game/universe/CMakeLists.txt:1` (the library and its suite).
- **Now:** The library exports an ordered map alias and one sum. Both `content` and `sim` already
  depend on the header-only `config` target for their shared inputs, and both take a second
  dependency for the name pools (`source/game/content/CMakeLists.txt:7`,
  `source/game/sim/CMakeLists.txt:4`). The only production calls to the sum are the console's
  load and status messages (`source/tools/console/ManifestConsole.cpp:911` and `:953`). The
  separate boundary adds a library and a test executable for that sum.
- **Better:** Put the alias and the small inline count in a `NamePools.h` header under `config`.
  Remove the separate target and move the count test to the existing `data` suite. Preserve
  the sorted pool keys and authored name order, which feed the seeded draw under D-002.
- **Checked:** Searched both source trees for `UniverseNamePools`, `NameCount` and `name.?pool`.
  Read each caller and checked both open queues. The frontier uses the naming rule in D-167,
  and no open card calls for a separate name-pool library.
- **Effort:** Small. The type and count move with their includes, build entries, test and module docs.

## Looked at and sound

- The locked `clang-debug` build passed, as did the `universe`, `content`, `sim`, `data` and
  `console` CTest suites.
- `Content::Build` copies the names out of the registry into an owning map
  (`source/game/content/src/Content.cpp:2175`). The sandbox walks the map directly in key order
  and keeps the authored order within each pool before the engine shuffle
  (`source/game/sim/src/Simulation.cpp:270`).
- The 500-world case at seed 9 checks that every displayed name resolves to its own world
  (`source/test/DataTests.cpp:1032`). The sim suite also forces a collision between differently
  cased names and checks the ID suffix (`source/game/sim/tests/SimulationTests.cpp:262`).
