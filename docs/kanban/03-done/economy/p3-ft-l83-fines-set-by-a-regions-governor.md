---
title: 'Fines set by a region''s governor'
description: 'A player governor sets their region''s fines'
date: '2026-12-10'
author: Ivan Hawkes
params:
    completionDate: '2026-12-11'
    due: null
    dependencies: null
    references: null
---

A player governor sets their region's fines.

<!--more-->

A region a player governs sets its own fines, as an AI-run polity's are set by the tuning today: the fine for an
override of its laws ([the emergency override](../../../travel.md#the-emergency-override),
[D-140](../../../decision-ledger.md#d-140)) and any other fine its laws carry. **Done when** a player governor
changes their region's fines on a screen of the graphical client and from the console, the server checks each
change against its bounds and the governor's right to make it, the world's fines follow from the next step, and
**Reset to defaults** puts every fine back to the tuning's. A governor can also forgive any fine their region is owed.

## Decided (the user's, 2026-12-10)

- **Player governors set their regions' fines.** An AI governor keeps the tuning's.
- **A hard cap:** each fine has a ceiling in the tuning that no governor can set past, so a governor cannot use fines
  to bleed the companies in their region (the user's, 2026-12-10).
- **Forgiveness:** a governor may forgive any fine their region is owed, whole, at any time. It is meant to allow
  corruption: a governor can let their own ships and their allies' off a dirty burn near a planet while fining
  everyone else. Each forgiveness is recorded (who forgave whom, and how much), so it can be seen and reported.
- **Defaults:** the tuning holds a default for each fine; a governor may go back to them, all at once, at any time.
- **In game:** controls on a screen of the graphical client, beside the region's tax rate and basic income
  ([L29](p2-ft-l29-tax-rates-set-by-a-governor.md)), sent together by *Apply*, in all four
  languages.

**Done 2026-12-11.** `World::Fines` on a region holds its governor's override-fine rate (basis points of the tuning's,
default 10,000) and the last 32 fines forgiven; a region has it only once something is set or forgiven, so no world
without one changes. `Manifest.Travel.SetFines` (from the principal directing the region's governor, refused
`UnknownTarget`, `NotAuthorised`, `InvalidQuantity` below 0, `RateTooHigh` above `fines.overrideMaxBps`) sets it, and
`Manifest.Travel.Forgive` takes a company's whole debt to the region off it, kept in the region's pardons and raised
as the activity `fine-forgiven`. `OverrideOf` scales each region's part of a planet sphere by its governor's rate (an AI-run
region's is the tuning's), so the journey's fine, the autopilot's estimate and the charge agree; a station's sphere is
the venue operator's, unscaled. Every player sees `overrideFineBps` and the pardons in `Query::RegionView`, the governor
`owed`; the console has `fines` and `forgive`; the client's regions screen has the fine's percent with - and +, sent with
the basic income by *Apply*, *Reset to defaults* and a *Forgive* beside each company's fines, in four languages. The tax rate
has no screen yet, so *Apply* sends the basic income and the fines ([L15b](../../02-in-progress/graphical-client/p3-ft-l15b-the-owners-screens.md)
adds the tax). The `travel` suite shows the bounds, the scaled fine at 0, 10,000 and the most, forgiveness, and a save
that loads and one that is refused; `console` and `client_screens` follow. Five world hash pins moved (company, fixture loop
and its restore, alone, governance, development) and the host's component list: the registered component alone, bytes and
no state. Recorded in [travel](../../../travel.md#a-governors-fines); D-154 implemented. Exit criterion met.

## Decided (the user's, 2026-12-11)

- A fine may be set down to nothing (a floor of 0), consistent with forgiveness being allowed.
- Each fine's hard cap is a tuning value, a multiple of its default: the override's `fines.overrideMaxBps` is 30,000,
  three times the tuning's.
- A governor may change fines as often as L29 lets them change tax rates: without limit.
- A change applies only to fines made after it, never to those already owed.

## Why

Fines are a governor's lever on the companies working in their region: set high, they protect a region's people and
punish greed; set low, they invite it. Manifest's purpose is to show how that choice lands
([D-153](../../../decision-ledger.md#d-153)).
