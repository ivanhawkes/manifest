---
title: 'Tax rates set by a governor'
description: 'A region''s wage-tax rate, saved'
date: '2026-11-28'
author: Ivan Hawkes
params:
    completionDate: '2026-11-28'
    due: null
    dependencies: null
    references: null
---

Tax rates set by a region's governor.

<!--more-->

**Done 2026-11-28**: each region's wage-tax rate is saved on it (`World::Region::wageTaxBps`), every
region starting at `economy.wageTax.initialBps` (1,000) in place of the one `wageTaxRate`;
`Trade::Withhold` takes the whole credits of the gross times the rate, the employer's tax carry now
in ten-thousandths of a credit, kept across a change of rate. `Manifest.Trade.SetWageTax`, from the
principal directing the region's governor, posts a rate within 0 to 5,000 bps, withheld from the
next payment (refused `UnknownTarget`, `NotAuthorised`, `InvalidQuantity`, `RateTooHigh`); every
player sees it in `Query::RegionView` (`wageTaxBps`, over the network too), `observe` prints it and
the console's `tax` sends it. As each day's last step ends an AI governor steers its rate 100 bps up
while its treasury holds less than 20 credits a head, down while it holds more than five times that,
within the bounds (best guesses). The `trade` suite shows a commanded rate withheld from the next
turn, the paid one untouched, through a save, and an AI rate stepped and fast-forwarded alike,
bounded and left to a player governor. Five world hash pins moved (company, fixture loop, alone,
governance, development), bytes alone. Recorded in [the regional
economy](../../../economy.md#a-regions-wage-tax); D-098 and D-120 implemented. Commit `963cf21`.
