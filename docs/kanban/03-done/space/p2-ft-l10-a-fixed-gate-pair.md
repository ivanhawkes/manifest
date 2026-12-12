---
title: 'A fixed gate pair'
description: 'Delivered to an unconnected destination'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p2-ft-l09-stargate-expedition-rules
    references: null
---

A fixed gate pair delivered to a pre-existing, unconnected destination.

<!--more-->

**Done when** the pair activates once only, its ownership, permits and outages hold, and its
progress pauses while the server is down.

## Must complete first

[L09](p2-ft-l09-stargate-expedition-rules.md). The engine provision committed and pinned before
Manifest consumes it.

**Plan:** [Space plan](../../../space-plan.md), its [settled rules](../../../space-plan.md#settled-rules-l09)

## Decided (2026-12-12)

The items L09's record left it, settled as best guesses from D-163 and the plan
([D-165](../../../decision-ledger.md#d-165)), each adjustment with its reason:

1. **Admission is the journey's start,** as every toll's is (D-130): the toll in, the return's fare held,
   the supplies taken and a used return closed as the journey starts, not as the ship flies through the
   ring; a journey that fails after keeps what it paid, as a lane's toll does.
2. **One store a pair,** the sponsor's stock of deuterium pellets at the pair's origin venue, for both
   gates: the far system may have no venue, and none its owner could stock before the first crossing, so
   the far gate's own store would refuse every first admission for want of the return's supplies.
3. **One ban list a pair,** saved on the expedition, for both gates, which have one owner; a route
   through a pair that bars a company is none (NPC traders and route queries see it), not one round it.
4. **An outage is the owner's command,** whole running hours on the running clock, ended early by 0: new
   journeys are refused `Closed`, one under way waits at the gate keeping everything, and a pair
   commissioned during one is `Blocked` and opens as it ends. Commissioning itself is not paused by it,
   the fault criteria being open.
5. **The return is saved on the pair by ship** (`World::PairReturn`), not as a component of the ship, so
   no new storage moves a pin; it is closed by the ship's first journey out of the system.
6. **Moved to [L88](../../02-in-progress/space/p2-ft-l88-expedition-sponsors-and-deadlines.md):** a government
   sponsor and its procurement, cancellation before launch, the 45-day deadline and raising the cap: the
   preparation's, before launch, which the pair needs none of, a government's procurement through tenders
   a piece of its own.

## Built (2026-12-12)

- **The destination:** Pylos (`data/systems/system-pylos.yaml`), 4 light years from Tiryns, which no lane
  reaches: planet Penelope, its outpost Vinland (serving no region, so `data/build.sh` adds it no household
  goods) and the gate site `GatePenelopeFrontier`.
- **Crossing:** `Space::ExitThrough`'s registry form in the gates' tolls (`Gates.cpp`) and the lanes
  (`Lanes.cpp`), a link's transit its own seconds; travel's routes over the lanes and the open pairs
  (`Content::RouteOver`, planned again while any pair is open), taken by `Travel::Plan`, which given a
  ship returns none through a pair refusing it.
- **Ownership and fares:** opening joins the pair and gives both gates a `World::GateFare` owned by the
  sponsor's company, which no organisation operates, so its principal scales them
  (`Travel::SetFareScale`); the toll in goes to it less the regions' tax.
- **Supplies and the protected return** in `Travel::Travel` (`AdmissionOf`, `Admit`): `expeditions.crossing`
  (a tote of deuterium pellets each 5 light years, at least one, `balance.yaml`), refused
  `InsufficientStock`; a return bought where the journey ends beyond the pair, used back through its gate
  at its held fare whatever the fare or a ban, or given back leaving another way.
- **Bans and outages:** `Manifest.Company.SetPairBans` and `SetPairOutage` (`Expeditions.cpp`), the
  phase `Blocked`, the pair restored and opened as the running clock is observed; a journey under way
  waits at the gate (`Pass`). The expedition's saved `banned`, `outageUntil` and `returns`, their load
  checks, the snapshot (the record whole) and the console's `expedition ban|outage` and its state.

## Met

In `company` (`ExpeditionTests.cpp`): a ship routed through Ariadne and the pair, which it had no way
through before, its fares paid at the gate's scale less the regions' tax, a tote of pellets for the
crossing and one for its return taken, refused for a short store, its return used once at the held fare
after a ban and a fare rise, a return minting none and a barred company refused with its route; an
outage refusing until the running clock, not stepping, ends it, a return kept through it and a journey
under way waiting at the gate and crossing as it ends; a pair commissioned in an outage Blocked across a
stop and a restart, opened once by the observation that ends it, replayed from the save before to the
same state hash, one link however often observed; saves either side of admission replayed alike and one
saved on the pair's link flying on to the same world; a return given back leaving another way; the
commands' refusals and saves breaking a pair's rules refused. `content` (Pylos in the stargates world),
`console` (the new verbs). Suites run: `space`, `content`, `world`, `travel`, `trade`, `company`,
`policy`, `query`, `host`, `console`, `data` and every `fixture*`. No pin moved: the new state is in a
component every world had (`World::Expedition`).

**Not built:** closing a pair to new business and dismantling it (the space plan's acceptance, open); a
route round a pair that refuses a company, which L11's rival pairs first make possible; NPC traders
seeing a short store before they try.
