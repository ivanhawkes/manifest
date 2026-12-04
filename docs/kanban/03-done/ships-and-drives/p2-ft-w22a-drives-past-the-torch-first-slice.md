---
title: 'Drives past the torch, first slice'
description: 'A drive class as a record a hull names'
date: '2026-11-26'
author: Ivan Hawkes
params:
    completionDate: '2026-11-26'
    due: null
    dependencies: null
    references: null
---

Drives past the torch, its first slice (split from W22 on 2026-11-26, the user's): a drive class as
a record a hull names (`Manifest.Drive`, `data/ships/drives.yaml`), the torch moved into it
unchanged; the hauler fusion drive (3% of light speed, 0.111 kg of reaction mass and 40 mg of
deuterium a tonne-km/s, 0.3 g sustained, 0.6 g for 6 hours) and its fuel, `ItemDeuteriumPellets`;
its 1,000 km exclusion radius, crossed on thrusters at 15 m/s² at each end inside the cruise
(`Space::CruiseDrive::clearance`), the crossings burning nothing; and the first larger hull,
`HullFreighterMedium`, 2,500 t on a destroyer pad. **Done 2026-11-26**: the `fixture` suite flies a
freighter from Ore's Highport to Vale, 49,374 km in 2.1 hours with two crossings of 516 s, burning
11.1 t of reaction mass and 4.0 kg of deuterium for the drive's metres alone, and docks it; the
`space` suite holds a crossing to the thrusters' acceleration and the drive's boost after it.
Steering was measured against flying out instead: it holds a ship to 150 m/s, nearly two hours for
1,000 km, every step run.

<!--more-->
