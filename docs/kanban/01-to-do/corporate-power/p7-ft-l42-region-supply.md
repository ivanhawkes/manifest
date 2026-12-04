---
title: 'Region supply'
description: 'Regions generated outward as players join'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

Region supply: a server launches with a configurable number of generated regions, and as players
join it keeps the share open to founding within a configurable range by generating new ones,
outward, without moving established regions.

<!--more-->

So later joiners can still found a homeworld, and early players get the regions nearest the centre.
**Done when** a server generates regions as the open share falls below its range, and established
regions are unchanged.

## Must complete first

Settle the range's values and how far out new regions go.

**Plan:** [Planetary plan](../../../planetary-development-plan.md),
[D-076](../../../decision-ledger.md#d-076)
