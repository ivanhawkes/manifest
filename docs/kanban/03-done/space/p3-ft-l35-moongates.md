---
title: 'Moongates'
description: 'Cheap gates between the planets of a system'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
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
   graphical client sets them on its stations screen, and the wage tax on its regions screen
   ([L15b](../graphical-client/p3-ft-l15b-the-owners-screens.md)). Founding a homeworld in a
   region its planet's main station serves hands the player the planet's gates (the user's, 2026-12-09).
3. *Built (2026-12-12):* a gate hauled out to a planet with none, with the parts
   [L10](p2-ft-l10-a-fixed-gate-pair.md) built for a lane and a gate added to a running world
   ([hauled moongates](../../../travel.md#hauled-moongates)).

## Decided in the build (2026-12-12; [D-169](../../../decision-ledger.md#d-169))

The lead's best guesses, each with its reason:

- **The haul is a command, built in its step:** `Manifest.Company.HaulMoongate {shipId, planetId, partnerPlanetId}`
  from the player owning a ship docked in the planets' system. A planet with no station (Iphis, Zelia) has no venue
  a ship could fly to, so a flight would need a destination the game has no notion of; the cost is the whole of it.
- **The cost:** `moongates.services` 400,000 credits, a tenth of a stargate pair's, and `moongates.inputs`, 142 totes of
  a stargate gate's goods without the fusion pellets (the hauler tows by its own drive), so a lone trader's 160-totes
  hold carries it in one load.
- **A pair, as the lanes are:** a gate site over each planet, 60 km past its last gate (one of the content's gates'
  spacing), joined as one `Jettison::Transit::Join` at the planets' usual passage, the farther one's distance from
  the star as content gives the galaxy's moongates, so routes weigh it alike.
- **Owned by the hauling company,** which no organisation operates, so its principal scales the fare from 0.1 to 10 as
  an expedition pair's owner does; its tolls come to the company less the regions' tax.
- **A route weighs seconds alone,** so a hauled gate to the farthest planet, which Iphis and Zelia are, is no quicker
  than the ways round it, and no ordinary journey takes it yet.

## Built

- `space`: `PassageWithin` and `PassageOf(galaxy, exit, system, metres)`, one reckoning of a passage within a system
  for a lane and for a joined link; `ExitThrough`'s registry form prices a link within a system by the units its
  seconds stand for. `LaneTravel::Enter` and `Travel::Plan` use it, so a ship enters, and a journey is charged for, a
  hauled gate as for a galaxy's.
- `content`: `moongates` tuning (`MoongateTuning`), checked; `balance.yaml`.
- `company`: `HaulMoongate` (`Expeditions.cpp`); `console`: `haul`.

## Met

The done-when, by suite. `travel`: a ship flies Phestos to Briseis by their moongates paying the distance fare (the
step-1 test), and a player directing a moongate's operator sets its fare from a tenth to ten times, the next
journey's toll following it and its refusals below and above (new test). `company` (`ExpeditionTests.cpp`): a hauled
gate to Iphis refused for every wrong case and made once, the kit consumed and the services paid, its two gates and
link, fares owned by the company, a plan over it whose toll is the distance's at each scale its owner sets (Bea
cannot), a ship entering at Ariadne's gate and out at Iphis's in the passage's seconds, saved on the lane and
loaded alike, the haul replayed from the save before; a gate in the name a haul would take refuses it. `space`: a
link within a system priced by its units. `console`: the verb. No pin moved: the haul adds no new state.

**Not built:** a haul that takes time or a flight; a route weighing a dear fare against a quick way; moongates for a
planet with a station built after the world began (a port's own).


**Plan:** [Space plan](../../../space-plan.md#moongates-l35)
