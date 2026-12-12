---
title: 'A generated frontier'
description: 'New systems published during live play'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p2-ft-l11-rival-connections
        - p1-ft-l06-resource-concessions-and-colonies
    references: null
---

A generated frontier: new systems published deterministically during live play, at the edge of the
map, without moving established ones.

<!--more-->

**Done when** a system is generated, published atomically and recovered after a crash.

## Decided (the user's, 2026-12-08)

- **When the map grows:** new systems are added as players crowd it, by the ratio of ships to people, planets
  and stations at which goods still get made and hauled.

## The ratio so far (2026-12-08)

An upper bound, not yet the number to build on. Starter ships on autopilot in the `stargates` world, 48 hours
(`manifest-traders`), 24 stations over 11 planets; a company starts with 25,000 credits:

| Ships | People | People a ship | Ships a station | Ships a planet | Credits after 24 h | After 48 h | Idle |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 30 | 1,900,000 | 63,000 | 1.25 | 2.7 | 32,064 | 30,540 | 43% |
| 60 | 3,800,000 | 63,000 | 2.5 | 5.5 | 31,278 | 29,269 | 47% |
| 60 | 1,900,000 | 32,000 | 2.5 | 5.5 | 24,114 | 23,008 | 66% |
| 120 | 1,900,000 | 16,000 | 5 | 11 | 23,270 | 22,652 | 86% |

- **People, and what they make and want, count for more than stations:** twice the people on the same stations
  kept twice the ships at much the same earnings.
- **At 63,000 people a ship the second day already lost money,** the first living off the opening price gaps.
  So a map needs more people a ship than that, with supply staggered and ships weighing volumes
  ([L76](../players-tools/p1-ft-l76-auto-trading-worse-than-a-player.md)).
- **Too few haulers fails too:** with one ship, shortages spread from day 4 and every region was at 0 health by day
  12. Each starts with about ten days' stock, so 48 hours cannot show whether a fleet keeps people supplied.

Then 15 days on the rules of 2e641a6, one run each:

| Ships | People | People a ship | Credits after 5 days | After 15 | Earned a day, last 5 |
| --- | --- | --- | --- | --- | --- |
| 15 | 1,900,000 | 127,000 | 60,430 | 102,504 | 3,547 |
| 30 | 1,900,000 | 63,000 | 38,217 | 45,140 | 811 |
| 60 | 3,800,000 | 63,000 | 38,351 | 45,106 | 649 |
| 60 | 1,900,000 | 32,000 | 29,695 | 29,388 | -90 |

- **People a ship is the measure:** at 63,000 the two worlds ended within 34 credits of each other. At 32,000 a
  ship earns nothing, and at 127,000 it earns well.
