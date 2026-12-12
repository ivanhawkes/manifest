---
title: 'Settlement and terraforming'
description: 'Settlers in the generated frontier'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p2-ft-l12-a-generated-frontier
    references: null
---

A physical settlement and terraforming scenario in the generated frontier: settlers, equipment and
materials carried there, nothing made from nothing.

<!--more-->

**Done when** an uninhabited world is settled and grows a population.

## Must complete first

[L12](../space/p2-ft-l12-a-generated-frontier.md). Settle the environment and settlement contract;
terraforming need not come before habitation.

**Plan:** [Planetary plan](../../../planetary-development-plan.md)

## Settled (2026-12-12)

Best guesses, for the user's review ([D-170](../../../decision-ledger.md#d-170)), the smallest version that meets
the Done-when, reusing L87's colony and L12's frontier:

1. **The steps:** a generated region is published with its deposits (the survey), `StartColony` is the claim, and
   the colony's sealed habitats, oxygen and scrubbers are its life support, so a world is settled before any
   terraforming and habitability is no separate step. Opening a market waits for a venue there.
2. **Settlers are carried:** `colony.inputs` include `colony.settlerItem`, passengers, exactly
   `colony.founders` of them (1,000, 4,000 totes, a hauler's hold, a million credits at base prices, so settling
   costs about half a port). A market's passengers are their recorded source; no region loses them, as D-161
   keeps population fixed elsewhere.
3. **A colony in no economy lives on what its company delivers:** `DeliverColony` on a founded colony of a
   generated region delivers every good a need names aboard into its people's stock; as each day ends they
   consume a day of every need at the economy's rates, opening whole totes, and a need short counts the day
   short, so it does not grow. Its company pays for the provisions and gets nothing back until a venue and
   extraction come there.
4. **Terraforming waits:** moved to [L90](../../01-to-do/corporate-power/p3-ft-l90-terraforming-and-a-colonys-market.md) with the colony's
   market, the habitat and terraform skills as prerequisites, and settlers on sale.

## Built (2026-12-12)

- **Settlers** (`content`, `data`): `ColonyTuning::settlerItem`, held by the content check to an item
  `colony.inputs` carry exactly the founders of; `balance.yaml` adds 4,000 totes of `ItemPassengers`.
- **Provisions and growth** (`company`, `Concessions.cpp`): `DeliverColony` on a founded colony outside the
  scenario's economy unloads every need's goods aboard into the region's household `Stock`, as the activity
  log's `colony-provisions`; `manifest.colonies` at each day's end feeds such a colony's people from it, the
  opened totes and short days in its household's `Pantry`, then grows it as any colony grows. A founded
  colony in an economy is still `Closed` to deliveries. No new component or saved field.

## Met

In `company_expeditions` (`ExpeditionTests.cpp`): a generated system's region, no one living there, is settled
once Ada's pair opens, from its settlers, carried as passengers, its equipment and its life support, all
consumed, its founders its only people; with nothing delivered they go short a day and do not grow;
provisions are refused with no need's goods aboard and away from a venue serving it; two days' worth of every
need delivered at the pair's origin, they grow each day, consuming exactly what they eat, and once it runs out
they stop. In `content`: settlers not carrying exactly the founders are refused.

Suites run: `content`, `company_expeditions`, `company`, `travel` and `data`. No pin moved.
