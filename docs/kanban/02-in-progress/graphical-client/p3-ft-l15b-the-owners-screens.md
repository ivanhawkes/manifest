---
title: 'The owners'' screens'
description: 'Fees, taxes, station policy and ownership'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: null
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

[L04](../../03-done/corporate-power/p1-ft-l04-private-port-bookings.md),
[L05](../../03-done/corporate-power/p1-ft-l05-corporate-port-construction.md). The tax settings send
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
