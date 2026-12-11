# Review: types

Reviewed at `875b53b`, 2026-12-11, by Sol at high effort.

The module parses and compares prices exactly, and the shipped effect stats share their metadata with
content reflection. The most valuable change is to carry the exact price through to whole-credit
settlement so ordinary fills and reservations round as specified.

## Findings

### 1. [bug] [medium] Converting prices to double misrounds ordinary fills and reservations

- **Where:** `source/game/types/include/manifest/types/Decimal.h:53` (`ToDouble`) and
  `source/game/trade/src/Trade.cpp:427` (`Cost`), called for escrow at `:442` and fills at `:738`.
- **Now:** `Cost` converts the price to double-precision credits before multiplying by the quantity.
  Furs ship at 18.75 units per tote (`data/trade-items/animal-products.yaml:27`,
  `source/game/content/src/Content.cpp:2027`). A tote at 66.32 credits per fur costs exactly 1,243.5,
  but the fill settles at 1,243 before fees. At 67.04 the exact cost is 1,257, but the buy reserves
  1,258 per tote before fees. The extra credit per tote can block a fully funded buy. These results
  break D-083's rounding rules in `docs/pricing.md:223`.
- **Better:** In `Cost`, multiply raw microcredits by the quantity and round the quotient in credits
  once. For an exact result with a `double` quantity, multiply the raw integer by the quantity's
  binary significand in 128 bits and apply its exponent and the credit scale when rounding. Keep the
  range check. Cover both fur prices in the trade suite, including a buy funded to the credit.
- **Checked:** `build/reviews/modules/types/cost-probe.cpp`, linked against the Debug trade library,
  returned 1,243 and 1,258 for the two cases. Read the maker fill and the reservation debit in `Post`.
- **Effort:** medium, in the price-to-credit conversion, trade tests and the pricing document.

**Fixed 2026-12-11** (`Cost` multiplies the raw price by the units exactly in 128 bits and rounds once, a half up, so the furs cost 1,244 and 1,257 a tote and a buy funded to the credit rests, both failing before; the units are a whole count as it is or their decimal to 15 significant digits, not the binary significand proposed, which read an authored 0.0975 a tote as 0.0975000000000000033 and reserved 40 credits for a 39-credit tote in the governance fixture).

### 2. [resilience] [medium] The stat table can silently omit a newly added effect stat

- **Where:** `source/game/types/include/manifest/types/EffectTypes.h:52` and `:134` (`EffectStat`,
  `kStatTable`), `source/game/types/src/EffectTypes.cpp:14` (the assertion) and `:71` (`StatDomain`).
- **Now:** The assertion checks the rows that exist and compares the last one with `EducationCoverage`.
  Appending a stat to the enum alone passes that check. Hull reflection registers only the table's
  rows (`source/game/content/src/Definitions.cpp:81`), so YAML cannot name the new stat. The default
  `Ship` fallback also lets a ship modifier for the missing stat pass the catalogue's domain check
  (`source/game/effects/src/EffectCatalogue.cpp:325`).
- **Better:** Put a count sentinel at the end of `EffectStat`, let the array infer its size, and check
  that the size matches the sentinel and each row is at its enum index. Use that checked order for
  direct lookup. Have catalogue validation refuse a stat with no row. Preserve every authored key.
- **Checked:** Clang accepted `EffectTypes.cpp` with an extra enumerator after `EducationCoverage` in
  a scratch compile. The reflection test at `source/game/content/tests/ContentTests.cpp:1314` also
  walks only the existing rows. Read the catalogue's domain check and the metadata fallback.
- **Effort:** small, in the stat table, catalogue validation and its tests.
- **Fixed 2026-12-11** (`EffectStat` ends in a `Count` sentinel, `kStatTable` infers its size and is checked to match it with each row at its index, lookups index the table, and the catalogue refuses a stat with no row).

### 3. [yagni] [medium] Decimal exposes arithmetic and formatting with no production caller

