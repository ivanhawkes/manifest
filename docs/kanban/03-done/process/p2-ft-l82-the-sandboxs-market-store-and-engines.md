---
title: 'The sandbox''s market, store and engines'
description: 'Dead sandbox code deleted; EnTT used directly'
date: '2026-12-10'
author: Ivan Hawkes
params:
    completionDate: '2026-12-10'
    due: null
    dependencies: null
    references: null
---

The sandbox's marketplace, its store over EnTT and the effect engines on it, which nothing hosted or
in the console ran, deleted, with what then had no caller.

<!--more-->

The task: delete the `market` module (`MarketplaceService` and its suite), the `ecs` module
(`EntityStore`, Manifest's facade over EnTT, and its components) and the effect engines nothing
hosted uses (`CivilisationEffectEngine`, and the parts of `ShipEffectEngine` and
`EffectCatalogue` only tests and the market called), keeping what the hosted game borrows: the
catalogue's `Default`, `Has` and `Find`, a hull's stats, the skill-tree records, the price
formulas and `ProgressionManager::Build` (the user's, 2026-12-10,
[D-152](../../../decision-ledger.md#d-152)). **Done when** the modules are gone, the hosted game
works as before and no pinned world hash moves.

## Record

Done 2026-12-10: 169 lines of source added and 9,937 deleted.

- Deleted: `source/game/market` (`Marketplace.h`, `Marketplace.cpp`, `MarketplaceTests.cpp`),
  `source/game/ecs` (`EntityStore`, `Components`, `EcsTests.cpp`), `CivilisationEffects.h` and
  `.cpp`, every `ShipEffectEngine` member over the store, the catalogue's `Clear`, `EffectIds`,
  `EffectIdsInDomain`, `EffectCount`, `EffectsMissingFrom`, `EffectsUnusedBy`, `CoversTree`
  and its six per-domain statics, `Core::EffectOrigin` and `DescribeEffectOrigin` (the engines'
  skill or technology), and `ProgressionManager::CanUpgrade`, which then had no caller. The
  `ecs` and `market` suites go with them.
- Reshaped: `ShipEffectEngine.h` is `ShipStats.h`, holding `ShipClassSpec` and a free
  `Core::ShipStats(catalogue, base, tiers)`, what `ShipEffectEngine::Stats` did; `company`
  keeps the default catalogue in its rules and calls it. The `effects` module depends on `types`
  alone. The `effects` suite keeps the catalogue against the shipped tree's 54 ids, the stat
  table and the operators, now through `ShipStats`.
- The console's sandbox commands used none of it, so none was removed.

Exit criterion as met: `clang-debug` built through `heavy.sh`, and its 71 suites passed at 24
jobs, the fixtures' pinned world hashes unchanged.
