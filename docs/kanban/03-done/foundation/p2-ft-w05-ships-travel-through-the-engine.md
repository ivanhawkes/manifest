---
title: 'Ships travel through the engine'
description: 'Departure, cruise, arrival and docking'
date: '2026-11-20'
author: Ivan Hawkes
params:
    completionDate: '2026-11-20'
    due: null
    dependencies: null
    references:
        - p2-ep-s4-the-network-and-stage-4-trading
---

Integrate real departure, cruise, arrival, docking and cargo eligibility; prove starter/compact
berth and capacity behavior where selected.

<!--more-->

**Done 2026-11-20**, [delivered](../../../history/stage-4-trading-plan.md#delivered-w05-2026-11-20),
the star systems and drives ([D-088](../../../decision-ledger.md#d-088)).

**Must complete first:** W01, W03, A04

## Record

On pin `377bd8d`, with two engine provisions: `Space::ClearOf`, and a cruise or lane letting a
steered ship's controls go with its destination. A new `travel` module puts the hosted world in
space, parks a new ship on a real pad and drives a saved journey through Jettison's pad release,
flight out, cruise and pad request ([what it chose and its
evidence](../../../history/stage-4-trading-plan.md#delivered-w05-2026-11-20)).

The user chose the star systems as engine records and the sample's shuttle timing
([D-088](../../../decision-ledger.md#d-088)), and said long hauls will be tuned later, early play
perhaps between stations round one planet or its moons. A trace of a ship waiting in a full
station's queue found it flying at the station at 86 m/s: the cruise kept the demand steering left
from the flight out, which the engine now lets go. The user also set new onboarding mid-task
([D-089](../../../decision-ledger.md#d-089)), queued as W16 rather than folded in.
