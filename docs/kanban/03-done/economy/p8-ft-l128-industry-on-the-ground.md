---
title: 'Industry on the ground'
description: 'Recipes, upkeep and fuel carried by the haul'
date: '2026-12-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-26'
    due: null
    dependencies:
        - p7-ft-l49-the-physical-chain
    references: null
---

Recipes, upkeep and fuel carried by the haul.

<!--more-->

What industry uses and makes is carried between station and ground as
[L49](p7-ft-l49-the-physical-chain.md) carries households' goods and the land's. **Done when** a factory short of an
input the station holds waits for its delivery, its employer keeps enough in store that none stops for want of the haul
alone, and goods and money are conserved.

## Built (2026-12-26)

- **An employer's store on the ground** (`World::Production::store`), which recipes' inputs, ranks' upkeep, plants' fuel
  and server farms' wear come out of, and what recipes make goes on the ground to be hauled up.
- **A project's store** (`World::Project::store`): a public project starts once its last tote has landed. Its region's
  treasury pays the haul.
- **The round** (`Trade.cpp`, `Haul`) carries them, people's goods first, then industry's, projects', companies'
  extraction, and what goes up.
- **The reorder rule** (`Trade::DrawsKept`): the next use and every one that can fall within three hours.
- **Seen:** a queued project's totes still to come down, on the client's trees screen in the four languages, and what is on
  the ground and on its way in the console's `observe`.

How it works: [an employer's store](../../../economy.md#an-employers-store), [the haul](../../../economy.md#the-haul).

**Left out:** companies' own works. A port's goods, an extraction project's equipment, and a colony's and its
terraforming's goods still change hands at the station.

## Decided ([D-223](../../../decision-ledger.md#d-223))

- **An employer counts the haul both ways before it buys a recipe's inputs.** So D-220's "no price strands a region" now
  covers fuel, upkeep, projects and people's goods only. An operator who idles the factories loses its own trade.
- **A region's own goods it uses stay on the ground,** and pay no haul.
- **A new world has fuel and wear on the ground,** and nothing else of industry's.
- **The rule first designed fell short.** The larger of the next batch and three hours' use covers too little for batches of an
  hour and a half to two hours: a purchase just after a round lands two hours on. Every batch in the content takes a day, so
  nothing in play showed it.
- **A plant and a recipe that use one good share its store,** so in a shortage the recipe may take the plant's fuel. No
  region starts with both.
- **Goods no longer wanted stay on the ground.** After a ban, say, they are not sent back up.

## Exit criterion

Met. In `trade`, a recipe's input bought in the first minute sets out at the hour, lands at the second and starts the batch in
the next step; batches of seven lengths from 31 minutes to 187, their ends falling all round the hour, run 26 hours with no
idle step, and fail that with the rule first designed; a plant burns without a break for a day at four rates, and one run dry
starts again when its fuel lands. Goods that land while a factory stands idle wake it, steps passed over or taken alike, and
a save on the way carries on alike. `procurement` has a project's goods paid for once, a broke treasury's carried all the same
and a cancelled project's kept. `world` and `procurement` refuse each kind of bad store. `fixture`, `fixture_prices`,
`fixture_governance` and `fixture_development` conserve every credit and tote, the stores' included.

Five pinned world hashes moved with the bytes of the two new fields; with the fields unregistered the old pins held. Then
only `fixture_governance` and `fixture_development` moved, twice, as the design foresaw: Glaukos East's smelting upkeep is
bought ahead, and its bronze project starts an hour or two later.

**The balance** (`manifest-traders`, Release, `stargates`, fifteen bots, five days, one run each, against the branch point):

| After 120 hours | Before | After | After, Fensalir's haul at 20% |
| --- | --- | --- | --- |
| Batches under way | 207 | 208 | 206 |
| Health; happiness | 99.9; 85.5 | 99.9; 85.5 | 99.9; 85.5 |
| Regions short | 0 of 22 | 0 of 22 | 0 of 22 |
| Employers' funds | 117.8 million | 116.3 million | 115.8 million |
| Treasuries' funds | 173.0 million | 173.1 million | 173.2 million |
| Power made, of power drawn | All | All | All |
| A company's wealth | 581,688 | 572,582 | 554,640 |

- **The haul to industry changed little.** Every sum is within 2% of what it was, and the day-by-day figures follow the same
  line. One region stands out: Uppsalir's employer has 4.13 million against 4.78. The bots' trades say why, though its own
  purchases were not traced: they brought it 0.52 million of copper wire and tin, its recipes' dear inputs, in the last day
  and a half, where before the change they had brought 0.27 million in the first three.
- **A dear haul did not idle Fensalir's factories in five days.** Its station took 754,000 credits against 173,000. The
  region's employer has 8.7% less and its people 6.4% less, and the bots carried away 164 totes of turbines against 172 and
  54 of robots against 62. Finished goods are worth far more than their haul. That a dear enough haul does stop a recipe
  is shown in `trade`.

**Not checked:** the full gate, clang-tidy and the sanitisers. The screen's new line was not looked at in a picture. The
console's new line has no test of its own.
