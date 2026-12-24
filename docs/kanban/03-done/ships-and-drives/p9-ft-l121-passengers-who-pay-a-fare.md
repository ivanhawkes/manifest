---
title: 'Passengers who pay a fare'
description: 'People who want a ride, and pay for it'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: null
---

People who want to go somewhere and pay a ship to take them, the first use of the
[compact ship](../../../ships-plan.md#the-compact-ship).

<!--more-->

## Built (2026-12-24)

Stations list parties who want a ride to another by a time, for a fare. A player takes one aboard a docked ship, flies there, and is
paid as it docks. The rules are in [travel: passengers](../../../travel.md#passengers); `manifest.passengers` runs them, and a party
is a record on its station's market or its ship (`World::Party`), its fare held in it.

In the client they are on the freight screen, now *Freight and passengers*, so the navigation is no longer than it was. The travel
screen and the galaxy panel count those aboard beside the station they want, and the fleet card names them and warns when they are
due soon. The console has `passengers board`, `putoff` and `list`.

## Settled

That people pay a fare is the user's, 2026-12-24. The rest are best guesses, open to their change
([D-218](../../../decision-ledger.md#d-218)):

- **A list, not a contract:** first come, first served, with no bids, as a ride is taken by whoever is there.
- **The fare is the households' money**, set aside as they are listed and given back unspent. A region too poor sends no one.
- **They leave by themselves as the ship docks,** so nobody need be at the controls, and a company whose player has left still brings them.
- **Autopilot and passengers refuse each other,** each saying so. What is done by hand is to pay more than what a ship does alone, and a
  policy would fly them round its trades.
- **The failure mark is half of a freight contract's,** -20 to its -40: nobody bid for them, and one is lived down in two weeks.
- **Nobody is marked** for a station gone, or one that will not have the ship.
- **The air is judged for a party's own way** and a day more. Those already aboard may be going further: the travel screen warns
  where the air would not last, and a [rescue](../../../travel.md#rescues) is the worst of it.

The numbers are `passengers` in `data/tuning/balance.yaml`, for balance late in development.

## Left out

Named characters, comfort, classes and stories; what a hard flight costs them; NPCs carrying them; a berth of a hull's own in place of the
hold's room.

## Exit criterion

Met: a player takes two people from Kaupangr to Breidablik in the client and is paid their fare, by its model and through its screens
(`client_model`, `client_screens`). `travel` holds the fares conserved over a ride taken, late and failed, the refusals, two
companies asking for one party, the marks, a tow, a raid, and a save on the way; `console` the commands.

**Plan:** [Ships plan](../../../ships-plan.md#the-compact-ship)
