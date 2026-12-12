---
title: 'Modular oxygen banks, larger hulls'
description: 'Tanks exchanged one at a time'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies: null
    references: null
---

Modular oxygen banks and larger hulls: a ship's oxygen in separate tanks, each refilled or exchanged
on its own while the others keep supplying, with more tanks on larger hulls.

<!--more-->

**Done when** a ship exchanges one tank without losing supply, and a larger hull carries a
proportionally larger bank.

## Must complete first

Settle the tank, storage and refill rules ([D-050](../../../decision-ledger.md#d-050)).

**Plan:** [Ships plan](../../../ships-plan.md#modular-oxygen-banks)

## Settled (the lead's, 2026-12-12)

The user asked for L07 to start now, before the first loop is played. The plan's open rules, settled
([D-162](../../../decision-ledger.md#d-162)):

1. **A hull's bank** is a number of standard tanks scaled by its crew and an authored endurance (days
   of oxygen for the crew), never by cargo volume, and not the starter's tanks copied onto every hull.
   The standard tank holds 200 kg, as the carrier's do.
2. **The tank as a thing:** dry mass and packed volume authored per tank type, counted in the hull's
   mass, outside the trade hold; serviced only docked; an exchange takes a short service time
   (`balance.yaml`, a first guess of 10 minutes) during which the ship stays docked; automated by
   the station.
3. **Exchanging a tank:** at a venue that sells oxygen, the emptiest tank swapped for a full one; the
   oxygen left in the removed tank to the company's stock at that venue, its owner kept; the full tank
   paid for at the venue's oxygen price plus a fixed exchange fee (`balance.yaml`); refused, writing
   nothing, if the company cannot pay or the venue has no full tank's worth; an overfill refused
   without losing the source's stock.
4. **The draw order** stays first tank first.
5. **A console command** for an exchange; the graphical client only if trivial.

## Built (2026-12-12)

**Done:** the medium freighter's bank of two standard tanks, made by the rule, is drawn first tank
first and exchanged a tank at a time, every kilogram keeping its owner through consumption, a partial
refill, a refused overfill, a save and an identical retry ([stations: exchange](../../../stations.md#exchange),
[ships plan](../../../ships-plan.md#modular-oxygen-banks)). As settled, with these choices of the
build's:

- **The bank** is authored as `oxygenBank: {tankId, endurance}` in `data/ships/hulls.yaml`, and
  content makes the hull's `oxygenTanks` from it (`Content::TanksOf`): its occupants times its
  endurance times `lifeSupport.oxygenKilogramsPerOccupantDay`, in tanks rounded up, never fewer than
  two (`kMinOxygenTanks`), so one is exchanged while another supplies, and at most 64. Tank types are
  `Manifest.OxygenTank` records in the new `data/ships/oxygen-tanks.yaml`: `TankOxygenStandard`, 200
  kg, 120 kg dry, 0.4 m³; `TankOxygenCylinder`, the starter's, 10 kg, 9 kg dry, 0.03 m³. The starter
  keeps its own cylinders, which the rule gives back as its three (one occupant, 30 days).
- **The banks:** the compact single-seat one crew, 30 days, two standard tanks (the least, 400 kg); the
  long-haul trader six crew, authored here, 45 days (its `LifeSupportDays`), two tanks; the medium
  freighter four crew, 100 days, two tanks, where it had four 50 kg tanks; the pulse carrier twelve crew,
  100 days, its six tanks unchanged.
- **The exchange** is `Manifest.Company.Exchange` on `Company::Service{shipId}`. The full tank's
  oxygen is the company's at the venue: its loose oxygen (`World::Loose`, a new `Stock::loose`) first,
  then its whole totes, and the whole totes it lacks bought at the venue's asks through the book, all
  or none (`Trade::Buyer` gained `all`). So the company pays the venue's price for the oxygen it
  lacks, in whole totes, rather than for exactly the tank's kilograms: the book trades totes, and the
  station's broker's stock is reserved behind its asks. The removed tank's oxygen joins the company's
  loose oxygen there, each whole tote of it its holding. The fee, 25 credits, goes to the venue's
  account; `World::LifeSupport::servicedUntil` holds the ship 600 s, `Travel` and `Undock` refused
  with the new `Result::InService`. The overfill refused is the warehouse's: oxygen whose totes, with
  what is reserved and the company's resting buys, pass `kMaxWarehouseTotes` (`CapacityExceeded`); a
  bank with every tank full is refused the same.
- **Saves:** `Stock::loose` and `LifeSupport::servicedUntil` are saved; a load refuses a loose good of
  a tote or more, of nothing, or out of order. No new component, so the inventory's list is as it was.
- **Console:** `service exchange [principal] <ship>`, and `observe` lists loose oxygen; the snapshot's
  `CompanyView::loose` carries it. The graphical client sends no exchange yet:
  [L15b](../../02-in-progress/graphical-client/p3-ft-l15b-the-owners-screens.md)'s.

**Pins:** the five world-hash pins (`company`'s replay, and `fixture`, `fixture_alone`,
`fixture_governance` and `fixture_development`) moved with the save's layout alone: with the two new
saved fields and the command's registration taken out, every one held at its old value.

**Evidence:** `company` ("A larger hull's bank is exchanged a tank at a time, every kilogram keeping its
owner (L07)", and the loose bounds a load refuses), `data` (every hull's bank by the rule), `content`
(a bank's and a tank's refusals), `console`, `command`, and every `fixture*` suite.
