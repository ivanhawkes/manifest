---
title: 'Expedition sponsors and deadlines'
description: 'Government sponsors, cancellation, the deadline'
date: '2026-12-12'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p2-ft-l10-a-fixed-gate-pair
    references: null
---

The rest of an expedition's preparation as its settled rules have it, beyond L09's company sponsor:
a government sponsor and its public procurement, cancellation before launch, the 45-day deadline and
its extension, and raising the cap.

<!--more-->

**Done when** a government funds an expedition from its region's treasury, its gates public assets and
never its governor's company's, its equipment tendered under the existing tender rules; cancellation
before launch releases the unspent reserve, the mobilisation, paid services, delivered goods and awarded
tenders staying spent, the sponsor's or owed; a project not launched within 45 days of funding pauses
until its sponsor extends it, with no penalty beyond the time; and a payment the reserve cannot cover
waits for the sponsor to raise the cap by an explicit command — with tests for each and saves either
side.

## Must complete first

[L10](p2-ft-l10-a-fixed-gate-pair.md), which moved these here
([D-165](../../../decision-ledger.md#d-165)).

**Plan:** [Space plan](../../../space-plan.md), its [settled rules](../../../space-plan.md#settled-rules-l09)

## Why apart

L09's record left them to L10, but they are the preparation's, before launch, and the pair L10 delivers
needs none of them. A government sponsor brings public accounts and procurement through tenders, a piece
of its own; cancellation, the deadline and the cap are the same funding's life, and L09's company
sponsor reserves all its services at funding, so no payment it makes yet can outrun the cap.

## Decided (2026-12-12)

What the settled rules left open, settled as best guesses from D-163 and the plan
([D-168](../../../decision-ledger.md#d-168)), each with its reason:

1. **A government sponsors by the same command,** `Manifest.Company.FundExpedition` with `regionId` and no
   company, sent by the player directing the region's governor (an AI-run region funds none: no AI rule for it is
   selected), from its public account, at a venue serving the region, where its tenders deliver.
2. **Its equipment is tendered under the existing rules,** the expedition named as the tender's project, and paid
   from its reserve: the plan pays "delivered equipment and completed services" from the reserve, and the
   reserve is "spendable on nothing else". So a tender's budget is held from, and its rest returned to, the
   reserve while the expedition prepares; the quote is unchanged, so a government routinely raises its cap
   for the goods, the explicit authorisation the plan asks for. Priced at `expeditions.priorityPremium`, 0.5,
   the public port's, a public build of the same kind.
3. **A payment the reserve cannot cover is refused `InsufficientFunds`,** a tender's budget or the launch's
   services, and waits for `Manifest.Company.RaiseExpeditionCap`, whole credits from the sponsor's account into
   the reserve; nothing is borrowed. The launch no longer pays less than the services when short. A company's
   reserve still covers its services, so only a government meets it in play.
4. **Its gates are public assets:** operated by the region's governor as a lane's gates are, so the player
   directing that government scales their fares and their tolls go to the regions below, never to its
   director's company. Its crossing supplies, which a government with no ships cannot carry, are the pair's own
   `Stock` at its origin venue, which it tenders for from the treasury.
5. **Cancellation** (`Manifest.Company.CancelExpedition`, before launch only) returns the reserve and frees the
   sites; a company's delivered goods go back into its stock at the venue (what its warehouse has no room for
   stays on the expedition); a government's, having no store, the cancelled expedition holds, as a cancelled
   project does. A government's open tenders are cancelled by the step's tenders, their budgets to the treasury,
   and its awarded ones deliver on into it. The phase is `Cancelled`, after `Building`.
6. **The deadline is on the step clock,** as the 7 `workDays` it bounds are: `expeditions.deadlineDays` (45) from
   funding, saved as the step it falls at. Paused, the launch is refused and the origin gate's work stops;
   deliveries and tender contracts go on, so no supplier pays for the pause. `Manifest.Company.ExtendExpedition`,
   only once paused, sets it as far again and the work on from where it stopped, with no other penalty. The pause
   is read from the deadline, no system marking it, so it is shown by the deadline the record carries.
7. **Blocked** was built by L10 ([D-165](../../../decision-ledger.md#d-165)); nothing here changes it.

## Built (2026-12-12)

- **The record:** `World::Expedition` gains `regionId` (its sponsor, one of it and `companyId`) and `deadline`,
  and the phase `Cancelled`; saved, checked as a save loads (one sponsor, a deadline, nothing held once
  cancelled, the goods it may hold), and a tender's project may name an expedition. In the snapshot whole.
- **Commands** (`Expeditions.cpp`): `FundExpedition`'s government sponsor, `CancelExpedition`,
  `ExtendExpedition` and `RaiseExpeditionCap`; the sponsor's commands (launch, bans, outage) from the player
  directing it; `World::Equip` starts the origin gate from a company's delivery or a tender's.
- **Procurement** (`Procurement.cpp`): `Publish` for an expedition, its budget from and back to the reserve,
  its open pair's supplies from the treasury; `manifest.tenders` cancels a cancelled expedition's open tenders.
- **Travel:** a government's pair's store is the pair's own `Stock` (`StoreOf`).
- **Tuning:** `expeditions.deadlineDays` 45 and `expeditions.priorityPremium` 0.5 (`balance.yaml`), held to
  their ranges. **Console:** `expedition fund-public|cancel|extend|raise`, the sponsor and deadline in its state.

## Met

In `company_expeditions` (`ExpeditionTests.cpp`): a government refused without its director, with both
sponsors, from a venue not serving its region or short of treasury; funded from the treasury, its director's
company untouched; its seven goods tendered at Birka for 11,717,948 credits, the tenders its reserve could not
cover refused until the cap was raised by 7,517,948, Bea's company winning and supplying each, the last starting
its gate; its launch refused short of the services until raised again; its gates operated by the region's
governor, scaled by its director and not by Bea, and a crossing taking supplies from the pair's store with no
fare to Ada's company. A company's expedition cancelled with part of its steel delivered: the reserve back, the
mobilisation spent, the steel in its stock, nothing more of it allowed, its sites funded by another, and one
launched refused. A government's cancelled: its open tender cancelled in the step, the budget and reserve back,
its awarded tender delivering into the cancelled expedition. A preparation paused at its deadline, refused its
launch and another's extension, extended to resume its work where it stopped, launched with the contingency back
as on time. Saves either side of funding, the cap raised, the launch, each cancellation and the extension load
as they were and replay to the same world; a save naming both sponsors, no deadline, or credits held once
cancelled does not load. In `console`, the new verbs sent and refused.
