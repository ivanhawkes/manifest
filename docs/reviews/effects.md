# Review: effects

Reviewed at `40a81d22`, 2026-12-20, by Sol 6.2 at high effort.

The catalogue is built once, reports broken definitions at start-up and agrees with the staged skill tree.
The most worthwhile change is to make hosted capacity reads evaluate only the stats they need.

## Findings

### 4. [structure] [medium] Reading one capacity rebuilds every fitted ship stat

**Fixed 2026-12-20.** `ShipStat` reads one stat in place. The fittings are still checked at each read: a
snapshot's two reads were left apart, as nothing measured shows they cost.

- **Where:** `source/game/effects/src/ShipStats.cpp:6` (`ShipStats`),
  `source/game/company/src/Company.cpp:178` and `:214` (`Fits`, `ShipStat`), and
  `source/game/query/src/Query.cpp:65` and `:69` (ship snapshot).
- **Now:** Every hold or fuel capacity read checks the fittings, builds a tier map, copies the
  hull's entire stat map and applies all the modifiers. The caller then reads one value and drops
  both maps. A ship snapshot does this twice for the same fittings. Standing policies also take
  this path when finding hold room and planning fuel.
- **Better:** Give `ShipStats` a way to evaluate the requested stats in place, starting each from
  its hull value or zero. Have company resolve and check each fitting once per evaluation and
  pass the resolved effects in sorted effect-ID order. Read both capacities in one evaluation
  when building the snapshot. Keep the purchase and restore checks, and retain the existing
  full-stat calculation through the same modifier arithmetic.
- **Checked:** Traced the reads through `source/game/policy/src/Policy.cpp:336`, `:354` and `:400`
  and the restore checks in `source/game/world/src/Identities.cpp:604` and `:672`. The repeated
  work is visible in the call paths. Its runtime cost was not measured. The effects suite pins
  modifier order, and `source/game/company/tests/CompanyTests.cpp:1069` and `:1103` cover both capacities.
- **Effort:** medium, across effects evaluation, the company capacity adapter and query.

### 5. [structure] [medium] Hull content is owned by the stat calculator

**Fixed 2026-12-20.**

- **Where:** `source/game/effects/include/manifest/effects/ShipStats.h:16` and `:30`
  (`OxygenBank`, `ShipClassSpec`), and `source/game/content/src/Definitions.cpp:123` and `:131`
  (reflection for `Manifest.OxygenBank` and `Manifest.Hull`).
- **Now:** The calculator takes a base stat map and fitted tiers. Its public header also owns
  the hull's authored name, mass, drive and life support, plus the installed oxygen tanks.
  Content includes the calculator and catalogue to expose hull records, and fills in the
  installed tanks when it loads them. Changes to hull content therefore spill into the effects
  interface even when they leave stat evaluation alone.
- **Better:** Put the two records with the other content definitions, beside the oxygen tank
  and drive definitions. Keep the reflected type names, authored keys and derived tank handling.
  Leave `ShipStats.h` with the evaluation API and its stat types, with a forward declaration
  for the catalogue if it remains a parameter.
- **Checked:** Traced `ContentSet::hulls` in `source/game/content/include/manifest/content/Content.h:71`
  and the tank derivation in `source/game/content/src/Content.cpp:2180`. Searched both source trees
  for `ShipClassSpec`, `OxygenBank` and `ShipStats.h`. The calculator uses neither record, and
  the upcoming shipyard and fleet work (L48 and L66) consumes hull content.
- **Effort:** small, in the headers, reflection and callers naming the records.

## Looked at and sound

- The locked `clang-debug` build passed. The locked `effects` suite passed at 24 CTest jobs,
  with three cases and 502 assertions.
- The previous three findings are fixed. The default catalogue retains the original construction
  diagnostic, the test gets target IDs from the staged tree, and the duplicate effect text is gone.
- The order test distinguishes multiply-then-add from the reverse, and the Debug compile
  database disables floating-point contraction in both the evaluator and modifier arithmetic.
- The hosted fitting path checks the domain, hull slot, prerequisites and exclusive group.
  The hold and fuel tests cover the two shipped upgrades, including the fuel already aboard.
