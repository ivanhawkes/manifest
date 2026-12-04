---
title: 'Price inflation'
description: 'The 27 times explained and bounded'
date: '2026-11-28'
author: Ivan Hawkes
params:
    completionDate: '2026-11-28'
    due: null
    dependencies: null
    references: null
---

Price inflation.

<!--more-->

**Done 2026-11-28**: the "about 27 times" is the design's multipliers, not a fault: scarcity's clamp
5 × a wanting venue's bias 1.3 × the curve's ceiling 4 × an ask's half spread 1.05 at the shipped
1,000 bps = 27.3. Content accepts a spread below 20,000 bps, a half spread under 2, so
`kMaxPriceMultiplier` is 52; the old 30 let a spread above about 3,077 bps price a dear enough good
to `CurvePrice`'s cap. A `trade` test pins the dearest ask at the bound: 51.991 times the base at
19,999 bps, within 0.02% of `Decimal::Max()` and uncapped, and 27.296 at 1,000. No world state
changes; no hash pin moved. Recorded in [prices](../../../pricing.md#base-prices). Commit `3dd037f`.
