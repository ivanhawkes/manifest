---
title: 'Port sites in the hosted world'
description: 'Each stargates region its own port site'
date: '2026-12-12'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies:
        - p1-ft-l05-corporate-port-construction
    references: null
---

Port sites for the world servers play: each eligible region of the stargates world its own site, so a
company can build a port there.

<!--more-->

[L05](../../03-done/corporate-power/p1-ft-l05-corporate-port-construction.md) built port construction on
authored sites (`site` on a scenario's venue) and authored them for the governance scenario alone, where its
suites run. The stargates world (`data/scenario-additions/stargates.yaml` over `trading.yaml`) has none,
and its port's goods, the industrial chains' (L79), are traded only there. **Done when** each of its regions
has one site, with a station body in its system's record, and `data/build.sh` leaves a site's market as
authored (it adds household goods to every highport today), with the world's own suites and the bots' runs
showing ports built.

## Must complete first

Choose where each site orbits, and whether a trading-fixture region gets one too, which moves its pins.

**Plan:** [Planetary plan](../../../planetary-development-plan.md#l05)
