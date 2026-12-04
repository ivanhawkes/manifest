---
title: 'Stage 2: validated content'
description: 'The schema, definitions and one content set'
date: '2026-11-18'
author: Ivan Hawkes
params:
    completionDate: '2026-11-19'
    due: null
    dependencies: null
    references: null
---

Stage 2: validated content (2026-11-18 to 11-19).

<!--more-->

Task records as they were written at the time, newest first. Moved from `docs/history.md` on
2026-11-25; the [history index](../../../history.md) lists every record.

## Stage 2 cross-review — 2026-11-19

Codex reviewed `aa56443..f715040` in two rounds (`build/reviews/stage-2`). Three findings, each
fixed:

- **F1:** D-064 moved copper, tin and bronze to the tonne but left `RecipeBronze` at 9 + 1 → 10,
  a thousand times the selected 9 kg + 1 kg → 10 kg. Now `0.009 + 0.001 → 0.01`; the `data` suite
  checks every project and recipe quantity in kilograms.
- **F2:** served regions needed only the venue's system; the regional plan has a port serve its own
  planet's regions. `Content.cpp` now requires the venue's planet, and the C01 row says so.
- **F3:** the gate's skip key could not see cached build options or the formatter and tidy versions.
  The presets now set every option a stage reads (`BUILD_TESTING` included, round 2), the key holds
  `clang-format` and `clang-tidy`'s versions, and CTest fails a run that finds no tests. Jettison's
  gate had the same key and is fixed alike.

Round 2 resolved F1 and F2 and left F3 open on `BUILD_TESTING` alone, fixed after it; the two rounds
being spent, no third ran.

## Unknown retired — 2026-11-19

[D-071](../../../decision-ledger.md#d-071): the user retired the empty fallback `CategoryUnknown`.
The legacy `data/core-config/` files, outside the build, keep it as they keep
`CategoryCollectibles`.

## Station names — 2026-11-19

The user chose Old Norse for the generated universe's station names, beside Latin for systems and
Greek for planets, each unique among its kind: 634 names in `data/universe/station-names.yaml`,
none in the other two pools. Not loaded yet: the world generator deals from every pool
`build.sh` writes, so the file waits for station generation. Committed without the gate, at the
user's word.

## Collectibles retired — 2026-11-19

[D-069](../../../decision-ledger.md#d-069): the user retired the empty `CategoryCollectibles`.
Committed without the gate, at the user's word.

## Twenty-four more goods, and the humans — 2026-11-19

[D-068](../../../decision-ledger.md#d-068): the 21 goods just outside D-066's 30, natural gas by the
new
`MMBtu`, and the user's `CategoryHumans` with slaves, passengers, prisoners and tourists in
`humans.yaml` (renamed from `slaves.yaml`, and `build.sh` with it); `drugs.yaml` joins the list.
`data`'s shared-word check takes machinery in place of the retired slaves shelf.

Evidence, on Lythir: `./scripts/ci.sh --werror --asan --tidy` passed 21 of 21 in each of
`clang-debug`, `clang-release` and `clang-asan`, and tidy clean.

## Astralis at 30 goods — 2026-11-19

[D-067](../../../decision-ledger.md#d-067): the user allowed Astralis 30 goods; the ten added are
listed there.

Evidence, on Lythir: `./scripts/ci.sh --werror --asan --tidy` passed 21 of 21 in each of
`clang-debug`, `clang-release` and `clang-asan`, and tidy clean.

## Thirty new goods — 2026-11-19

[D-066](../../../decision-ledger.md#d-066): the goods that give the empty crafts, categories and
ages a product, at the 2026-11-19 quotes where they trade and estimates where they do not (both in
[the model](../../../content.md)). Two units join, `CubicMetre` and `Barrel`; five files join
`build.sh`'s list; Astralis's 20 are re-ranked with the new industrial goods. No test named the old
list's six.

Evidence, on Lythir: `./scripts/ci.sh --werror --asan --tidy` passed 21 of 21 in each of
`clang-debug`, `clang-release` and `clang-asan`, and tidy clean.

## Astralis's goods and the alloys — 2026-11-19

[D-065](../../../decision-ledger.md#d-065): Astralis's placeholder items are replaced by the 20
goods an
industrial-age world trades most, all already defined; brass and bronze move to `CategoryAlloys`.
`content`'s refusal of the trading fixture under Astralis now names lime, the first fixture good
the mode lacks, and the patch test appends silver, which it also lacks.

Evidence, on Lythir: `./scripts/ci.sh --werror --asan --tidy` passed 21 of 21 in each of
`clang-debug`, `clang-release` and `clang-asan`, and tidy clean.

## Units, today's prices and the item files — 2026-11-19

[D-064](../../../decision-ledger.md#d-064): every good trades in its real market's unit, with three
new units (`Tonne`, `TroyOunce`, `Carat`) and `Gram` retired, at the 2026-11-19 quotes sourced in
[the model](../../../content.md). The fixtures' markets, the food need (0.5 t per 1,000 a day) and
the Bronze project's inputs (0.09 t and 0.01 t) are converted; the recipe's 9:1 is a ratio and
stands. `misc.yaml` is eleven family files, `build.sh` lists them, and CMake's glob already finds
them. Seed and draft prices without a market are unchanged in value.

Evidence, on Lythir: `./scripts/ci.sh --werror --asan --tidy` passed 21 of 21 in each of
`clang-debug`, `clang-release` and `clang-asan`, and tidy clean.

## The item categories and ages reviewed — 2026-11-19

The user left the first-draft categories and ages open to improvement; the revision is
[D-063](../../../decision-ledger.md#d-063). `misc.yaml` and the Manifest mode's list are regrouped
under the new ages, the unsorted goods among them, and antimony and neodymium move to `metals.yaml`.
Units were not in scope: potassium ingots, bread, flour and home appliances are still authored by
the kilolitre, as are the bulk solids.

Evidence, on Lythir: `./scripts/ci.sh --werror --asan --tidy` passed 21 of 21 in each of
`clang-debug`, `clang-release` and `clang-asan`, and tidy clean, with no test changed.

## Cards

- [x] [The Stage 2 schema contract](../../03-done/foundation/p2-ft-c01-the-stage-2-schema-contract.md)
- [x] [Definitions through the registry](../../03-done/foundation/p2-ft-c02-definitions-through-the-registry.md)
- [x] [One validated content set](../../03-done/foundation/p2-ft-c03-one-validated-content-set.md)
- [x] [Items, hulls and the balance record](../../03-done/foundation/p2-ft-c04-items-hulls-and-the-balance-record.md)
- [x] [The trading and governance scenarios](../../03-done/foundation/p2-ft-c05-the-trading-and-governance-scenarios.md)
- [x] [The validator and the host's options](../../03-done/foundation/p2-ft-c06-the-validator-and-the-hosts-options.md)
- [x] [The validation build graph](../../03-done/foundation/p2-ft-c07-the-validation-build-graph.md)
- [x] [Stage 2 closed](../../03-done/foundation/p2-ft-c08-stage-2-closed.md)
- [x] [Jettison's ship and station records](../../03-done/foundation/p2-ft-c09-jettisons-ship-and-station-records.md)
