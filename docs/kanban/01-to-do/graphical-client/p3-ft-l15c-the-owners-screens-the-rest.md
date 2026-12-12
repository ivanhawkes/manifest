---
title: 'The owners'' screens, the rest'
description: 'Concessions, colonies, expeditions, bids, oxygen'
date: '2026-12-12'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies:
        - p3-ft-l15b-the-owners-screens
    references: null
---

The graphical client's screens for what only the console has after L15b: the frontier's concessions,
extraction and colonies, expeditions, a tender bid's influence, a ship's tank exchange, a public port's
operating tender, and a venue's bookings shown to its owner.

<!--more-->

[L15b](../../03-done/graphical-client/p3-ft-l15b-the-owners-screens.md) built the owners' screens: a
venue's fees and booking terms, a gate's fare, a region's wage tax, a company's port and a private
station's booking. **Done when** a player starts and equips an extraction project, founds and supplies a
colony, funds and launches an expedition, bids on a tender with influence, exchanges a ship's tanks and
bids for a public port's operation in the client, each applying as the console's command does.

## What remains

- The frontier: `StartExtraction`, `DeliverExtraction`, `StartColony` and `DeliverColony`, from the
  snapshot's `running`, `deposits`, `extractions` and `colonies`
  ([L06](../../03-done/corporate-power/p1-ft-l06-resource-concessions-and-colonies.md),
  [L87](../../03-done/corporate-power/p2-ft-l87-company-colonies-and-puppet-governments.md)).
- Expeditions, the console's `expedition state|fund|deliver|launch`, from `expeditions`
  ([L09](../../03-done/space/p2-ft-l09-stargate-expedition-rules.md)).
- A tender bid with its influence ([L02](../../03-done/corporate-power/p1-ft-l02-corruption-and-bribery.md)),
  and a ship's tank exchange with the company's loose oxygen (`CompanyView::loose`,
  [L07](../../03-done/ships-and-drives/p2-ft-l07-modular-oxygen-banks-larger-hulls.md)).
- A public port's operation and its bids, in no snapshot or console command yet
  ([L85](../../03-done/corporate-power/p2-ft-l85-port-leverage-pilot.md)): those first, then `BidOperation`.
- A venue's bookings, other companies' among them, shown to its owner: the snapshot holds only the
  player's own ships' bookings.

Station looks and branding are [L63](p9-ft-l63-stations-branding.md)'s.

**Plan:** [Roadmap](../../README.md#the-graphical-client)
