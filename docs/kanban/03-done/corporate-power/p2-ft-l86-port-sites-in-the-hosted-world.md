---
title: 'Port sites in the hosted world'
description: 'Each stargates region its own port site'
date: '2026-12-12'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p1-ft-l05-corporate-port-construction
    references: null
---

Port sites for the world servers play: each eligible region of the stargates world its own site, so a
company can build a port there.

<!--more-->

[L05](p1-ft-l05-corporate-port-construction.md) built port construction on
authored sites (`site` on a scenario's venue) and authored them for the governance scenario alone, where its
suites run. The stargates world (`data/scenario-additions/stargates.yaml` over `trading.yaml`) has none,
and its port's goods, the industrial chains' (L79), are traded only there. **Done when** each of its regions
has one site, with a station body in its system's record, and `data/build.sh` leaves a site's market as
authored (it adds household goods to every highport today), with the world's own suites and the bots' runs
showing ports built.

## Settled (the lead's, 2026-12-12)

Each region of the added systems, which L05's rules make eligible (none is a player's home at world start),
gets one site, its station body orbiting the region's planet. The trading fixture's regions get none, so its
pins stay. The bots' exit, where no bot builds a port, is a player's command in the world.

## Built (2026-12-12)

**Done,** with the bots' run as the one part not met as written: each of the twelve regions of Tiryns and
Undina has a site, and `data/build.sh` leaves its market as authored. As built:

- **Sites:** `Venue<Name>Port` for each of the twelve (Bifrost, Birka, Brokkr, Holmgardr, Hvammr, Jotunheimr,
  Miklagardr, Nidaros, Sigtunir, Skalholt, Straumfjordr, Uppsalir), appended to the venues of
  `stargates.yaml` after every highport, as the content check requires (a site serves regions a venue before it
  serves): private, no operator, serving its region, with the governance sites' twelve rows of zeros. A site's
  station body is in `system-tiryns.yaml` or `system-undina.yaml`, 13,000 km out and 90 degrees round from
  the first highport, between the highports' 12,000 km and the stargates' 14,000 km. A
  planet's second site (Ariadne, Circe, Keleos) is at 13,200 km, 270 degrees on, so no two stations share an
  orbit.
- **`data/build.sh`** gives the highports' goods and the households' wants to every highport but a site
  (`(.site // "") == ""`), so a site's market stays as authored, which the loader requires.
- **No pin moved:** the stargates world is pinned by no suite, and the trading fixture's regions have no site.
  The loader accepted the world as it stood (`manifest-validate`, scenario stargates).

Tested in `company` (`PortTests.cpp`: the stargates world has twelve sites with empty markets, and a company
whose ship starts where a site's region is served starts, works and builds a port there, one station made);
the world's suites pass: content, data, validate_*, host, bot_smoke, cli_serve*, company, travel, policy,
console, world, command, trade, query, remote, client_*, and every fixture* suite.

**The bots' run:** no bot or standing policy builds a port (`StartPort` is a player's command only, in the
console, and the bots' jobs are trades), so a bots' run cannot show one built. A 12-hour run of
`manifest-traders` on `stargates` (15 ships, `--established 10000`, `--activity`) ran clean with the sites in
the world: 22 regions, 100 totes hauled, none of the activity log's `port-*` entries, as expected. Building by
a player's command is the exit, tested above; **left open:** a bot or policy that builds a port.

**Plan:** [Planetary plan](../../../planetary-development-plan.md#l05)
