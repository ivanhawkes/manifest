---
title: 'Algae oxygen recycling'
description: 'A ship upgrade behind a skill node'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: null
---

Algae oxygen recycling: a ship upgrade, offered behind a new skill node that requires Life Support,
in tiers.

<!--more-->

Each tier supplies a share of the ship's daily oxygen and takes up the matching carbon dioxide, so
its tanks and cartridge are drawn more slowly; it does nothing while the ship is connected to a
station. **Done when** a ship with it reaches farther on the same tanks, through the fast-forward
and a save alike.

**Plan:** [Ships plan](../../../ships-plan.md#algae-oxygen-recycling),
[D-106](../../../decision-ledger.md#d-106), [D-202](../../../decision-ledger.md#d-202)

## Built (2026-12-24)

**Done:** a ship with the recycler draws its tanks and cartridge more slowly by its tier's share, so it
reaches farther on them, alike stepped, passed over by the fast-forward and continued from a save;
connected to a station it draws nothing, as before. Two offers, bought as cargo holds are
(`Manifest.Company.Upgrade`, the console's `fit`): `OfferLifeSupport` and `OfferAlgaeRecycler`
([companies: upgrades](../../../companies.md#upgrades)).

- **The recycler:** `SkillShipAlgaeRecycler`, three tiers, on `SkillShipLifeSupport` at tier 1, in both
  game modes. Its effect's stat is the tier (`EffectStat::AlgaeRecycler`); the shares are
  `lifeSupport.recyclerShares`, 25%, 40% and 50%, ascending, each above 0 and below 1, with one for
  every tier. 12,000 credits a tier.
- **Life Support** now does something in the hosted world: each tier's 15 days lengthen the endurance of
  the hull's oxygen bank, so it holds more tanks by the bank's own rule. They arrive empty, for Refill
  and Exchange to fill, and each weighs its type's dry mass. It no longer requires Crew Training, which
  the starter has no slot for. 9,000 credits a tier. The starter goes from three cylinders to five, six
  and eight.
- **Slots** for both on the starter, the medium freighter and the pulse carrier. The compact ship waits
  for its role.
- **One rule:** `World::DrawShare` and `World::OxygenTanks` (`manifest/world/LifeSupport.h`) serve the
  step, the skip, the route estimate, Refill, Exchange, the load check, the tonnage and the helm's days
  of oxygen.

**Left out:** the recycler takes no power, mass or hold volume, and its culture is neither bought nor
replaced; an added tank's mass is in the tonnage a burn moves, not in the collision body's. A standing
policy buys no oxygen or cartridges itself; its estimate of a route counts only what the ship will use.

**Evidence:** `company` (the prerequisite, the added tanks refilled, each tier's draw stepped and passed
over from a save, nothing drawn connected), `policy` (the estimate), `content` (the shares' refusals),
`data` (the slots and skills), `effects`, and `client_model` (the helm's days of oxygen, `HudTests.cpp`).
