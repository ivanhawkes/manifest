---
title: 'A fixed gate pair'
description: 'Delivered to an unconnected destination'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies:
        - p2-ft-l09-stargate-expedition-rules
    references: null
---

A fixed gate pair delivered to a pre-existing, unconnected destination.

<!--more-->

**Done when** the pair activates once only, its ownership, permits and outages hold, and its
progress pauses while the server is down.

## Must complete first

[L09](../../03-done/space/p2-ft-l09-stargate-expedition-rules.md). The engine provision committed and pinned before
Manifest consumes it.

**Plan:** [Space plan](../../../space-plan.md), its [settled rules](../../../space-plan.md#settled-rules-l09)

## What L09 leaves it

L09 opens a company's pair as a joined `Transit::Link` that routes take in, and nothing crosses it yet.
L10 needs: a pre-existing, unconnected destination with a gate site authored in its record (L09's are
`GateAriadneFrontier` and `GateZeliaFrontier`, between connected systems); the gates and lanes looking a
jump point up with the registry (`Space::ExitThrough`'s registry form, in `Gates.cpp` and `Lanes.cpp`),
`GateFare` and the sponsor's ownership on the pair's two gates, and travel's routes, planned by content at
load (`Content::RoutesTo`), taking the joined links in; the fares, bans, protected return and crossing
supplies; outages and the Blocked state; a government sponsor and its procurement, cancellation before
launch, the 45-day deadline and raising the cap.
