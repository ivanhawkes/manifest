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
  ([L76](../players-tools/p1-ft-l76-auto-trading-worse-than-a-player.md)).
- **Too few haulers fails too:** with one ship, shortages spread from day 4 and every region was at 0 health by day
  12. Each starts with about ten days' stock, so 48 hours cannot show whether a fleet keeps people supplied.
- **To measure:** runs of 15 days, 15, 30 and 60 ships.

## Must complete first

[L11](p2-ft-l11-rival-connections.md),
[L06](../corporate-power/p1-ft-l06-resource-concessions-and-colonies.md).

**Plan:** [Space plan](../../../space-plan.md)
