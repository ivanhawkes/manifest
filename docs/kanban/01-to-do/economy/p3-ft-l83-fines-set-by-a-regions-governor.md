---
title: 'Fines set by a region''s governor'
description: 'A player governor sets their region''s fines'
date: '2026-12-10'
author: Ivan Hawkes
params:
    completionDate: null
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
**Reset to defaults** puts every fine back to the tuning's.

## Decided (the user's, 2026-12-10)

- **Player governors set their regions' fines.** An AI governor keeps the tuning's.
- **Defaults:** the tuning holds a default for each fine; a governor may go back to them, all at once, at any time.
- **In game:** controls on a screen of the graphical client, beside the region's tax rate and basic income
  ([L29](../../03-done/economy/p2-ft-l29-tax-rates-set-by-a-governor.md)), sent together by *Apply*, in all four
  languages.

## Must complete first

Settle in the plan: each fine's bounds (so a governor cannot set a fine no one could pay, or none at all, unless
the user wants that allowed), how often a governor may change them, and whether a change applies to fines already
owed (expected: no, only to fines made after it).

## Why

Fines are a governor's lever on the companies working in their region: set high, they protect a region's people and
punish greed; set low, they invite it. Manifest's purpose is to show how that choice lands
([D-153](../../../decision-ledger.md#d-153)).