- **Where:** `source/game/types/include/manifest/types/Decimal.h:113` (`TryAdd`, `TrySubtract`,
  `TryDivide`), `:132` (arithmetic operators) and `:193` (literal and formatting adapters).
- **Now:** The only production use of these arithmetic operators is `Decimal::Max() / 52` in
  `source/game/sim/src/Simulation.cpp:425`. Addition, subtraction and their compound forms expose a
  second arithmetic interface alongside the checked helpers. The literal is used in the `types`
  suite, and the console prints prices through `ToString` or its separate two-place display.
- **Better:** Compute the base-price ceiling in raw microcredits once. Remove the arithmetic API and
  unused formatting adapters, and put any literal or diagnostic formatting the tests need in that
  suite. Keep parsing, comparison and the conversions callers use.
- **Checked:** `rg -n 'Decimal|TryAdd|TrySubtract|TryDivide|[0-9]_dec\b' source ../jettison/source`
  and a read of the price call sites. Console output uses `source/tools/console/ManifestConsole.cpp:83`
  and `:848`. The open cards in both queues specify no use for those operators or adapters.
- **Effort:** small, in `Decimal.h`, the base-price check, the types suite and the pricing document.

**Fixed 2026-12-11** (with `docs/reviews/sim.md` finding 2: the base-price ceiling is computed once in raw microcredits in `Pricing.cpp`, and `TryAdd`, `TrySubtract`, `TryDivide`, the arithmetic operators, `_dec`, `<<` and the `std::format` adapter are gone; the types suite uses `FromRaw`).

### 4. [dry] [medium] The engine repeats the sorted lookup already shared in Manifest

- **Where:** `source/game/types/include/manifest/types/Sorted.h:13` (`FindSorted`).
- **Now:** World and query share the lower-bound, equality and miss checks. Procurement repeats them
  in `source/game/procurement/src/Procurement.cpp:680` (`Delivers`). Jettison repeats them in
  `../jettison/source/engine/sim/include/jettison/sim/Snapshot.h:139` (`Snapshot::Get`),
  `../jettison/source/engine/sim/src/Snapshot.cpp:128` (`Snapshot::FindSample`),
  `../jettison/source/engine/vfs/src/Pack.cpp:301` (`Lookup`),
  `../jettison/source/engine/physics/src/PhysicsWorld.cpp:1723` (the placement lookup),
  `../jettison/source/engine/render/src/vulkan/Renderer.cpp:1966` and `:2911` (LOD history and
  `DrawnLevel`), and `../jettison/source/engine/render/src/vulkan/SceneDraws.cpp:352`
  (`SelectAuthoredLevels`). Each caller repeats what a miss means and which key proves a hit.
- **Better:** Move `FindSorted` to Jettison's `core`, use it at the exact-match sites and pull it back
  into Manifest through the SDK pin. Keep `lower_bound` at sites that need an insertion position or
  the start of a scan.
- **Checked:** Read the `lower_bound` hits in both source trees. The exact-match cases in the engine
  also exist at the SDK pin. The earlier audit (`../jettison/docs/reviews/dry-yagni.md:615`, H18)
  listed only Manifest consumers.
- **Effort:** medium, across the engine consumers, Manifest's lookup sites and an SDK pin update.

**Fixed 2026-12-11** (the engine side in Jettison `cdebd54c`, pinned in `53a75d2`: world and query call `Jettison::Core::FindSorted` and Manifest's `Sorted.h` and its test are gone; `Delivers` keeps `lower_bound`, since a missing holding is inserted at its position).

## Looked at and sound

- The locked `clang-debug` build and `types` suite passed. The suite ran four cases and 40 assertions.
- Decimal text parsing checks the signed limits and rejects excess nonzero precision. Exact text
  output handles the smallest representable value without negating it as a signed integer.
- Stat modifiers apply in sorted effect ID order in `ShipStats`, and the Debug compile database shows
  contraction disabled in `EffectTypes.cpp`, in line with D-002.
- `FindSorted` covers a missing interior key and a key past the end, and preserves constness for
  snapshot reads. The world and query callers use sorted storage.
