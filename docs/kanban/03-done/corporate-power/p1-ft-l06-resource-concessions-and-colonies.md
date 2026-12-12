---
title: 'Resource concessions and colonies'
description: 'A concession and a company-run colony'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p1-ft-l05-corporate-port-construction
    references:
        - p2-ft-l87-company-colonies-and-puppet-governments
---

Resource exploitation and company-controlled colonies: a concession over one named region's
resources, exclusive for a term of server-running time, then open to rivals; a puppet government
kept apart from the concession.

<!--more-->

**Done when** a concession runs its term, lapses, and a rival then exploits the region.

Done as its first slice, the plan's: a static, authored planet with one port and one extraction project. The
company-directed colony and its puppet government moved to
[L87](../../01-to-do/corporate-power/p2-ft-l87-company-colonies-and-puppet-governments.md).

## Must complete first

[L05](p1-ft-l05-corporate-port-construction.md). Settle the extraction, operating and
colonial-government rules.

**Plan:** [Planetary plan](../../../planetary-development-plan.md#l06)

## Settled (the lead's, 2026-12-12)

The plan's selected points stand. Its open points, settled ([D-160](../../../decision-ledger.md#d-160)):

1. **The running clock** is the plan's proposal: one saved, cumulative clock per world, advanced by the host
   from its monotonic clock while the world runs; observations and due expiries recorded as ordered,
   journalled inputs before they change access, each committed with the extraction it paid for in one batch;
   never back; starting, recovering and stopping not counted; replay reads no clock; tests inject the host's
   clock. A grant saves its ID, planet, region, company, scope, original term, the clock at the grant, the term
   left and a revision.
2. **The term,** `concessions.termHours` 72, published before construction starts, in the snapshot with the
   site.
3. **Extraction:** a project at the concession's region, started by delivering authored equipment, with a
   daily credit upkeep, turning authored reserves (separate from production capacity, past exploitation
   depleted) into local stock at a rate in `balance.yaml`; the haul may be abstracted, but what left the
   surface, what is in transit and what the port received are saved. Returns only from goods sold.
4. **Ownership:** the right stays with the company granted it; a port changing hands does not move it. A
   deposit is one region's.
5. **After expiry** rivals may exploit and build their own ports; the incumbent keeps its infrastructure and may
   refuse bookings at its port. No renewal, extension or replenishment.
6. **Labour** is abstract (none) in this slice, and open.
7. **Authored** in the governance scenario on a frontier region with a port site.

## Built (2026-12-12)

**Done:** a concession granted with its port runs its 72-hour term on the running clock, lapses, and a rival
then exploits the region ([economy: frontier concessions and extraction](../../../economy.md#frontier-concessions-and-extraction),
[saves: the running clock](../../../persistence.md#the-running-clock)). As settled, with these choices of the
build's:

- **The clock** is `World::RunningClock`, on a `Kind::Clock` entity (`Running`) made at the first
  observation. The administrator's `Manifest.Company.ObserveRunning{milliseconds}` alone advances it, and
  spends each exclusive concession's term in the same command, so an expiry is the observation's own
  recorded input. `Host::RunningTime` holds the host's monotonic clock from the moment the world is served;
  `Journal::Advance` calls it (`beforeFlush`) before each run of steps that ends in a flush, so its request
  runs at that run's first step and is written in that batch, and the server observes once more before
  `Journal::Stop`. A crash loses at most the flush interval of running time (30 s by default) with the
  steps; a stretch that crosses a flush keeps time whose steps a crash loses, never goods whose time it
  loses. `--speed` and fast-forward spend no term.
- **The term is published in the world:** `World::Deposits`, on each region the scenario gives `frontier` or
  `deposits`, holds whether it is frontier, its concession's term in milliseconds (from
  `concessions.termHours`) and its reserves, from the world's start; the snapshot's `deposits` shows them to
  every player before anyone builds.
- **The grant:** `manifest.ports` building a port on a frontier region with none grants
  `World::Concession` on the region's entity (ID `Concession<n>`, issued with no entity of its own: a system
  cannot create an identity unordered against `manifest.observe`, as L05 found). Only the first port grants;
  a port on a region with no deposits grants nothing.
- **Exploitation needs infrastructure:** `StartExtraction{regionId, companyId, venueId}` is `Closed` before a
  concession exists, `NotAuthorised` to another company while it is exclusive, open to all once spent; one
  project a company a region (`AlreadyQueued`). The haul goes to a venue serving the region with a station
  that takes it without leave: a public one, or a port its company's own organisation operates (`WrongVenue`
  otherwise), so an incumbent's port need not take a rival's haul. `DeliverExtraction{extractionId, shipId}`
  delivers `extraction.inputs` from a docked ship as a port's goods are; all in, it is `Working`.
- **`manifest.extraction`,** after the ports and before the berths, each simulation hour: the transit to the
  company's warehouse, the surface to transit, up to `extraction.totesPerHour` of the reserves to the surface,
  projects in ID order sharing a region's reserves; each day's end the upkeep for the day to come, or idle
  through it; `Exhausted` once the reserves and the haul are gone, costing nothing.
- **Tuning** (`balance.yaml`): `extraction.inputs` 100 totes of steel, 40 of machinery, 20 of robots (some
  0.21 million at base prices), `upkeep` 10,000 a day, `totesPerHour` 1. **Data:** Glaukos South, ungoverned
  with a port site, is `frontier: true` with 480 totes of tin; Cassiopea Lowlands, the core, has its tin
  authored as worked out (0).
- **Console:** `concession state|start|deliver`. The activity log adds `concession-granted`,
  `concession-expired`, `extraction-start`, `extraction-goods`, `extraction-working`, `extracted`,
  `extraction-received`, `extraction-upkeep` and `extraction-exhausted`. The graphical client shows none of
  it yet: [L15b](../../01-to-do/graphical-client/p3-ft-l15b-the-owners-screens.md)'s.

**The measure** (the plan's last open question), `ConcessionTests.cpp`'s "Measure" case: Ada builds Glaukos
South's port and project and runs 72 hours of the world at the server's pace, a simulated second a real one,
observed hourly. Her project extracts 72 totes of tin and receives 70 (two are on the surface and in transit
as the term ends), worth 2,522,395 credits at tin's base price (36,034 a tote), against 2,981,141 spent: the
port's 2,000,000 and its goods' 743,163, the project's equipment 207,978, and three days' upkeep 30,000. So
72 running hours return about 85% at base prices; the port pays back only with extraction after expiry, then
shared with rivals, and a market as thin as Jorvik's tin (0.05 a day of demand) would not take 70 totes at
that price. Left for balance trials.

Tested in `company` (`ConcessionTests.cpp`: the term published before construction; no exploitation before
a port; the grant, untouched by ten days of fast stepping; the incumbent's exclusivity, its project's hourly
surface, transit and receipt; the term spent by observations and lapsing for good; a rival then exploiting
from Jorvik; the plan's diagram, reserved, open, reserved by another, exclusive, reopened; depletion shared by
two projects to exhaustion, nothing replenished and no upkeep after; upkeep paid ahead or idle; only the
administrator observing, a retried observation and a retried delivery counting once; saves either side of the
grant and of the expiry; broken saves refused; the measure), `host` (`JournalTests.cpp`: the clock across a
crash and a recovery, a stop and a restart, downtime uncounted, never back, replayed with no host clock; the
inventory), `travel` (the step order), `console`, `query`, `content`, `world`, `remote`, `data`,
`client_model` and every `fixture` suite. The state hash pins in `company`, `fixture` (twice),
`fixture_alone`, `fixture_governance` and `fixture_development` moved: with the four new components
unregistered every one held, so the moves are the new empty storage and, in governance, the frontier's
`Deposits` as the world starts.

Left open: labour, the colony and its puppet government
([L87](../../01-to-do/corporate-power/p2-ft-l87-company-colonies-and-puppet-governments.md)), frontier regions in
the hosted world ([L86](../../02-in-progress/corporate-power/p2-ft-l86-port-sites-in-the-hosted-world.md)), a generated
frontier ([L12](../../01-to-do/space/p2-ft-l12-a-generated-frontier.md)), extraction balance, and the client's
screens.
