---
title: 'Rival connections'
description: 'Added one at a time to systems in play'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p2-ft-l10-a-fixed-gate-pair
    references: null
---

Rival connections added one at a time to systems already in play, without breaking incumbent
journeys or accepted return rights.

<!--more-->

**Done when** a second, independently owned pair is added to a connected system and recovers across
a restart.

## Must complete first

[L10](p2-ft-l10-a-fixed-gate-pair.md). Incremental registration and its recovery proved in Jettison
first.

**Plan:** [Space plan](../../../space-plan.md)

## Decided (2026-12-12)

What the space plan left open, settled as best guesses from D-163 and D-165
([D-166](../../../decision-ledger.md#d-166)):

1. **A rival's site is its own.** Funded with no target jump point, an expedition flies to a gate site of its own,
   `Gate<expedition ID>`, without the incumbent's leave, its ban, outage and returns neither stopping nor touching
   it. Its carrier makes the site as it comes out: round the planet of the system's first jump point, at its
   height, a golden angle further round for each site the system has with it, so no two stand together; any
   system with a jump point may take one, with no limit yet.
2. **The site with its gate, the link as it opens.** The site and its gate are published in the step the carrier
   arrives, since it comes out at its site (D-163's arrival), and the link in the step the pair opens, each
   whole in a save or not at all: a gate leading nowhere is what an authored site is until a pair opens there.
3. **Round a pair that refuses.** A journey, and an NPC trader's route, goes round a pair out of service or
   barring its company where it holds no return through it; it is refused as the first such pair refuses it
   only where no other way leads (L10's `NotAuthorised` and `Closed`).
4. **A journey keeps its route.** It saves the gates its route enters by as it is admitted
   (`World::Journey::route`) and is planned again at each system over their lanes and links alone, so a pair
   opened, barred or out of service since neither turns it aside nor carries it through one it has not paid for;
   one under way through a pair out of service waits at its gate, as in L10.
5. **A rival's origin is a free site its system has.** A parallel pair between two systems already joined needs a
   site added at its origin too, which is left open.

## Built (2026-12-12)

- **Jettison pinned at `6c671743`**, with frames and places added while the world runs (J115).
- **Gate sites while the world runs** (`space`): `Space::GateSites` on the entity holding a system's frame as a
  `Physics::RunTimeFrame`; `Space::AttachGateSites`, which travel calls, making the frame from the definition with
  its sites (`Space::WithSites`); `Gates::AddSite`, the site, the frame made again and its gate in one command;
  the lanes, gates and cruise finding a system's bodies with its sites (`StarSystems::Find` given the registry);
  `Space::Takes`, the ways a route may take (`Space::PlotRoute`).
- **Rival funding and arrival** (`company`, `Expeditions.cpp`): `FundExpedition` with no target jump point, its
  site made as the carrier arrives; the console's `expedition fund` takes the target jump point as optional.
- **Routes** (`travel`, `content`): `Travel::Plan` round the pairs refusing a ship, or along a journey's route;
  `Content::RouteOver` given what it takes, a site at its planet; the Travel command's refusal only where no other
  way leads; `World::Journey::route`.
- **Saves**: `Physics.RunTimeFrame` and `Space.GateSites` in the state inventory, and the journey's route.

## Met

In `company` (`ExpeditionTests.cpp`): a company barred from Pylos's pair, its own expedition funded there without
the incumbent's leave and refused the incumbent's site, its carrier making a site of its own round Penelope with
its gate as it arrives and nothing joined yet, the incumbent's pair, fares and gates unchanged, then opened as a
second link with its gates the rival's; the barred company routed round the incumbent by Undina and its own pair,
the unbarred one keeping to the quicker incumbent, crossing with its supplies from its own store and its return
held at its own gate, on the route it was admitted on. A ship under way by the incumbent as the rival opens keeps
its route and arrives; a return held on the incumbent is kept and used after a ban, at its fare. The site's
addition and the pair's opening each replayed from the save before to the same state hash and loaded from the save
after with the same sites, links and expedition; restarted from the save after the site was added, the rival opens
there joined to Undina. A save whose gate sites break their system's rules (not a jump point, a parent the system
has not, a name it has) does not load. `host` (the inventory), `console` (fund with no target jump point).
Suites run: `space`, `content`, `world`, `travel`, `trade`, `company`, `procurement`, `policy`, `query`,
`host`, `remote`, `console`, `client_model`, `client_screens`, `data` and every `fixture*`. Pins moved: the
`fixture`, `fixture_alone`, `fixture_governance` and `fixture_development` state hashes and `company`'s, by the
save's layout alone (the journey's route and the two components registered): with those unregistered, the old
pins held.

**Not built:** a site added at a pair's origin, so a parallel pair between two systems already joined; a
per-system gate limit; closing and dismantling a pair (the space plan's acceptance, open).
