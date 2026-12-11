# Review: effects

Reviewed at `875b53b`, 2026-12-11, by Sol at high effort.

The module applies fitted effects in a stable order and keeps the tier arithmetic in `types`. The most
valuable change is to build the shipped catalogue once and report a broken definition where it is detected.

## Findings

### 1. [resilience] [medium] One broken default definition hides every effect and its own error

- **Where:** `source/game/effects/src/EffectCatalogue.cpp:293` (`Register`), `:350` (`Build`),
  `:382` (`Validate`) and `:404` (`Default`).
- **Now:** Adding a duplicate ID or a modifier in the wrong domain produces an error with the effect's ID.
  `Default` drops that message and returns an empty catalogue. Startup then blames the first skill that
  looks up any effect in `source/game/content/src/Content.cpp:251` (`CheckSkills`), even when its definition
  is sound. This breaks the coding standard's rule on dropped errors. Each production caller rebuilds the
  same definitions, and `Validate` repeats the domain check already done by `Register`.
- **Better:** Have `Default` return a const reference to a catalogue built once. Throw a start-up error
  containing the original diagnostic if construction fails. Check each row during insertion, remove the
  second validation pass and keep construction private. Keep synthetic definitions available inside the
  suite for checking rejection and modifier order.
- **Checked:** Traced the production calls in `source/game/content/src/Content.cpp:254`, `:357` and `:406`
  and `source/game/company/src/Company.cpp:153`. `rg -n 'EffectCatalogue' source ../jettison/source` and a
  read of the callers found public construction and validation used externally only by the effects suite.
  The suite checks duplicate IDs directly. The failure in `Default` was traced in source.
- **Effort:** small, in catalogue construction, the content and company callers and the effects suite.
- **Fixed 2026-12-11** (the catalogue is built by a constructor that checks each row as it goes in and throws `std::invalid_argument` naming the effect, `Default` returns a reference to one built on first use so start-up reports the row's own error, and `Build`, `Validate` and the public `Register` are gone).

### 2. [tests] [medium] The tree-to-catalogue test uses a hand-copied list of targets

- **Where:** `source/test/EffectsIntegrationTests.cpp:43` (`ShippedEffectIds`), `:107`
  (`ShippedEffectsIn`) and `:142` (`the_shipped_tree_and_the_shipped_catalogue_agree`).
- **Now:** The case and its domain checks read a list of 54 IDs typed into the test. Removing a skill's
  effect or retargeting it to another valid ID leaves the assertions testing the old list. The target IDs
  already live in the catalogue and in `data/skill-tree/{spaceship,shipyards,lanes,survey,habitats,law,`
  `piracy,trade,services}.yaml`. The actual content check at `source/game/content/src/Content.cpp:267`
  catches references to missing effects. The claims and domain totals in `docs/sandbox.md:170` describe
  coverage of the authored tree, which the copied list cannot give.
- **Better:** Load the staged Manifest mode once in the suite, as `LongHaulTrader` already does at `:22`.
  Take the unique nonempty `targetEffectID` values from `content.gameMode.skills` and use their looked-up
  definitions in the domain tests. Compare against the catalogue's construction rows within the test if
  orphaned catalogue entries are to fail the agreement check too.
- **Checked:** Compared all three sets with a read-only script. They agree today. The only staged content
  read in the suite supplies the hull for `ShipStats`. `source/game/content/tests/ContentTests.cpp:588`
  already exercises the content loader's missing-effect diagnostic.
- **Effort:** small, in the staged-content fixture, the effects suite and its description in the sandbox.
- **Fixed 2026-12-11** (the suite loads the staged manifest mode once and takes the target IDs from its skills; the catalogue has no iteration, so orphaned entries stay unchecked).

### 3. [yagni] [medium] Catalogue labels and descriptions duplicate skill content with no reader

- **Where:** `source/game/effects/include/manifest/effects/EffectCatalogue.h:21` (`displayName`,
  `description`) and `source/game/effects/src/EffectCatalogue.cpp:13` (`MakeEffect`).
- **Now:** All 54 catalogue entries carry two strings that callers never read. The corresponding skills
  already carry a name and description in the nine YAML files listed in finding 2. For example, both
  copies of the forward shield text agree (`source/game/effects/src/EffectCatalogue.cpp:62` and
  `data/skill-tree/spaceship.yaml:41`), while Outfitting Line and Outfitting Lines differ
  (`source/game/effects/src/EffectCatalogue.cpp:154` and `data/skill-tree/shipyards.yaml:38`).
- **Better:** Remove the two fields and their arguments from the catalogue and its test builders. Let the
  authored skills supply the words and the catalogue supply the effect IDs, domains and modifiers.
- **Checked:** `rg -n '\bEffectDefinition\b' source ../jettison/source` and a read of the lookup callers
  found only assignments to the two fields. The open shipyard, fleet and algae upgrade cards use hulls,
  offers or skills and give these fields no role.
- **Effort:** small, in the catalogue entries, their type and the effects suite.
- **Fixed 2026-12-11** (`displayName` and `description` are removed from `EffectDefinition`, `MakeEffect` and the suite's builders).

## Looked at and sound

- The locked `clang-debug` build and `effects` suite passed at 24 test jobs. The suite ran three cases
  and 510 assertions.
- `ShipStats` applies effects in sorted ID order, and its suite distinguishes multiply-then-add from the
  reverse order on the same stat. The Debug build uses `-ffp-contract=off` for the modifier arithmetic.
- The hosted fitting path checks the effect domain, slot and prerequisites before applying a purchased tier.
  The company tests cover both shipped offers, including the fuel magazine and the stock already aboard.