- **Every fleet kept people fed,** so fewer ships than these, not more, is where hauling fails. The regions that
  died lacked water no ship could afford to bring
  ([L76](../players-tools/p1-ft-l76-auto-trading-worse-than-a-player.md#the-15-day-runs-2026-12-08)).

## Must complete first

[L11](p2-ft-l11-rival-connections.md),
[L06](../corporate-power/p1-ft-l06-resource-concessions-and-colonies.md).

**Plan:** [Space plan](../../../space-plan.md#a-generated-frontier-l12)

## Settled (2026-12-12)

What the user's rule left open, settled as best guesses from it and the plan
([D-167](../../../decision-ledger.md#d-167)):

1. **People a ship is the measure,** as the runs above showed: at the end of every `frontier.intervalDays` (7), while
   the world has fewer people than `frontier.peoplePerShip` (63,000) for each ship, all its regions' people over
   all its ships, one system is generated; so at most one a week, however crowded. 63,000 is where a ship's
   earnings fell to 811 credits a day and its second day lost money; at 32,000 it earned nothing. Planets and
   stations are not counted: twice the people on the same stations kept twice the ships.
2. **Made from the seed and the count:** the world's generator's state, which nothing else draws on, so its seed,
   and the number generated so far, `SystemFrontier<n>`: the scenario's first star, planet and gate site over it as
   models (its ring's shape defined already); one to `frontier.mostPlanets` (3) planets lettered b on, the first 0.6
   to 1.4 times the model planet's distance from its star and each next 1.7 times the last; on each a gate site and
   a frontier region no one lives in or governs, its deposits each of `frontier.deposits` (480 totes of copper and
   of tin), half to all of it.
3. **At the edge:** `frontier.edgeLightYears` (4, Pylos from Tiryns) beyond the system farthest from the galaxy's
   middle, at a drawn angle in its plane, so at least that far from every system and none established moves.
4. **Published whole, the step's last:** its record, frame, gates and regions in one step, after the observation,
   which reads the identities it creates; a replay generates it again.
5. **Reached by an expedition alone,** to its gate site (or a site of its own, as L11's); with no venue there, an
   open pair's origin venue serves its regions, as it holds the pair's store (D-165), so a colony's goods are
   delivered there. Its people are in no economy, so its households are never supplied and it does not grow.

## Built (2026-12-12)

- **Generated systems** (`space`): `Space::GeneratedSystem`, a system's definition and its place in the galaxy, on
  the entity holding its frame as a `Physics::RunTimeFrame`; `AttachGateSites` makes its frame from it with any
  gate sites; `StarSystems::Defined` and `Find` given the registry, and `Gates::MakeGates` and `AddSite`, take it as
  a defined system.
- **The frontier's system** (`company`, `Frontier.cpp`): `manifest.frontier`, the step's last, after the berths and
  the observation, measuring and generating as settled; `World::CreateRegion`, the scenario's region creation
  taken out of `CreateInitialState` for it; the activity log's `frontier-generated`.
- **Expeditions** fly to a generated system by its place (`Expeditions.cpp`), a link at either end counted as
  taking its jump point; a colony's goods are delivered at an open pair's origin to a generated region, which
  does not grow (`Concessions.cpp`).
- **Tuning:** `frontier` in `balance.yaml`, held by the content check.
- **Saves:** `Space.GeneratedSystem` in the state inventory.

## Met

In `company_expeditions` (`ExpeditionTests.cpp`): the stargates world, with two ships for its people, grows nothing;
crowded, nothing until the interval's last step, then one system at least 4 light years from every system, an
activity telling it, its planets each with a gate and an empty frontier region of no one's with its deposits;
another the next interval, the first unchanged; another world from the same seed generating the same first system.
A save before the generating step holds no system, frame, gate or region, and replayed from it the step makes the
same world; the save after holds them all; one whose system breaks a system's rules does not load. A colony
started on its first planet's region is refused its goods until Ada's expedition from Ariadne's gate site reaches
the generated system's gate site, flying the light years between their positions, comes out in its frame and
opens its pair; then, delivered at Bifrost, it is founded, its founders the only people there, and they do not
grow. In `host` (`JournalTests.cpp`): the trading world, with three ships, generates its system through its first
interval, and recovered from its journal after a crash replays to the same state hash and the same system; the
state inventory. `travel`: the step's order.

Suites run: `space`, `content`, `world`, `travel`, `trade`, `company`, `company_expeditions`,
`company_stargates_ports`, `procurement`, `policy`, `query`, `host`, `remote`, `console`, `client_model`,
`client_screens`, `data` and every `fixture` suite. Pins moved: the `fixture` (twice), `fixture_alone`,
`fixture_governance` and `fixture_development` state hashes and `company`'s, by the save's layout alone (the
`Space.GeneratedSystem` storage registered): no system is generated in any of them, their hashes unchanged with
generation off, and with the component unregistered as well the old pins held.

**Not built:** a venue or port site in a generated system, so no ship's route leads into one, no port there
grants a concession and no extraction works it; the galaxy's toll over a pair into one; a cap on the systems
generated; revealing one before it is generated; the console and the client showing them.
