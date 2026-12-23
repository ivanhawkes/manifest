---
title: 'A region''s power'
description: 'Its plants, their fuel and the shortfall'
date: '2026-12-23'
author: Ivan Hawkes
params:
    completionDate: '2026-12-23'
    due: null
    dependencies: null
    references:
        - p5-ep-l31-the-power-grid-and-the-ai-economy
---

A region's power balance: plants that burn fuel bought at its market, what its people and industry draw,
a shortfall that serves its people first, and new plants as public projects.

<!--more-->

The first step of [L31](../../00-epics/economy/p5-ep-l31-the-power-grid-and-the-ai-economy.md). **Done when** a region
grows into a shortfall, tenders a plant and recovers.

## Built (2026-12-23)

- Coal plants, gas plants and solar farms, as [facilities](../../../glossary.md#facility) (`power.plants`), and each
  region's balance worked out on every economic turn ([power](../../../economy.md#power)).
- `ProjectElectrification`, which teaches `SkillElectrification`, and a project for each plant, which can be worked
  again for another. An AI governor queues a plant ahead of its port and its ranks.
- A new good, turbine sets (`ItemTurbines`), which electrification and the coal and gas plants take.

## Decided (best guesses, for the user's review)

[D-196](../../../decision-ledger.md#d-196) lists them. The ones that matter most: the region's employer pays for the
fuel, and power is free to those who use it; and coal and gas burn at a tenth of what they really do.

**Exit criterion met:** `fixture_power` runs a region with one coal plant and two of the world's own traders. With its
people doubled by hand, they keep their power and its industry falls short; its governor tenders a plant, the traders
supply it, and it has all it draws again. With the new component left unregistered every pinned world hash held, so a
region with no plant is unchanged.

**No shipped scenario has power yet:** none sells turbines, so no region there can electrify, and no screen shows a
region's power. Both are [L31b](../../01-to-do/economy/p5-ft-l31b-power-goods-and-the-other-plants.md).
