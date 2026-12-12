---
title: 'A climb paid for and kept going'
description: 'Poor and bought regions go on climbing'
date: '2026-12-12'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p1-ft-l79-development-by-ranks
    references: null
---

Poor and bought regions go on climbing.

<!--more-->

**Done when** an undeveloped `stargates` region can pay for its climb from its first rank to its last, and a region
the world's own trader buys goes on developing; or the user decides otherwise.

## What remains

Found while showing [L79](p1-ft-l79-development-by-ranks.md)'s climb (2026-12-12):

- **A poor region cannot pay for its climb.** At base prices the 24 ranks' goods cost some 0.9 million credits, the
  second ranks' 72,000 of it; the later ranks want machinery, robots, electronics and copper wire. The three
  undeveloped `stargates` regions start with 468,000. In the fifth trials (x15) the Briseis Shoals paid 157,000 for
  four second ranks, its treasury fell from 468,000 to 344,000 in 14 days, and as it fell its governor raised the
  wage tax from 10% to 25% and its people's happiness fell from 100 to 65. In the climb's test world Glaukos East's
  treasury fell from 5 million to 0.2 million in 130 days with no tender after day 25; what it paid out is to be
  read. Ways: an undeveloped region's income, cheaper first ranks, or a grant.
- **A bought region stops climbing.** A world's own trader holding three times a region's price buys the cheapest
  AI-run region ([D-147](../../../decision-ledger.md#d-147)), and a bought region's development policy is off until
  its governor sets it ([buying a region](../../../governance.md#buying-a-region)). An NPC sets none, so the AI
  tenders nothing more for it and its relief tenders stop, and the cheapest regions are the least developed. In
  the climb's test world, two traders given 500,000 each bought Glaukos East on the first day, and its second rank
  of agriculture was never finished. The user's to weigh: an NPC's region keeps the AI's policy, or NPCs do not buy.

## Why

The user's rule (L79): every region can survive, and develop through each age, while traders serve it.

## What was built (2026-12-12)

- **A bought region climbs on.** A region one of the world's own traders governs keeps the AI's development
  policy (`Procurement::AiDeveloped`): the AI issuer queues its next rank, tenders for it and publishes its reliefs
  as for a region the AI runs. NPCs still buy ([D-147](../../../decision-ledger.md#d-147)); a player's bought region
  is unchanged.
- **What drained the treasury** was the AI's basic income. In the climb world its people's work stayed below 95%,
  held there by variety and public works, which money cannot buy, so the governor raised the basic income a step a
  day to its most, 50,000 credits a day for 25,000 people, and kept it there: 5 million fell to 0.2 million in 130
  days, the tenders no part of it. Now it rises only while a class of its people cannot afford all the optional
  goods it wants (`Trade::Wanting`), and falls while every class can; the same world keeps 1.8 million of its 5.
- **A poor region's climb, paid for by a grant.** An undeveloped `stargates` region's 500,000 is half its
  governor's reserve (20 credits a head), so it raises the wage tax a point a day from the start whatever it
  spends; cheaper first ranks would not change that, and its own income is too small. The `stargates` world now
  grants each region's treasury 750,000 credits for each rank its developments start below the fifth
  (`climbGrant` in `data/scenario-additions/stargates.yaml`): 3.5 million for an undeveloped region.
- **Proved in `fixture_climb`**, its Glaukos East made like Briseis Shoals: 50,000 people with 5 credits each, its
  employer's million and the treasury's 500,000 with the grant. It climbs from its first rank to its last in 85
  days with its wage tax at 15% at most (25% is checked); a second case gives the traders a million each, one buys
  East as the first day ends, and East still climbs. With a 2 million grant the tax reached 45%.

**Decided:** [D-172](../../../decision-ledger.md#d-172), best guesses for the user's review.

**Pins moved:** `fixture_governance` and `fixture_development`, by the basic income alone: with the old rule
restored both pins held.

**Done when, met:** an undeveloped `stargates` region pays for its climb from its first rank to its last
(`fixture_climb`, the region made like Briseis Shoals), and a region the world's own trader buys goes on developing
(`fixture_climb`'s second case). What it lives on after the climb is [L91](../../01-to-do/economy/p1-ft-l91-a-poor-regions-income.md):
in the same world its treasury runs down after the climb and its wage tax reaches half the wages by day 120.
