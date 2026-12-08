---
title: 'The autopilot weighs the override'
description: 'Pay the pulse fine when it earns more'
date: '2026-12-08'
author: Ivan Hawkes
params:
    completionDate: '2026-12-09'
    due: null
    dependencies: null
    references: null
---

A pulse carrier on a standing policy crosses the exclusion zones on its clean thrusters, or lights its drive
inside them and pays the fines, whichever earns more (the user's, 2026-12-08).

<!--more-->

**Done when** a policy overrides on a trade where the hours saved are worth more than the fines, and crosses
on its thrusters everywhere else; and a company that pays its fines keeps its licences.

## Decided (the user's, 2026-12-08)

- **A fine is a price.** A law whose punishment is a fine applies only to the poor, and the game means it to.
- **The licence is lost only by a company that cannot pay the fines.** Today every override loses it, and a
  company that cannot pay is refused the journey.

- **One who cannot pay flies all the same,** pays what they have and owes the rest with interest, and no polity
  they owe licenses them again until it is paid.
- **The fine is small change to a great owner and a blow to a new one.** Built: 2,800 credits whatever the ship,
  for the hauler drive too. A laden carrier's 4.6 hours saved are worth about 4,600, from the fixture's
  trade of 445,061 credits over 18.5 days; to a starter it is over a day's trading.

- **Less harm:** an eighth of what it was, 2.5 health and 5 happiness a region. Built.
- **Dearer where people are sick** ([D-136](../../../decision-ledger.md#d-136)). Built. A policy weighs the
  fine as raised.

## Built (2026-12-09)

**The exit criterion is met.** The `policy` suite overrides where the hours saved are worth more than the fine,
crosses where they are not, and crosses where the company could not pay. In `fixture_carrier` the carrier's
policy takes its rice from Phestos's yards to Briseis's by an override, 18.4 days. A company that pays keeps its licence
(`travel`, `fixture`).

- **Weighing a journey** is in [policies](../../../policies.md#crossing-or-overriding). The trade itself is still
  chosen by its crossing time, so that weighing every trade costs no more.
- **A fine that cannot be paid** is owed ([companies](../../../companies.md#fines-owed), [D-140](../../../decision-ledger.md#d-140)).
- **Not shown to the player.** No screen or console line lists the fines a company owes yet; the activity log has what it
  pays.
