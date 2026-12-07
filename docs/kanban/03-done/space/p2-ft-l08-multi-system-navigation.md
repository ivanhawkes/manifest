---
title: 'Multi-system navigation'
description: 'Galaxy, lanes and gates in the hosted game'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-07'
    due: null
    dependencies: null
    references: null
---

Multi-system navigation in the hosted game.

<!--more-->

The `space` module already has the galaxy, jump lanes, gates with tolls and routes, tested on a
fixture galaxy; the hosted game gives the lanes no galaxy, attaches no gates, and its scenarios have
no jump points. Bring them in: a scenario of systems joined by lanes, a journey planned across them,
and a gate's toll charged to the owner's account. **Done when** a ship travels between two systems'
stations through a gate in the hosted world, and a journey under way survives a save and a restart.

**Plan:** [Space plan](../../../space-plan.md), [space](../../../space.md)

## Built (2026-12-07)

A scenario's `lanes` join planets of different systems by pairs of stargates
([content](../../../content.md#scenarios)), and a journey goes by them: a cruise to each gate, its
clearance, the ring, the lane, then on ([travel](../../../travel.md#flying-the-journey)). The tolls are
paid as the journey starts, so no ship is stranded at a gate ([D-130](../../../decision-ledger.md#d-130)).
A policy's estimate counts the tolls and the lanes' time. The `stargates` scenario adds Tiryns and Undina.

**Exit criterion met:** the `travel` suite flies the starter from Kaupangr to Straumfjordr through two
gates, 0.72 days and 3,249 credits of tolls, saved on the first lane and loaded into another world that
ends with the same hash. Sixty bots traded between all three systems on a local server.
