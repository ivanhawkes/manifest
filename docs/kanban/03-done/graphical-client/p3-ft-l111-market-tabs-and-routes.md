---
title: 'Market tabs and grouped routes'
description: 'The market in tabs; routes by planet, with why not'
date: '2026-12-23'
author: Ivan Hawkes
params:
    completionDate: '2026-12-23'
    due: null
    dependencies: null
    references:
        - p6-ft-l56-fuel-priced-as-it-is-flown
---

The market screen split into tabs, and the travel screen showing which destinations the ship can reach.

<!--more-->

**Done when** each market service is on a tab of its own, and the travel screen groups the stations by planet
and star system and greys, with the reason, each one the ship has not the fuel or the credits to reach.

## Built (2026-12-23)

- The market screen's six tabs: goods, tenders, forward contracts, receipts and loans, auctions, reports.
- `Travel::Trips`, the quotes: `Travel`'s start split into its checks (`Reckon`, `BurnOf`) and its writes, so the
  quote and the command cannot disagree ([travel](../../../travel.md#quoting-trips)). They go to a client only
  while its travel screen is shown.
- The travel screen's groups, nearest first, another star system's edged yellow.
- Words for six refusals the string tables lacked, no way there and no pad that fits among them.

**Exit criterion met:** the `travel` suite quotes every venue in eight worlds, fuelled and dry, rich and broke, on
one star system and several, and each quote is what the command then answers; `client_screens` presses the
tabs, reads the groups, and finds a dry ship's stations refused with no *Go*; `remote` has the trips over a
connection.
