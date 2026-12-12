---
title: 'Stargate expedition rules'
description: 'Funding, commissioning and protection'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p2-ft-l08-multi-system-navigation
    references: null
---

Stargate expedition rules: an expedition's funding and equipment, commissioning, protected return
and operating supplies; provision in Jettison the reusable gaps for an ungated arrival and for
changing the topology.

<!--more-->

**Done when** the rules are settled and the provisions are proved by an engine consumer.

## Must complete first

[L08](p2-ft-l08-multi-system-navigation.md).

**Plan:** [Space plan](../../../space-plan.md), [D-017](../../../decision-ledger.md#d-017)

## Settled (the lead's, 2026-12-12)

The engine lane's proposal, written from the space plan, adopted as the rules
([D-163](../../../decision-ledger.md#d-163)); they are the space plan's
[settled rules](../../../space-plan.md#settled-rules-l09), with the numbers in `balance.yaml`'s
`expeditions`. Adjusted, each with its reason:

1. **The quote holds no goods.** The proposal's 6 million counted some 2 million of goods at base prices,
   but the sponsor delivers its own equipment from its ships, bought at the market as a port's goods are,
   so reserving their value too would charge for them twice. The quote is the services, 4 million; the
   contingency is 10% of them, and the mobilisation 5%: 4.4 million to fund, 0.2 million never refunded.
2. **The equipment is one list,** both kits and the carrier (1,200 steel, 350 machinery, 110 electronics,
   80 robots, 120 titanium, 40 copper wire, 200 fusion pellets), consumed together once all is in, the
   remote kit's packing within the origin gate's 7 days: nothing distinguishes them before launch.
3. **The services are paid at launch,** as the origin gate is finished, the one service that completes,
   and the contingency released then; nothing else is paid from the reserve.
4. **Pacing** is kept as the plan defines it, a fraction (1/6), with the FTL multiple 8,766.

## Built (2026-12-12)

**Done:** the rules are settled and J114's provisions proved by use in the stargates world
([space plan](../../../space-plan.md#settled-rules-l09), [space: routes](../../../space.md#routes)):

- `FundExpedition`, `DeliverExpedition` and `LaunchExpedition` (`company`, `Expeditions.cpp`), a
  `Kind::Expedition` with a saved `World::Expedition`: funding holds the services less the mobilisation and
  the contingency, refused all or nothing; the equipment is delivered at the origin venue; its origin gate
  is worked 7 days; launch pays the services, releases the contingency, freezes the flight's terms
  (light years, FTL multiple, pacing, `kFlightConvention`, the running clock, flight and commissioning
  milliseconds) and sends the carrier, the expedition's entity, out of its frame from the origin gate
  (`Transit::Depart`).
- `ObserveRunning` advances them in ID order: one whose flight the running clock reaches comes out at the
  target's gate site through no gate and no lane (`Transit::ComeOut`, at an exit built from the gate's
  place), and one commissioned 2 running hours after its arrival opens, its pair joined as a
  `Transit::Link` (`Transit::Join`) at 360 s a light year in the same command, once.
- `Space::ExitThrough` and `Space::PlotRoute` given the registry take in the joined links
  (`Transit::Through`), of lane `kJoinedLink` at the galaxy's toll; `LaneTravel::Attach` registers
  `Transit::Link`, so the save holds it.
- Gate sites authored in data, since Jettison's `DefineFrame` refuses a frame twice and Manifest's gates
  are made once a system: `GateAriadneFrontier` (Tiryns) and `GateZeliaFrontier` (Undina), jump points no
  lane ends at, the stargates world's only.
- The snapshot's `expeditions`, the console's `expedition state|fund|deliver|launch`, the saves'
  inventory (`Manifest.World.Expedition`, `Transit.Link`) and their load checks. The graphical client's
  screens are for later ([L15b](../../02-in-progress/graphical-client/p3-ft-l15b-the-owners-screens.md)'s kind).

**Met,** in the `company` suite (`ExpeditionTests.cpp`), `space` (`RoutesTests.cpp`) and `console`:
funding refused without the money, by another's principal, for an unknown venue, system or gate site, a
target in the origin's system, and a site a lane or another expedition holds, writing nothing; the flight's
time on the running clock (sqrt(116) light years, 64.6 running hours), untouched by a million fast-forwarded
steps, arriving one millisecond after the observation before it does not; the carrier in no frame in flight
and in the target's after, with no link; commissioning untouched by stepping, opening on its last
millisecond; one link only, observed again; routes through the new pair, which the galaxy alone has not;
saves either side of launch, arrival and opening loaded as they were and replayed from the one before to
the same state hash, with one link; a save whose expedition breaks its rules refused.

Pin: Jettison `72e6d748` (J114). It moved no hash; this card's two new saved components (empty storages in
the fixture worlds) moved five state-hash pins, `fixture`'s three, `fixture_governance`'s,
`fixture_development`'s and `company`'s, which held with those registrations taken out.

**Not built here** (L10's, which the pair needs to carry traffic): a government sponsor and its public
procurement, cancellation, the 45-day deadline and its extension, raising the cap, the Blocked state (no
outage exists), and crossing the pair: the gates and lanes looking a jump point up with the registry
(`ExitThrough`'s registry form), `GateFare` and ownership for the pair's gates, the fares, bans, protected
return and crossing supplies, and travel's routes, which content plans at load, taking the links in.
Jettison's `FindRoute` is not used: Manifest's lanes are not links, and its routes cross both.
