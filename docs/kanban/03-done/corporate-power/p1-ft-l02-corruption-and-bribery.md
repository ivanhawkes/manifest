---
title: 'Corruption and bribery'
description: 'A governor''s corruption trait and a bribe'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies: null
    references: null
---

Simple corruption and bribery, after clean tenders: a governor's corruption trait and an abstract
bribe that can move an eligible bid's ranking, kept apart from ordinary expenses and recovered on a
load.

<!--more-->

**Done when** a bribe changes a ranking only within eligibility, and its expense and the tender
survive a save.

## Must complete first

Settle the remaining scoring and cost choices.

**Plan:** [Planetary plan](../../../planetary-development-plan.md#l02),
[governance](../../../governance.md#corruption-and-influence)

## Settled (the lead's, 2026-12-12)

The plan's selected points stand. Its open points, settled ([D-157](../../../decision-ledger.md#d-157)):

1. **The trait:** each government, AI or player, has one corruption trait in [0, 1], authored per region in
   scenario data, `procurement.corruption` (0.1) where none is given; set only by authored or server rules, and
   saved. The shipped scenarios: most at the default, Glaukos West 0.7, Phestos Deeps 0.6, Briseis Saltworks 0.8.
2. **The score:** a bid's scored price is its total less the trait times its influence, never below its total
   times 1 less `procurement.maxInfluenceShare` (0.25, a first guess). With trait 0 influence changes nothing.
   The lowest score among qualified bids wins, ties as the clean tender breaks them. Bribery never makes a late
   or invalid bid eligible, never lifts the budget, never touches a protected region.
3. **The cost:** charged from the company's own account as the bid is placed, in the same settlement, to a sink,
   and an influence expense in its ledger apart from ordinary expenses. Not refunded if the bid loses or the
   tender lapses. Shown to the payer alone, on its bid and in its ledger.
4. **Versioned:** the score's terms are `Procurement::kScoreVersion`'s.
5. **Saved with the bid;** the request ledger answers a retried or recovered request, so it neither charges nor
   awards twice.
6. **A standing bid policy** bribes only from an explicit allowance in its settings, 0 by default.
7. **The command:** the bid takes an optional influence, in the console at least.

## Built (2026-12-12)

**Done:** a bribe changes a ranking only within eligibility, and its expense and the tender survive a save. As
settled, with these choices of the build's ([corruption and influence](../../../governance.md#corruption-and-influence)):

- `World::Region`'s `corruption` holds the trait; content checks it, and the scenario key `corruption`, in
  [0, 1]; a load refuses one outside it. `World::Bid`'s `influence` is what its company has paid on it.
- `Manifest.Procurement.Bid` takes `influence`, whole credits at least 0. It is checked after every other
  refusal, then charged: a replacement's adds to the bid's, and a withdrawn or losing bid's stays spent. Below 0,
  or more than the bid can hold, is `InvalidPrice`; more than the account holds, `InsufficientFunds`.
- A protected region is one a player directs: influence on its tender is refused `NotAuthorised`, and at the
  award its corruption counts as 0, so influence paid before a player came to direct it sways nothing.
- The score, version 1, is integer: the trait in basis points to the nearest, the sway and the bound each
  rounded down. The contract is at the bid's total, never its score.
- The ledger is the activity log: an `influence` line, the region its place. No query, view or market report
  but the payer's own bid shows it.
- `Policy::Set` and `World::Policy` take `influence`, the allowance; with one, the job pays all of it on each
  bid on an AI-run region whose corruption is above 0, where its account holds it beside the outlay and the bond.
- Console: `tender bid ... [revision] [influence]` and `policy ... [margin%] [influence]`; `observe` shows a
  bid's influence paid and a policy's allowance. The graphical client has no bid screen, so nothing was added
  there; a bid screen is [L15b](../../02-in-progress/graphical-client/p3-ft-l15b-the-owners-screens.md)'s.

Tested in `procurement` (zero and non-zero corruption, the bound, equal totals, an invalid bid, the budget, the
bid-close step, a protected region, charged once with a retry answered from the ledger, never refunded, its
company's alone, saves pending, before and after a swayed award, and a broken save refused), `policy` (an
allowance of 0 never bribes; one pays only where a government can be swayed) and `console`. The state hash
pins in `company`, `fixture`, `fixture_governance` and `fixture_development` moved: with the new fields
neither saved nor in the commands' payloads, all four held their old pins, so the moves are bytes alone.

Left open: whether players see a government's corruption, and the client's bid screen
([planetary plan](../../../planetary-development-plan.md#l02)).
