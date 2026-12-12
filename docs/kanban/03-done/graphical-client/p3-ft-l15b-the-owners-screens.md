---
title: 'The owners'' screens'
description: 'Fees, taxes, station policy and ownership'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p1-ft-l04-private-port-bookings
        - p1-ft-l05-corporate-port-construction
    references: null
---

The graphical client's owners' screens: a venue's fees and a region's taxes shown and edited,
station policy and ownership views, and an owner's branding customised.

<!--more-->

**Done when** an owner sets a fee, a tax rate and a station policy in the client, and each applies
as the command's does.

## Must complete first

[L04](../corporate-power/p1-ft-l04-private-port-bookings.md),
[L05](../corporate-power/p1-ft-l05-corporate-port-construction.md). The tax settings send
`Manifest.Trade.SetWageTax` (L29, [D-098](../../../decision-ledger.md#d-098)), and a gate's fare scale
`Manifest.Travel.SetFareScale` (L35, [D-132](../../../decision-ledger.md#d-132)). A private venue's station
policy is its booking terms, `Manifest.Travel.SetTerms` (L04, [D-158](../../../decision-ledger.md#d-158)); a
company's quote, booking and cancelling (`Book`, `CancelBooking`) want a screen of their own, from the
snapshot's `MarketView::terms` and `ShipView::booking`, which only the console has so far. So do a company's
port (L05, [D-159](../../../decision-ledger.md#d-159)): the port sites, starting, delivering and abandoning
one (`StartPort`, `DeliverPort`, `AbandonPort`), and its construction from the snapshot's `ports`; and the
built port's looks. So do the frontier's concessions and extraction (L06,
[D-160](../../../decision-ledger.md#d-160)): the running clock, each region's deposits and concession, and
starting and equipping an extraction project (`StartExtraction`, `DeliverExtraction`), from the snapshot's
`running`, `deposits` and `extractions`.

**Plan:** [Roadmap](../../README.md#the-graphical-client)

## Record

Done 2026-12-12. **Done:** an owner sets a fee, a tax rate and a station policy in the client, and each
applies as the command's does (`client_model`, `client_screens`); a company's port and a private
station's booking are driven from the client too ([the graphical client](../../../client.md#screens)).
Built:

- **The snapshot** names the venues and gates whose charges its player sets (`Snapshot::operated`):
  those of the organisations they direct, and the gates their company owns that no organisation
  operates, over the network too. The screens find what a player owns from it.
- **Stations** (`stations`): each venue the player's organisation operates, its fees by pad class
  (docking, a berth's hour), the berth fee an occupant an hour and the interest on arrears, and at a
  private venue its terms: the priority premium and the companies denied, one denied by its ID or
  allowed again. *Apply* sends what changed, `Manifest.Company.SetFees` and `Manifest.Travel.SetTerms`.
  Each gate whose fare the player sets, by `Manifest.Travel.SetFareScale`.
- **Regions:** a governed region's wage tax, a percent a press, sent with its basic income and fines by
  *Apply* (`Manifest.Trade.SetWageTax`).
- **Ports** (`ports`): the scenario's port sites, open or held, the phase, the goods delivered and the
  day it must be built by; *Start a port*, *Deliver goods* from the first ship and *Abandon*
  (`StartPort`, `DeliverPort`, `AbandonPort`).
- **Travel:** each private destination's booking for the first ship, quoted as the console quotes it
  (`World::PriceOf`), standard and priority, and whether the venue denies the company; *Book* and
  *Book priority* send `Book` at the quote's revision with its cap as the most; the ship's open booking
  with *Cancel*.
- Over a server the content a quote and the sites need is the welcome's scenario's
  (`ClientModel::Contents`). A refusal is the status line's, in the player's words, as every request's.

Best guesses: a press moves a fee by a tenth of itself, at least a credit, an occupant's berth fee by a
credit, the interest on arrears and the wage tax by a percent, and the premium and a fare by ten.

Tested in `client_model`: in the governance world a port started, refused `SiteTaken` to a second
company, another started and abandoned, its goods delivered and the port built; its docking fee, premium
and a denial applied together and found in the world; Bea's quote denied and her booking refused
`NotAuthorised`, then allowed, booked at priority at the quote's cap and cancelled; a wage tax applied. In
the stargates world a gate's fare and a public venue's arrears applied, and its terms refused
`NotBookable`. In `client_screens`: the stations screen's word for none, a fare and a docking fee pressed
and applied, a wage tax pressed and applied, a port refused "Not enough credits." and then started, and
the four screens in French, German and Japanese with no problem. `client_strings`, `query`, `remote`,
`console` and `client_serve` pass. Frames of the ports and regions screens were captured on lavapipe.
No saved state changed, so no pin moved.

Left for [L15c](../../01-to-do/graphical-client/p3-ft-l15c-the-owners-screens-the-rest.md): concessions,
extraction, colonies, expeditions, a tender bid's influence, the tank exchange, a public port's operating
tender (in no snapshot yet) and a venue's bookings shown to its owner. Station looks and an owner's
branding are [L63](../../01-to-do/graphical-client/p9-ft-l63-stations-branding.md)'s.
