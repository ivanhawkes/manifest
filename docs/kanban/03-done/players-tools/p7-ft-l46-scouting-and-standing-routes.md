---
title: 'Scouting and standing routes'
description: 'Auto-traders that scout and keep routes'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: null
---

A ship trading on its own may go to see a market it knows little of, rather than wait with nothing to trade, and an owner may fix
the route a ship flies.

<!--more-->

## Built (2026-12-24)

**Done:** a policy scouts a market it has no report of with no estimate made up for it, and a ship flies a fixed route round and
round, in the world, the save, the snapshot, the console and the client in four languages.

- **A standing route** (`Manifest.Policy.SetRoute`, `World::StandingRoute`): two to eight stops, each one good bought or sold within a
  price, flown in place of trades of the ship's choosing by the same job, through the same commands.
- **Scouting** (`Policy::scouting`, `World::Scouted`): a switch, off by default. A docked ship with no trade for six hours goes to the
  nearest market with no report, or an old one, if the way there and back is safe and cheap.
- **What a ship is held by** is said on the autopilot screen, for a route and for a policy with none.
- **The client:** both on the autopilot screen for the ship chosen, and the fleet screen's card says which a ship is on.
  A route that may sell a good for no more than it pays is warned of there, not refused, and a sale is first offered over what
  the route pays (2026-12-24).

**Settled**, as [D-217](../../../decision-ledger.md#d-217):

- A stop past its price, banned, gone, refused or out of reach is passed, so that one bad stop does not end the rest, and a whole
  round of those waits a day, saying why. A ship that waited at each would be stuck by a price that moved for good.
- Short of fuel, air or credits for a leg and to go on from its end, the ship stays at its pad and says which.
- A route takes no tenders and no freight, and has the pauses and share of a lot that keep a policy behind its player.
- A route set over a trade drops the trade and leaves its cargo aboard.
- What a scout costs is weighed against the company's account, since a ship with no trade earns nothing by waiting.
- Every market in a hosted world has a report within the hour, so a report half an hour old counts as old: every market of a star
  system none of the company's ships is in. Without that, scouting would never happen but in a test.

**Numbers**, all best guesses, `autopilot` in `data/tuning/balance.yaml`: `routeIdleHours` 24; `scouting`: `idleHours` 6,
`oldReportHours` 0.5, `mostDays` 6, `againDays` 10, `costShare` 0.02. In the code: eight stops at most, and the screen's 20
totes for a new stop.

**Evidence:** `policy` (a route flown round, each refusal, each reason to wait, a save on the way, a scout with its estimate at 0, its
limits, and one ship to a market), `console`, `client_model`, `client_screens` and `client_strings`. Five pinned hashes moved for
what is saved alone: with the two components, `Policy::scouting` and the command's field unregistered every old pin held.

**Open:** how much a route or a scout makes against a player was not measured. It rests on the pauses and the half lots of
[L76](p1-ft-l76-auto-trading-worse-than-a-player.md), which both keep.

## The task

**Done when** a policy scouts an unknown market without fabricating an estimate, and a ship flies a
fixed route.

**Plan:** [Policies: standing routes](../../../policies.md#standing-routes), [scouting](../../../policies.md#scouting)
