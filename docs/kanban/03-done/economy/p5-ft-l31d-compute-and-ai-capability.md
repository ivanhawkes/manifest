---
title: 'Compute and AI capability'
description: 'Server farms, AI labs and the AI Age'
date: '2026-12-23'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references:
        - p5-ep-l31-the-power-grid-and-the-ai-economy
---

Server farms that turn power into compute, and AI labs that turn compute into a region's AI capability.

<!--more-->

The [plan](../../../economy-and-development-plan.md#l31-the-power-grid-compute-and-the-ai-economy)'s second and tenth points, with its AI goods and technologies.

**Done when** an AI-Age region's growth is held by compute.

**Built** ([compute](../../../economy.md#compute)):

- Two kinds of facility, the server farm, built as often as the lab wants another, and the AI lab, built once. The farms make
  exaflops for the lab, drawing power after the people and the industry and wearing out servers and cooling.
- AI capability, 0 to 1 (`World::Compute`), moving toward the share of what the lab wants that is made. It speeds the region's
  industry and its projects that teach a skill, and a project may take some of it (`ProjectDefinition::capability`).
- An AI governor builds the lab, then the farms (`DataCentreNeeded`).
- Circuit boards, rack servers, data-centre cooling, optical fibre, high-bandwidth memory and AI server racks, and a recipe for
  processors. A recipe may need a skill (`RecipeDefinition::skillId`): memory and processors need advanced lithography.
- Machine learning, and advanced lithography, learned at a chip fab with half the capability.
- The Regions screen, in four languages, the console's regions and `manifest-traders` show it.

**Decided** ([D-198](../../../decision-ledger.md#d-198)), all best guesses: the units, rates, goods and prices. Capability is lost as it
was gained, so a region must keep its farms fed.

**Left to other steps:** what AI server racks are for, to
[L31f](../../01-to-do/economy/p5-ft-l31f-production-skills-for-industry.md)'s data-centre operation.

**Exit criterion met:** `fixture_power`'s fourth case has a region with a chip fab and machine learning wait at advanced
lithography, build a lab and a server farm with no player, and learn it once its capability passes half; with its farms stopped it
falls below again.
