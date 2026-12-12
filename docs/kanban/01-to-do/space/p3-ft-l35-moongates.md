---
title: 'Moongates'
description: 'Cheap gates between the planets of a system'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

Moongates: gates between the planets of one star system, shorter hops than a stargate's and cheaper.

<!--more-->

**Done when** a ship crosses a moongate between two planets of one system, paying its fare, and a player
who controls a gate, of either kind, changes its fare.

## Decided (the user's, 2026-12-08; [D-132](../../../decision-ledger.md#d-132))

- **Between planets, within a system.** Stargates join systems; moongates join the planets of one.
- **Beside the stargates:** each holds still over its planet, 60 km from the stargate.
- **A fare reckoned as a stargate's toll is,** by distance, so the shorter hop is cheaper.
- **A fare scale on every gate,** from 0.1 to 3 on a stargate and 0.1 to 10 on a moongate, typically near 1.
  Whoever controls the gate sets it, players included. Nothing else protects anyone from a dear one: fares set
  high choke trade, as they should. A stargate's stops at 3 because no ship can cruise between systems, as it
  can between planets.
- **Not every planet has one.** A newly developed planet may have none until a hauler drags a gate out to it.

## Built by, where not decided above

- **A rate of its own:** at the stargates' 220 credits a light year, a hop of 1 AU comes to a third of a
  hundredth of a credit, so moongates charge by the AU: 250 credits to begin with. Phestos to Briseis is 0.5 to
  2.5 AU as they orbit, so 130 to 630 credits, against 1,760 by the two stargates through Ariadne.
- **The distance as the journey starts,** so fares and times rise and fall as the planets orbit. 6 minutes an AU,
  as a stargate takes 6 minutes a light year, against 50 to 109 hours' cruise at 1 g.
- **A pair a lane,** as the stargates are: in each system the planet with the most stargates is joined to the
  others, and the planets with no station, Iphis and Zelia, have none, the first to be reached by a hauler.
- **An operator for each gate,** named by content: the organisation running its planet's main station, whose
  player, if it has one, sets the scale. Each gate of a pair has its own, for the ships entering there. An
  organisation no player directs keeps it at 1. The fares still go to the planet's regions
  ([D-130](../../../decision-ledger.md#d-130)).

## Steps

1. *Built (2026-12-08):* lanes within a system, eight pairs of them in the `stargates` scenario, and a journey
   that takes them where they lead. The `travel` suite flies Phestos to Briseis in 41 minutes for 662 credits,
   2.65 AU apart.
2. *Built (2026-12-09):* the fare scale and its operator, for both kinds of gate
   ([gate fares](../../../travel.md#gate-fares)): `Manifest.Travel.SetFareScale`, the save, every player's
   snapshot and the console's `fare`. A planet names its gates' operator (`gateOperatorId`). A policy weighs the
   scaled fares in choosing a trade; no ship yet takes another route, or cruises, to avoid a dear gate. The
   graphical client shows no owner's charges yet: its control is
   [L15b](../../02-in-progress/graphical-client/p3-ft-l15b-the-owners-screens.md)'s, with the wage tax's. Founding a homeworld in a
   region its planet's main station serves hands the player the planet's gates (the user's, 2026-12-09).
3. A gate hauled out to a planet with none, with the parts [L10](../../03-done/space/p2-ft-l10-a-fixed-gate-pair.md) needs for a
   lane and a gate added to a running world.

**Plan:** [Space plan](../../../space-plan.md#moongates-l35)
