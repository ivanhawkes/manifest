# Review: types

Reviewed at `40a81d22`, 2026-12-20, by Sol 6.2 at high effort.

Decimal text and comparisons preserve exact microcredits, and the effect table checks its coverage
at compile time. The most worthwhile change is to keep the price that passed validation and use
it throughout market pricing.

## Findings

### 5. [structure] [medium] Price validation discards the value that pricing needs

**Fixed 2026-12-20.**

- **Where:** `source/game/types/src/Pricing.cpp:35` and `:42` (`BasePrice`, `IsValidBasePrice`).
  `source/game/content/src/Content.cpp:249` (`CheckItems`) and
  `source/game/sim/src/Simulation.cpp:354` (`Generate`) check the authored value.
- **Now:** Both entry points parse the same text. The predicate enforces the market ceiling, while
  the value function accepts prices above it and gives an invalid price the same value as an
  authored zero. The hosted market stores the parsed raw price, then reparses the text and
  recalculates the same market-wide price for every venue that lists the good
  (`source/game/trade/src/Trade.cpp:226`, `:304` and `:319`, `MakeRules`). Sandbox route planning
  reparses each candidate item's base price every tick (`Simulation.cpp:202`, `PlanRoutes`).
- **Better:** Give the base-price rule one parser returning an optional `Decimal` within the
  accepted range. Keep the authored text for reflection and diagnostics. Retain the parsed value
  in the sandbox when generation succeeds. In hosted rules, use the existing raw price table
  to calculate the market-wide price once per good, and apply each venue's own bias to that price.
  Keep the current quantisation points and check that existing price and replay pins hold.
- **Checked:** Read both parsers and traced the hosted and sandbox callers. The trade suite pins the
  ceiling and the resulting ask at `source/game/trade/tests/TradeTests.cpp:788`. The sandbox suite
  checks failed regeneration and exact prices at `source/game/sim/tests/SimulationTests.cpp:815`
  and `:831`. The duplicate work was counted from the call sites.
- **Effort:** medium, across the price helper, the hosted rules, sandbox generation and console
  price display.

### 6. [structure] [medium] The effect model is split between types and effects

**Fixed 2026-12-20.**

- **Where:** `source/game/types/include/manifest/types/EffectTypes.h:29`, `:137` and `:255`
  (`EffectDomain`, `kStatTable`, `ApplyEffectModifiers`) and `source/game/effects/CMakeLists.txt:2`.
- **Now:** The catalogue checks domains and `ShipStats` applies tiers, but the stat schema and
  modifier arithmetic live in the same low-level target as prices and units. Price-only users
  depend on a target that also owns the game's effect rules. The public modifier function has
  one production caller, `source/game/effects/src/ShipStats.cpp:23`. `StatUnit` and its 46 unit
  strings, plus the `Set` operator, are exercised only by the effects suite.
- **Better:** Move the effect types and stat table into `effects` and remove its dependency on
  `types`. Let content register the table from its existing `effects` dependency, preserving
  every authored key and the stat order. Keep tier arithmetic private to the effects module.
  Drop the unused unit strings and `Set` branch, and cover tier arithmetic through `ShipStats`.
- **Checked:** Read the include users and the contents of the shipped catalogue. Searched both
  source trees for `StatUnit`, `EffectOperator::Set` and `ApplyEffectModifiers`. Content's reflection
  uses keys at `source/game/content/src/Definitions.cpp:81`. L34 specifies shares per tier and
  L66 lists hulls, prices and fleet access. Neither card calls for the unused surface.
- **Effort:** medium, in the module targets, reflection include, effects suite and sandbox document.

## Looked at and sound

- The locked `clang-debug` build and `types` suite passed with CTest at 24 jobs. Both cases passed,
  with 27 assertions. Parsing and printing preserve the signed endpoints and authored precision.
- The previous settlement finding is fixed. `Cost` rounds the integer product once, and the trade
  suite covers both fur prices and a buy funded to the credit.
- The stat count and index assertions are in place, catalogue validation checks for a missing row,
  and host reflection still uses the checked table. `ShipStats` applies effects in sorted ID order,
  with contraction disabled in the Debug compile database.
- The unused decimal operators and adapters are gone. World and query use the SDK's `FindSorted`,
  and procurement keeps the position it needs for insertion.
