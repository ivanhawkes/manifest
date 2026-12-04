---
title: 'Station traffic lanes'
description: 'Parked until traffic needs them'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

Station traffic lanes (parked): cruises from a station flying one of several lanes each way, kept to
the right of their way, held as pads are, departures leaving above the orbit's plane and arrivals
coming in below it.

<!--more-->

Measured on 2026-11-22, the `fixture_traffic` suite's ships between Ore Highport and Vale kept 198 m
apart against steering's 20 m clearance, so no lanes are needed yet. **Done when**
`fixture_traffic`, or the traffic that made it fail, passes with the lanes.

## Must complete first

Taken up when `fixture_traffic` fails, or traffic it does not cover asks (a station of more pads,
larger hulls, a busier orbit).

**Plan:** [Space plan](../../../space-plan.md)
