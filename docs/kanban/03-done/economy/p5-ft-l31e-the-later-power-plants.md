---
title: 'The later power plants'
description: 'Nuclear, wind, storage and fusion, their goods'
date: '2026-12-23'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references:
        - p5-ep-l31-the-power-grid-and-the-ai-economy
---

The rest of the power plants and the goods they take: nuclear plants, wind farms, grid battery storage and fusion.

<!--more-->

The [plan](../../../economy-and-development-plan.md#l31-the-power-grid-compute-and-the-ai-economy)'s fourth and eighth points, less what [L31a](p5-ft-l31a-a-regions-power.md) and
[L31b](p5-ft-l31b-power-in-the-stargates-world.md) built: transformers and switchgear, high-voltage cable and reactor
components; wind turbines, power electronics, inverters and rectifiers; gallium and rare-earth ore to make them of; superconductor tape; and fusion reactor cores;
with nuclear fission, superconductors and fusion power as the technologies that let a region build them, and solar panels
sold so that a solar farm can be built. Nuclear engineering and fusion engineering, the two production skills
[L31f](p5-ft-l31f-production-skills-for-industry.md) left, are ranked at the plants they are for.

**Done when** a `stargates` region that knows nuclear fission builds a nuclear plant and runs it on reactor fuel brought by
ship.

**Built** ([power](../../../economy.md#power)):

- Nuclear, wind and fusion plants and the grid battery, which keeps what the sun and wind make (`PowerPlant::stores`,
  `Trade::Unstored`); the AI's choice of plant counts one only where there is something to keep.
- Nine goods and ten recipes: reactor fuel from uranium, neodymium from rare-earth ore, transformers, high-voltage cable, reactor
  components, wind turbines, power electronics, solar panels, superconductor tape and fusion cores. Batteries are now made too.
- Nuclear fission, superconductors and fusion power; nuclear and fusion engineering, ranked to 5 at their plants.
- In `stargates`, eleven stations dig or make them and every highport trades what the plants are built of and burn.

**Decided** ([D-200](../../../decision-ledger.md#d-200)), all best guesses.

**Exit criterion met, in two parts:** in `fixture_power`, Straumfjordr in `stargates`, given fission and left one gas plant of three, has its governor
choose the nuclear plant, and, its goods given by hand, builds it and burns reactor fuel. In `manifest-traders`, with
one of its gas plants made nuclear by hand, a trader bought four totes of fuel at Jotunheimr for it on the first day, and it had all the power it
drew at each of four days' ends. As shipped, over four days the world fared as without the plants: 18,685 totes hauled against
19,044, health 98.6 against 98.7, happiness 87.5 against 87.6. By day six it had fallen a little behind: 30,258 totes against 33,315 and
seven of 22 regions short against two, with health 98.1 against 98.4 and happiness 84.5 against 84.6. The new goods may be taking
ships from food, or it may be chance, as it is one run of each: to check when balancing.

**Not seen:** a region learning fission or fusion with no help, which takes longer than any run so far; and no trader bought wind
turbines, solar panels or batteries in those four days, as no region builds what takes them.
