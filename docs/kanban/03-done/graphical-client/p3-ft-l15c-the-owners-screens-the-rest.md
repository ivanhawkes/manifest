---
title: 'The owners'' screens, the rest'
description: 'Concessions, colonies, expeditions, bids, oxygen'
date: '2026-12-12'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p3-ft-l15b-the-owners-screens
    references: null
---

The graphical client's screens for what only the console has after L15b: the frontier's concessions,
extraction and colonies, expeditions, a tender bid's influence, a ship's tank exchange, a public port's
operating tender, and a venue's bookings shown to its owner.

<!--more-->

[L15b](p3-ft-l15b-the-owners-screens.md) built the owners' screens: a
venue's fees and booking terms, a gate's fare, a region's wage tax, a company's port and a private
station's booking. **Done when** a player starts and equips an extraction project, founds and supplies a
colony, funds and launches an expedition, bids on a tender with influence, exchanges a ship's tanks and
bids for a public port's operation in the client, each applying as the console's command does.

## Record

Done 2026-12-12. **Done:** a player starts and equips an extraction project, founds and supplies a colony, funds
and launches an expedition, bids on a tender with influence, exchanges a ship's tanks and bids for a public port's
operation in the client, each applying as the console's command does (`client_model`, `client_screens`;
[the graphical client](../../../client.md#screens)). Built:

- **The snapshot and the console first.** `Snapshot::operations` holds each public port's operation
  ([L85](../../03-done/corporate-power/p2-ft-l85-port-leverage-pilot.md)), its sealed bids only those of the
  actor's own companies (the administrator's all); `Snapshot::bookings` holds the open bookings, any company's, at
  the venues in `operated`. Both cross the remote protocol. The console has `port bid <site> <company> <share>`
  (`BidOperation`), `port sites` shows a public port's operation and the principal's bids, and `observe` the
  bookings at the venues the principal operates. A connected console now reads the views that need a scenario's
  content (`port sites`, `concession state`, `expedition state`, `booking quote`) from the server's scenario's, loaded at
  the first use: they threw "no scenario selected" before.
- **`frontier`:** the running clock, each region's reserves and concession, the venues an extraction may haul to
  (public, or the player's organisation's, serving the region), each project with its equipment, and the colonies;
  *Start a project*, *Deliver* (equipment, then robots), *Found a colony* under a typed name and *Supply*.
- **`expeditions`:** every expedition with its phase, equipment and days; *Deliver* and *Launch*; and a form of three
  typed fields (its jump point here, the target system, its jump point there) with the jump points of the docked
  venue's system and the twelve nearest systems far enough away listed beside them, sent by *Fund it* from the venue
  the first ship is docked at.
- **`market`:** under the tenders a bid's total and influence, a percent of the budget a press, placed or replaced.
  **`service`:** *Exchange the emptiest tank* and the company's loose oxygen. **`ports`:** a public port's operator or
  the hours left to bid, and the company's sealed share, a percent a press, sent with *Bid*. **`stations`:** the open
  bookings under each venue the player operates.
- Strings in English, French, German and Japanese (`client_strings` passes), the navigation on every screen.

Best guesses: a press moves a bid's total and its influence by a percent of the tender's budget, at least a credit;
a public port's share by a percent of its takings, beginning at ten percent for a company with no bid; the
expedition screen lists the twelve nearest systems; an extraction's haul venue is picked from a list, an expedition's
route typed, as a galaxy panel is a card of its own. The influence a bid carries is paid as it is accepted and added
to the bid's, so a replacement's starts at nothing and what is paid so far is shown beside it.

Tested in `client_model` (the governance world: an extraction `Closed` before any port, `NotAuthorised` against
another company's exclusive concession, `WrongVenue` for another region's port, then started and equipped; a
colony refused a blank name and a rival, supplied and founded; the stargates world: an expedition funded,
refused `UnknownTarget`, `InvalidQuantity` and `SiteTaken` as the command refuses it, equipped, `Closed` before its
gate is worked and launched; a tender's bid and its replacement with influence; a tank exchange, refused while the
tanks are full; a public port's bid, sealed to its company, replaced and clamped, and refused past its close; a venue's
booking seen by its owner), in `client_screens` (each new screen's buttons and words, and the screens in French,
German and Japanese), in `company` (a public port's operation and sealed bids in the snapshot) and in `console`
(`port bid` over a connection and its refusals hosted, the operation and bookings printed). `query`, `remote`,
`host`, `content`, `data`, `discord`, `bot_smoke`, `client_strings`, `client_smoke` and `client_serve` pass. No saved state
changed, so no pin moved.

Not built, still the console's: withdrawing a tender's bid; cancelling, extending or raising the cap of an expedition,
a pair's bans and outages; a government's expedition from the client.

**Plan:** [Roadmap](../../README.md#the-graphical-client)
