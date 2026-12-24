---
title: 'Regions by kind of world'
description: 'Staple balances by a world''s kind'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies:
        - p1-ft-l06-resource-concessions-and-colonies
        - p5-ep-l31-the-power-grid-and-the-ai-economy
    references: null
---

Regions by kind of world: developed regions near self-sufficient in a complementary grain and
legume; undeveloped worlds short and growing into sufficiency; ruined advanced worlds short through
pollution, erosion and depleted soil; resource worlds importing their food and water.

<!--more-->

Which kind of world a region is on decides how much of its food it grows: written for a scenario's, drawn as its
system is for a generated one. **Done when** each kind's staple balance holds, and an undeveloped world grows into it.

**Built** ([kinds of world](../../../economy.md#kinds-of-world)):

- `Content::WorldKind` on every region. The frontier draws an undeveloped, ruined or resource world for each region it
  generates, after the system's other draws, so those are unmoved.
- A colony market and a treasury for each kind (`colony.worlds`), in place of the one `colony.market`.
- Remediation, a facility a public project builds once on a ruined world, which makes 15% more staples and water for good.
- The kind in the snapshot, the console's `concession state` and the client's Frontier screen, in all four languages, so a
  player sees it before claiming the world.

**Decided** ([D-201](../../../decision-ledger.md#d-201)), all best guesses: the weights, markets, treasuries and what
remediation costs and wins back.

- The kind is saved, with the region's deposits: the content a colony's port grows is made from it while a save loads,
  before anything could draw it again.
- A colony could be directed as any region is, but could not climb: its market priced none of the goods its projects are
  built of and its treasury had some hundred credits a day. The two kinds that farm now have both. A resource world's
  colony is as it was.
- Remediation is a facility and not a skill, whose upkeep a poor world would fail to pay.
- The scenarios are not rebalanced. Their developed regions grow well over the 100% to 110% first planned.

**Exit criterion met:** the `content` suite holds each kind, in every scenario and on the frontier, to its side of its
people's need. In `company_expeditions` an undeveloped colony grows 79% of its staples and, with two ranks of agriculture
and three of irrigation bought from its own treasury, all of them; a ruined one stays short, before its remediation and
after; and both go on alike from a save. Those colonies are supplied and kept well by the test: no run has yet had
players or bots carry one there.
