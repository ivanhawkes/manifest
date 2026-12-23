---
title: 'Production skills for industry'
description: 'Chip fabrication, electronics, robotics and more'
date: '2026-12-23'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references:
        - p5-ep-l31-the-power-grid-and-the-ai-economy
---

Skills whose ranks raise what a region's industry makes: power generation, electrical engineering, chip fabrication,
electronics assembly, data-centre operation and robotics.

<!--more-->

The [plan](../../../economy-and-development-plan.md#l31-the-power-grid-compute-and-the-ai-economy)'s sixth point. Each is ranked as mining and smelting are, its projects worked in the [facility](../../../glossary.md#facility) it is for, so
that a region without a chip fab does not learn chip fabrication.

**Done when** a `stargates` region with a chip fab ranks chip fabrication and makes more chips for it.

**Built** ([industry's skills](../../../economy.md#industrys-skills)):

- Six skills of five ranks, 30 projects, with the ranks' upkeep.
- A rank may raise what facilities of a kind make (`RankedSkill::facilities`, `Trade::FacilityRate`): a power plant's megawatts and
  a server farm's compute. Its projects are worked at any one of those.
- A region's price counts its six best ranks, as a new skill's first rank would have made it cheaper to buy.

**Decided** ([D-199](../../../decision-ledger.md#d-199)), all best guesses: a tenth a rank, the goods, and the AI capability the last ranks take.

**Left to other steps:** nuclear and fusion engineering, to [L31e](../../01-to-do/economy/p5-ft-l31e-the-later-power-plants.md) with their plants.

**Exit criterion met:** in `stargates`, given its chip fab and the goods by hand for the ships that would bring them, Straumfjordr's governor
ranks chip fabrication and its chips are worked a tenth faster. In `fixture_power`'s other new case a region with a
coal plant builds the fab with no player, learns chip fabrication only once it stands, and then power generation, its plant making
more. No `stargates` run with traders has gone on until the fab was built.
