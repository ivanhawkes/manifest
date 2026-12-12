---
title: 'Company colonies and puppet governments'
description: 'A colony run by a company''s puppet government'
date: '2026-12-12'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p1-ft-l06-resource-concessions-and-colonies
    references: null
---

A company-directed colony on a frontier planet and the puppet government that runs it, kept apart from the
company's concession.

<!--more-->

Moved out of [L06](p1-ft-l06-resource-concessions-and-colonies.md), whose first
slice built the concession and extraction on a static, authored planet. **Done when** a company founds a
colony on L06's frontier from supplied equipment, a source of people and suitable life support, and a
puppet government with an explicit company-control link governs it with its own public budget and policies,
its public money not the company's.

## Must complete first

Settle what a port gives on an inhabited AI world against founding a new colony, whether influence or
acquisition can extend control across a planet, the colony's source of people and its life support, and
labour for extraction (none in L06's slice).

**Plan:** [Planetary plan](../../../planetary-development-plan.md#l06)

## Settled (the user's, 2026-12-12)

Recorded as [D-161](../../../decision-ledger.md#d-161):

1. **The colony's people:** a fixed number of founders (`colony.founders`) arrive as it is founded; it then
   grows slowly while well supplied, its needs met (`colony.growthPerDay`), and not otherwise. No other
   region loses people, and population stays fixed elsewhere.
2. **A port** confers no formal control over a planet, only the leverage holding its migration and its
   imports of food and fuel already gives. On an inhabited AI world it gives nothing more.
3. **Extending across a planet:** a company with a region on a planet may take its other regions as any
   bidder does (L03's buying), but only once `company.expansionCooldownDays` (3 simulated days) have passed
   since it last gained a region there, so it cannot take a new planet at once and its rivals keep
   competing for it.
4. **Labour:** extraction needs workers from its region's people, paid wages, and robots, an authored good,
   stand in for them to cut the labour cost; the model as the economy's employers pay (wages and the wage
   tax), the smallest that does it, its numbers best guesses.
5. **The colony** is founded on L06's frontier from supplied equipment, its founders and suitable life
   support, delivered as L05's and L06's goods are; its puppet government, with an explicit company-control
   link, governs it with its own public budget and policies, its money not the company's.

## Built (2026-12-12)

**Done:** a company founds a colony on L06's frontier from supplied equipment, its founders and life support,
and a puppet government with an explicit company-control link governs it with its own budget and policies,
its public money not the company's; with the cooldown and labour above
([economy: a company's colony](../../../economy.md#a-companys-colony),
[governance: buying a region](../../../governance.md#buying-a-region)). As settled, with these choices of the
build's:

- **The colony:** `Manifest.Company.StartColony{regionId, companyId, displayName}` makes a `Kind::Colony`
  (`Colony<n>`, `World::Colony`) on a frontier region no one governs, one a region; `DeliverColony{colonyId,
  shipId}` delivers `colony.inputs` from a docked ship as an extraction's equipment is. All in, in that step,
  `colony.founders` join the region's people and a new polity of its name, directed by the sender, governs
  it, with `World::Puppet{companyId}` on its organisation as the control link. The region's treasury,
  public as ever, is the puppet's budget; its wage tax, quota, basic income and projects are set with the
  governor's commands, by the player through the puppet and never by the company, which pays nothing into
  it. A colony is founded on a region the scenario marks frontier, inhabited or not: the governance
  world's Glaukos South has 25,000 people, so its founders join them there.
- **No homeworld:** `World::GovernedBy` and `Buy`'s choice of the buyer's polity pass puppets over, so a
  colony neither stops its player founding a homeworld nor raises their regions' price, and is not for
  sale, a player directing it.
- **Growth:** `manifest.colonies`, after the extraction and before the berths, at each day's end grows a
  founded colony's region by `colony.growthPerDay` when its households went short in no interval since the
  last day's end (`World::Pantry::shortIntervals`, kept on the colony).
- **The cooldown:** founding, buying and a colony save `World::Acquired{companyId, step}` on the region;
  `Buy` refuses a company that gained a region on the planet fewer than `company.expansionCooldownDays`
  ago `LimitReached`, an existing result, the command module being another lane's.
- **Labour:** an extraction project's hour needs `extraction.workers` of its region's people, less
  `workersPerRobot` for each tote of `robotItem` installed (`DeliverExtraction` once it works, up to all
  of them); hired from those no earlier project hired that hour, each paid `wagePerWorkerHour` from its
  company's account, the region's wage tax withheld for its treasury and the rest to its households. Short
  of people or of the wages, it takes nothing from the reserves that hour, its haul still moving.
- **Tuning** (`balance.yaml`): `colony.inputs` 4 totes of habitat modules, 20 of machinery, 20 of oxygen,
  10 of scrubber cartridges, 20 of drinking water and 20 of rice (305,226 at base prices), `founders`
  1,000, `growthPerDay` 0.002 (about 6% a month); `company.expansionCooldownDays` 3;
  `extraction.workers` 100, `wagePerWorkerHour` 2 (4,800 a day), `robotItem` `ItemRobots`,
  `workersPerRobot` 5, so 20 totes (62,500 at base prices) replace them all and pay back in about two
  weeks. L06's measure now pays 14,400 in wages over the 72 hours, and returns about 84% at base prices.
- **Seen:** the snapshot's `colonies`; the console's `concession colony|supply`, its state listing
  colonies and robots; the activity log's `colony-start`, `colony-goods`, `colony-founded`,
  `extraction-wages` and `extraction-robots`. The graphical client shows none of it yet:
  [L15b](../../01-to-do/graphical-client/p3-ft-l15b-the-owners-screens.md)'s.

Tested in `company` (`ConcessionTests.cpp`: founding and each refusal, the puppet's link and Ada's policy
through it, the treasury and the company's account untouched, a homeworld still hers to found, the colony
not for sale; growth only through days supplied and none elsewhere; the cooldown refusing a second region
on the planet until its days have passed while another company buys; labour's wages and tax against a world
of robots, nothing taken without people and robots working alone, half the robots halving the wages; saves
either side of the founding, a retried delivery taking the goods once, broken saves refused;
`CompanyTests.cpp`: a governor's next purchase after the cooldown), `host` (the inventory), `travel` (the
step's order), `console`, `query`, `content`, `world`, `remote`, `data`, `procurement`, `policy`,
`trade`, `client_model`, `client_screens` and every `fixture` suite. The state hash pins in `company`,
`fixture` (twice), `fixture_alone`, `fixture_governance` and `fixture_development` moved: with `Colony`,
`Puppet` and `Acquired` unregistered every one held, so the moves are the new empty storage and a founded
homeworld's `Acquired`.

Left open: an uninhabited frontier region to found on (the generated frontier,
[L12](../../02-in-progress/space/p2-ft-l12-a-generated-frontier.md)), goods delivered to a colony whose region another
player founds first (they stay in its stock), the cooldown on a colony itself, and the client's screens.
