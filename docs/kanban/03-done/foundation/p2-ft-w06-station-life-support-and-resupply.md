---
title: 'Station life support and resupply'
description: 'Connections, usage and resupply'
date: '2026-11-20'
author: Ivan Hawkes
params:
    completionDate: '2026-11-20'
    due: null
    dependencies: null
    references:
        - p2-ep-s4-the-network-and-stage-4-trading
---

Implement working station life-support connections, onboard usage and explicit resupply under the
resolved physical/accounting rules; preserve one-time starter grants.

<!--more-->

**Done 2026-11-20**, [delivered](../../../history/stage-4-trading-plan.md#delivered-w06-2026-11-20),
on the user's choices ([D-094](../../../decision-ledger.md#d-094)).

**Must complete first:** W04, W05

## Record

On pin `54fb871`, with no engine edit. `manifest.lifeSupport` runs after travel: a ship is connected
to its venue's life support as it docks while a connection is free, lets go as it leaves, and off it
draws its own tanks and cartridges in order; `Refill` and `Replace` resupply it from its hold ([what
it chose and its evidence](../../../history/stage-4-trading-plan.md#delivered-w06-2026-11-20)). The
plans left the connection, the resupply's source, an opened tote and a replaced cartridge open; the
user chose the connection on docking, the hold, the opened tote kept aboard and the old cartridge
thrown away ([D-094](../../../decision-ledger.md#d-094)). The goods are named by the tuning, so no
code names an item.
