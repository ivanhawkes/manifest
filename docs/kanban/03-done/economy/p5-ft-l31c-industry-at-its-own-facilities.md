---
title: 'Industry at its own facilities'
description: 'Smelters, fabs and factories, their recipes'
date: '2026-12-23'
author: Ivan Hawkes
params:
    completionDate: '2026-12-23'
    due: null
    dependencies: null
    references:
        - p5-ep-l31-the-power-grid-and-the-ai-economy
---

Industry worked at facilities of its own: smelter, steel mill, chemical plant, refinery, polysilicon plant, chip fab,
electronics factory, battery factory, turbine works and robot factory.

<!--more-->

The [plan](../../../economy-and-development-plan.md#l31-the-power-grid-compute-and-the-ai-economy)'s ninth point, with the chip goods of its fifth, the production skills of its sixth and the
technologies they need: each facility's recipes, draw and construction project.

**Done when** a region builds a chip fab as a public project and makes logic chips there from bought inputs.

**Built:**

- Ten kinds of facility. A recipe may name one (`facility`) and is worked only where it stands, and may draw more power than
  its wages alone would (`drawTimes`). A project's `buildsPlant` is now `builds` and builds any kind, a power plant as often
  as one is needed and the rest once.
- An AI governor builds what its market has its region make goods in, once its treasury covers the goods
  (`FacilityNeeded`).
- The chip chain: high-purity quartz, polysilicon, silicon wafers, photoresist, logic chips and lithography tools, and
  electronics made of chips. `SkillIntegratedCircuits`, taught by a project, lets a region build a chip fab.
- In `stargates` each region starts with what its industry is worked in, but Straumfjordr's chip fab and Skalholt's
  electronics factory, which they build.

**Decided** ([D-197](../../../decision-ledger.md#d-197)), all best guesses: the recipes, prices, draws and construction goods.
Chips have a buyer before L31d's servers because electronics can be made of them.

**Left to other steps:** the servers' goods and technologies to [L31d](../../01-to-do/economy/p5-ft-l31d-compute-and-ai-capability.md), gallium and rare-earth ore to
[L31e](../../01-to-do/economy/p5-ft-l31e-the-later-power-plants.md), and the production skills to
[L31f](../../01-to-do/economy/p5-ft-l31f-production-skills-for-industry.md). No scenario works the refinery or the battery factory.

**Exit criterion met:** `fixture_power`'s third case has a region learn integrated circuits, tender a chip fab and make logic
chips in it of wafers and photoresist it buys, with no player. In `stargates`, with 15 funded traders, the economy after
three days was level with the run before this (health 99.0 in both, happiness 89.6 against 89.5), and Straumfjordr's fab had
8 of its 64 totes; no run has gone on until it was built. The pinned worlds did not change.
