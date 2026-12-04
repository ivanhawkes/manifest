---
title: 'Live and stale market observations'
description: 'Reports by age, filtered by actor'
date: '2026-11-20'
author: Ivan Hawkes
params:
    completionDate: '2026-11-20'
    due: null
    dependencies: null
    references:
        - p2-ep-s4-the-network-and-stage-4-trading
---

Implement live/stale observations, spawn reports for every directly connected station market, report
age and actor filtering across queries and trader/script facts.

<!--more-->

**Done 2026-11-20**, [delivered](../../../history/stage-4-trading-plan.md#delivered-w07-2026-11-20);
trader and script facts read the same reports when W10 adds them.

**Must complete first:** W03, W05, A05

## Record

On pin `54fb871`, with no engine edit. `manifest.observe` runs after travel: each player's report of
a venue their fleet is docked at is refreshed as the step ends, from the completed book and the
market's sales over the hour, and stays as it was once the last ship leaves; provisioning gives
starting reports ([what it chose and its
evidence](../../../history/stage-4-trading-plan.md#delivered-w07-2026-11-20)).
The plans' two readings of the starting grant disagreed, the market plan's neighbouring systems
against
Stage 4's other station stale at bootstrap, and no scenario named a connection; the user chose both,
an authored connection list, and no reports for the host
([D-095](../../../decision-ledger.md#d-095)). The
`trade` module now sits under `company`, whose provisioning seeds the reports.
