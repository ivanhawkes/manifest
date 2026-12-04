---
title: 'The network and Stage 4: trading'
description: 'The server and the trading loop'
date: '2026-11-20'
author: Ivan Hawkes
params:
    completionDate: '2026-11-23'
    due: null
    dependencies: null
    references: null
---

The network and Stage 4: the trading loop (2026-11-20 to 11-23).

<!--more-->

Task records as they were written at the time, newest first. Moved from `docs/history.md` on
2026-11-25; the [history index](../../../history.md) lists every record.

## Stage 4 cross-review — 2026-11-23

Codex reviewed `78615f9..175f0ad` in two rounds (`build/reviews/stage-4`). Its first attempt was cut
off by the service's filter before it wrote a review, an unchanged retry running through; the leads
it had left in its scratch, and a sweep of the stage's modules the user asked for, were fixed first
(`cfaef5a`): a fill dearer than its escrow aborted settlement, a delivery's payment and
procurement's other credits were unchecked, `Owed` and a bond's forfeit overflowed for large
tenders, a region could load with two projects under way, and a policy's floor below 0, near-limit
sums and casts, and content's turn, tax, funds and totes were unbounded. Round 1's five findings
(`830f217`): a policy estimated refuelling as tanks filled to the brim, so a laden ship chose a burn
whole totes could not fly; a save loaded with fees of no pad class, a tax carry past a withheld
credit or an opened tote of a million kilograms (`Identities::SetCharges`, `SetTotes`); and the
fixtures' goods ledger let any item fall in a consuming step, now exact against `Trade::Consumed`,
which every sink raises. The marketplace's order life and fee bps and arrears starting after the
clock were bounded as the user asked. Round 2 found each resolved and two more, fixed after it and
not reviewed again: a market with no `Fees` at all loaded, and the ledger skipped an item held
nowhere before a batch delivered it. A third round the user asked for, aimed at what the first two
had not examined, found four: the wire left out ships' policies and jobs, companies' bids and the
tenders, so a remote client saw none of them; refuelling opened a job's lot of pellets for the
magazine without the job knowing, so it blocked trying to unload what was gone (`World::LeaveLot`
now shrinks the lot, as a seizure does); and a job bid on contracts it could not deliver within
their window, defaulting on its bond. Those three are fixed. The fourth, a snapshot longer than a
network packet dropped (the trading scenario's is 63,567 bytes of 65,536), the user booked for
Jettison's next change, a message split across packets ([Jettison's
roadmap](../../../../../jettison/docs/kanban/README.md)), and delta snapshots in Manifest only if
that is not enough.

## Cards

- [x] [The console's long step](../../03-done/foundation/p2-ft-l26-the-consoles-long-step.md)
- [x] [A fast-forward over quiet steps](../../03-done/foundation/p2-ft-l27-a-fast-forward-over-quiet-steps.md)
- [x] [Docked fleets and the fast-forward](../../03-done/foundation/p2-ft-l28-docked-fleets-and-the-fast-forward.md)
- [x] [The network contract](../../03-done/foundation/p2-ft-n01-the-network-contract.md)
- [x] [The dedicated server and remote TUI](../../03-done/foundation/p2-ft-n02-the-dedicated-server-and-remote-tui.md)
- [x] [Several clients and reconnects](../../03-done/foundation/p2-ft-n03-several-clients-and-reconnects.md)
- [x] [Generic module boundaries](../../03-done/foundation/p2-ft-w01-generic-module-boundaries.md)
- [x] [The step, settlement and travel](../../03-done/foundation/p2-ft-w02-the-step-settlement-and-travel.md)
- [x] [The hosted book](../../03-done/foundation/p2-ft-w03-the-hosted-book.md)
- [x] [The regional economy](../../03-done/foundation/p2-ft-w04-the-regional-economy.md)
- [x] [Ships travel through the engine](../../03-done/foundation/p2-ft-w05-ships-travel-through-the-engine.md)
- [x] [Station life support and resupply](../../03-done/foundation/p2-ft-w06-station-life-support-and-resupply.md)
- [x] [Live and stale market observations](../../03-done/foundation/p2-ft-w07-live-and-stale-market-observations.md)
- [x] [Company-funded cargo upgrades](../../03-done/foundation/p2-ft-w08-company-funded-cargo-upgrades.md)
- [x] [The complete trading fixture](../../03-done/foundation/p2-ft-w09-the-complete-trading-fixture.md)
- [x] [Standing policies, autopilot and NPCs](../../03-done/foundation/p2-ft-w10-standing-policies-autopilot-and-npcs.md)
- [x] [The clean tender lifecycle](../../03-done/foundation/p2-ft-w11-the-clean-tender-lifecycle.md)
- [x] [Competitive procurement](../../03-done/foundation/p2-ft-w12-competitive-procurement.md)
- [x] [Regional governance](../../03-done/foundation/p2-ft-w13-regional-governance.md)
- [x] [Stage 4 closed](../../03-done/foundation/p2-ft-w14-stage-4-closed.md)
- [x] [The vertical slice](../../03-done/foundation/p2-ft-w15-the-vertical-slice.md)
- [x] [Onboarding at a neutral spaceport](../../03-done/foundation/p2-ft-w16-onboarding-at-a-neutral-spaceport.md)
- [x] [The cruise by acceleration](../../03-done/foundation/p2-ft-w17-the-cruise-by-acceleration.md)
- [x] [Transport and holding charges](../../03-done/foundation/p2-ft-w18-transport-and-holding-charges.md)
- [x] [Supply and demand pricing](../../03-done/foundation/p2-ft-w19-supply-and-demand-pricing.md)
- [x] [Fuel burn](../../03-done/foundation/p2-ft-w21-fuel-burn.md)
