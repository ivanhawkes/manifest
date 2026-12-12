---
title: 'A generated frontier'
description: 'New systems published during live play'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: null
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
  ([L76](../../03-done/players-tools/p1-ft-l76-auto-trading-worse-than-a-player.md)).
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
  ([L76](../../03-done/players-tools/p1-ft-l76-auto-trading-worse-than-a-player.md#the-15-day-runs-2026-12-08)).

## Must complete first

[L11](../../03-done/space/p2-ft-l11-rival-connections.md),
[L06](../../03-done/corporate-power/p1-ft-l06-resource-concessions-and-colonies.md).

**Plan:** [Space plan](../../../space-plan.md)
