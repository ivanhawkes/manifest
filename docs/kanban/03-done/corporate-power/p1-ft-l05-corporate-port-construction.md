---
title: 'Corporate port construction'
description: 'One construction opportunity a region'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p1-ft-l04-private-port-bookings
    references: null
---

Corporate port construction on a static map: one construction opportunity per eligible region, and
the leverage a port gives over infrastructure and supply.

<!--more-->

It does not need [L03](../../03-done/corporate-power/p1-ft-l03-ai-regional-control-acquisition.md): an eligible AI or unclaimed
region already permits building. **Done when** a funded port is built and operated, and other
players' governed regions refuse an unsolicited build.

## Must complete first

[L04](../../03-done/corporate-power/p1-ft-l04-private-port-bookings.md). Settle the funded site, the deadline and salvage, and
local delivery.

**Plan:** [Planetary plan](../../../planetary-development-plan.md#l05)

## Settled (the lead's, 2026-12-12)

The plan's selected points stand. Its open points, settled ([D-159](../../../decision-ledger.md#d-159)):

1. **Mobilisation:** a non-refundable share of the port's cost (`ports.mobilisationBps`, 5%), paid to no one,
   never to the region's treasury; the rest of its cash cost is held from the company's account from the start.
   A request without both holds nothing.
2. **The recipe:** authored goods from the industrial chains (L79), delivered physically at the site's
   planet's venue as projects' goods are, reusing the project machinery where it fits.
3. **The deadline:** 30 simulated days from the start (`ports.deadlineDays`), on the world's step clock;
   token deliveries do not extend it.
4. **Abandonment or expiry** reopens the site; completed work is lost; unspent held funds return to the
   company and unused goods to its stock at the venue they were delivered to.
5. **A governor change** during construction does not stop an accepted project; an unsolicited start in
   another player's governed region is refused.
6. **One initial opportunity per eligible region** (D-016): the company's own, an AI-governed or an
   ungoverned region; a neighbour's port does not use it up.
7. **On completion,** created once however often it is replayed, the port is a private station operated by
   the company's organisation on L04's owner terms (none denied, no premium), serving regions on its planet.
8. **Out of scope:** the leverage pilot and the measures before balance rules
   ([L85](../../02-in-progress/corporate-power/p2-ft-l85-port-leverage-pilot.md)); station looks (L15).

## Built (2026-12-12)

**Done:** a funded port is built and operated, docking another company's ship and denying it on its owner's
terms, and another player's governed region refuses an unsolicited start. As settled, with these choices of
the build's ([stations: port construction](../../../stations.md#port-construction)):

- **Sites are authored:** a scenario's venue with `site` naming the region whose opportunity it is: private,
  no operator, a market that makes, wants and holds nothing, serving its region and others of its planet that a
  venue opened before it serves. The world holds its broker (no treasury), market, fees and accounts from the
  start, but no station; it admits no one (`World::Admits`), takes no tender (`Publish` refuses `WrongVenue`),
  and `OpenStations` skips it. The governance scenario has three, North, South and West of Glaukos, each a
  station body on Jorvik's orbit in `system-cales.yaml`. The stargates world has them now
  ([L86](../../03-done/corporate-power/p2-ft-l86-port-sites-in-the-hosted-world.md)).
- **The recipe** is `ports` in `balance.yaml`, not a tuning project, as a project teaches a skill or a recipe in
  a region's queue: cost 2,000,000 credits, 500 bps mobilisation, 30 days' deadline, 7 days' work, 400 totes of
  steel, 100 of machinery, 10 of electronics and 30 of robots (some 0.75 million at base prices). It reuses
  the projects' rule (`ItemTotes`, goods in a `Stock` at the venues they were delivered at, consumed at once
  when all are in, then whole days of work) and `Deliver`'s unloading from a docked ship.
- **`World::Construction`**, on the site's market while a company holds it: company, phase (`Gathering`,
  `Working`, `Built`), the step started, the deadline, the step work began and the credits held; the market's
  `Stock` holds the goods while they are gathered. The held credits are spent by the share of the work done:
  none while gathering, all once built.
- **Commands** (`Manifest.Company`): `StartPort{venueId, companyId}` (a site held or built on is the new result
  `SiteTaken`, worded in the four languages; another player's region `NotAuthorised`); `DeliverPort{venueId,
  shipId}` from a ship docked at a venue serving the site's region, every needed good aboard at once;
  `AbandonPort{venueId}`. Two starts in a step race by request order.
- **The operator:** the company's principal's Corporation, made at the first start where they direct none,
  named for the company. A system cannot create an identity before `manifest.observe` without an edge to it,
  which the company module cannot name, so it is made by the command.
- **`manifest.ports`**, after pricing and before the berths: expires a construction at its deadline, starts its
  work when its goods are all in, and builds it after its work days: the held credits spent, the broker's
  operator set, terms revision 1 with no premium and no one denied, and the station made by
  `Travel::OpenStation` (Jettison's `Docks::MakePlatform`, at run time on the site's authored body) unless it is
  there. It wakes only at a deadline or the end of a port's work.
- **Snapshot:** `Snapshot::ports`, each held or built site's `Construction` and goods delivered, its held
  credits to its own principal alone. **Console:** `port sites|start|deliver|abandon`. The activity log adds
  `port-start`, `port-goods`, `port-built`, `port-abandoned` and `port-expired`. The graphical client shows
  nothing of ports yet: [L15b](../../01-to-do/graphical-client/p3-ft-l15b-the-owners-screens.md)'s.

Tested in `company` (`PortTests.cpp`: a funded port built, operated by Ada's Corporation, docking Bea's ship
and then denying it; a start the company cannot pay for holding nothing; Bea's homeworld refusing Ada and a
neighbour's port leaving another site open; two starts in one step; abandonment while gathering and half
worked, and expiry past the deadline after a token delivery, each returning the unspent credits and goods and
reopening the site; a governor who buys the region mid-build; saves either side of the start and of the
building, a retried start charging once and a second refused `SiteTaken`, a replayed building making one
station; broken constructions refused on load), `content` (sites skipped by the stations' fuel checks),
`host` (the inventory), `travel` (the step order), `command` and `console`; all 72 suites pass. The state hash
pins in `company`, `fixture` (twice), `fixture_alone`, `fixture_governance` and `fixture_development` moved:
with `Construction` unregistered the trading ones held, and with the governance sites taken out as well the
governance ones held, so the moves are the new empty storage and the sites' initial state.

Left open: the leverage pilot and its measures ([L85](../../02-in-progress/corporate-power/p2-ft-l85-port-leverage-pilot.md)),
sites in the hosted world (built, [L86](../../03-done/corporate-power/p2-ft-l86-port-sites-in-the-hosted-world.md)), the
port's market (a built port trades only what players offer there: its broker has no treasury or stock), station
looks ([L15](../../01-to-do/graphical-client/p3-ft-l15b-the-owners-screens.md)) and the client's screens.
