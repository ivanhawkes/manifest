---
title: 'Freight in the console and screens'
description: 'Freight seen and posted in query and the client'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references: null
---

Freight contracts ([L18](p3-ft-l18-freight-contracts.md)) seen and played by players: the
open ones at a venue in the query snapshot, console verbs and an owner's screen.

<!--more-->

**Done when** a player posts a load, bids to carry one, collects and delivers it from the console and the
client, and sees each contract's state.

## Built (2026-12-13)

- **Query.** `Snapshot::freight` (`FreightView`: the ID and the `World::Freight`), in issue order, holds the
  contracts open for bids with their origin at `tendersAt` (the venue the session watches, as the tenders are), those
  of the actor's companies as shipper or carrier in any state kept, and those it has bid on. A contract holds no bid:
  a company's own sealed bid is in its `CompanyView::bids`, and no other's is in any view. The protocol carries it
  (`Manifest.Query.FreightView`).
- **Console.** `freight post|cancel|bid|withdraw|collect|deliver|abandon [principal] <operands>` queue the seven rules as
  `tender`'s verbs queue a tender's, with the same usage errors; `freight list <venue>` asks the server for (or reads)
  the venue's open contracts as `tenders <venue>` does, and `observe` lists a player's contracts under `freight:`.
- **Client.** `ClientModel::PostFreight`, `CancelFreight`, `AdjustFreightBid`, `BidFreight`, `WithdrawFreight`,
  `CollectFreight`, `DeliverFreight` and `AbandonFreight` as `StartPort`'s are, `Screen::freight` (`FreightRow`), and
  a `freight` screen (`freight.rml`, modelled on `ports.rml`) reached from every screen's bar, its words in all four
  string tables. The model watches the docked venue while the market or the freight screen is shown.

## Decided (best guesses, for the user's review: [D-179](../../../decision-ledger.md#d-179))

- Open contracts are seen at their origin, where a carrier collects; a bidder keeps seeing the contract it bid on.
- A client collects and delivers by the contract's ship once its first collection has fixed one, else the first ship,
  as the port, extraction and expedition actions use the first ship.
- A bid steps by a hundredth of the most fee, at least a credit, as a tender's does: no new number. A post's item and
  destination are typed, as an expedition's fields are; the origin is the venue the first ship is docked at.
- No NPC carrier bids on freight; that remains the policy scripts' ([L39](../../01-to-do/players-tools/p6-ft-l39-policy-scripts-in-wasm.md)).

## Exit criterion

Met: in the `console` suite a player posts furs, another bids and wins them at the bid close, collects them at the
origin, flies to the destination and delivers them, each seeing the contract's state at each stage through
`observe`, the other player's view holding no sealed bid, and a withdrawn bid and a cancelled post; in `client_model`
the same through the model's rows and a post cancelled; the protocol round-trips the view in `remote`; and
`client_screens` loads the screen, steps and sends a bid, cancels a post, collects as the carrier and shows it in every
language. No world state or save layout changed, and no pinned hash moved.

**Plan:** [Economy plan](../../../economy-and-development-plan.md#l18-freight-contracts),
[D-174](../../../decision-ledger.md#d-174), [D-179](../../../decision-ledger.md#d-179)
