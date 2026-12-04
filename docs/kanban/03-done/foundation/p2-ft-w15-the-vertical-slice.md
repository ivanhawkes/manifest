---
title: 'The vertical slice'
description: 'Bought, flown and sold through the console'
date: '2026-11-20'
author: Ivan Hawkes
params:
    completionDate: '2026-11-20'
    due: null
    dependencies: null
    references:
        - p2-ep-s4-the-network-and-stage-4-trading
---

Vertical slice: in the trading fixture, one company ship buys at one venue, departs, cruises, docks
and sells at the other through the public commands, on W03's settlement and W05's travel; no
production, life support, observations or upgrades yet.

<!--more-->

Played through the console, it shows the loop end to end before W04 and W06–W08 build around it; W09
later proves the complete fixture. **Done 2026-11-20**,
[delivered](../../../history/stage-4-trading-plan.md#delivered-w15-2026-11-20).

**Must complete first:** W03, W05

## Record

On pin `54fb871`, with no engine edit. The console sends the trade, cancel and travel commands,
shows a venue's book as the host, and steps by time, stopping as a journey ends; a player's snapshot
holds their ships' journeys and their orders, at protocol version 2 ([what it chose and its
evidence](../../../history/stage-4-trading-plan.md#delivered-w15-2026-11-20)). The user chose
stepping by time over a local trip or the compressed cruise, and the host's book over an early live
view. A remote check at first read a stale snapshot: Jettison's `net` sends one at most once an
interval, so the test publishes until the step's arrives.
