---
title: 'Port leverage pilot'
description: 'A public port-capacity tender and its contract'
date: '2026-12-12'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies:
        - p1-ft-l05-corporate-port-construction
    references: null
---

The first leverage pilot after corporate port construction: a public port-capacity project, supplied by
tender, with one company holding an operating or supply contract.

<!--more-->

Moved out of [L05](p1-ft-l05-corporate-port-construction.md), which built
the company's own port. Public money that builds a public asset makes no company its owner; operating or
supply rights come from a separate agreement won by tender ([planetary plan](../../../planetary-development-plan.md#l05)).
**Done when** a region's public port-capacity project is supplied by tender and one company runs it or
supplies it under a contract whose parties, owner, term, payment and failure are settled and tested.

**Plan:** [Planetary plan](../../../planetary-development-plan.md#l05)

## Record

Done 2026-12-12. The lead settled the parties, owner, supply, contract and failure (recorded as
[D-164](../../../decision-ledger.md#d-164) and in the [plan](../../../planetary-development-plan.md#l05)); the
rest are best guesses, marked below. How it works is in [stations: public ports](../../../stations.md#public-ports).

**Built.**

- A tuning project that `buildsPort` (`ProjectPublicPort`, a company's port's goods), a third outcome beside a
  recipe and a skill. Its region's governor queues it with `Manifest.Procurement.Queue` (`UnknownTarget` with no
  site, `SiteTaken` where a company holds it); its goods are tendered from the treasury and delivered as a
  rank's are. Queued, under way or done, it holds the site: `StartPort` there is `SiteTaken`.
- Done, `manifest.ports` makes its station and a saved `World::Operation` on the site's market. The region's
  government runs it, and as each day ends the venue's takings go to the treasury.
- The operating tender: as the next day ends it opens for `ports.operation.bidDays` (2);
  `Manifest.Company.BidOperation` places or replaces a sealed share in basis points; at the close the highest
  share wins, then the earliest accepted, then company ID, whose company can lock `ports.operation.security`;
  its Corporation runs the port for `ports.operation.termDays` (30) on open terms, then it is tendered again.
- Each day's end: the operator pays the share it owes of the day before, then collects the day's takings,
  owing its share of them. One that cannot pay is in default: the security forfeit for the share of the term
  left, rounded down (D-042's rule), the rest returned, and the region runs the port until it is tendered again.
- `SetTerms` refuses a denial at a public port (`NotAuthorised`): a premium only (D-048).
- The AI's rule: an AI-run region with nothing under way queues its public port where its site is open, once
  the world has run `ports.publicAfterDays` (30), and its treasury holds what the goods would be tendered for
  at its first venue.

**Decided here (best guesses, for the lead to confirm).**

- The takings are all the port's venue account holds, docking and berth fees with arrears and any other fee
  paid there, swept daily; the share is paid a day in arrears, so an operator that has spent them can default.
  Routing only docking and berth fees to the operator as they are charged would touch every charge in
  `travel` and `company`.
- The security is a fixed `ports.operation.security` (50,000), as a share contract has no total for D-042's
  rate to apply to.
- The AI waits `ports.publicAfterDays` from the world's start, so its rule does not take every AI-run site at
  once and close D-159's race to companies (L86's test of it failed without the wait).
- A project's goods are tendered only where the region's first venue prices them: the governance scenario's
  Jorvik prices none of the port's goods, so its public ports are tested with goods bootstrapped into the
  project, and supply by tender in the stargates world, whose highports price them.

**Measures** (the skipped `Measure: a public port's pilot...` case in `PortTests`, run by name): the stargates
world, a player buying Ariadne Bifrost, its treasury set to 5,000,000, against the same world with no pilot.
The goods were tendered for 1,869,562 credits (against a company's port's 2,000,000 cost and its goods); built
10 days after queueing, operated 3 days later by a company bidding 2,500 bps. Over the next 10 days the port
took 0 credits with no ship docked, while Bifrost's highport took 50,106 with or without it; the treasury ended
at 3,441,503 with the pilot and 5,311,065 without, the difference the goods; the operator was 53,168 down, its
50,000 security and its own ship's berth fees. A public port on a site with no market draws no traffic under
today's policies, so its operator only risks its security: worth fixing before balance rules (a market at the
port, tenders delivered there, or routes through it). Alternative suppliers and routes are not measured.

**Tests** (`company`'s `PortTests`): supply by tender to a built, region-run port; queueing only on an open
site; the operating tender's award, passing an unfunded top bid, re-tendering with none; daily payment;
default and reversion; re-tender at the term's end; saves either side of the award and the default and a
retried bid answered once from the ledger; a broken operation refused at load; the AI's rule. Also `content`,
`data` and `host` (the saves' inventory).

**Pins moved:** `fixture` (two), `fixture_alone`, `fixture_governance`, `fixture_development` and `company`'s
save pin, by the saved `Operation` storage alone: with it unregistered each held its old value.

**Exit criterion met:** a region's public port is supplied by tender and one company runs it under a contract
whose parties, owner, term, payment and failure are settled and tested.

**Open:** a bot or policy that bids; a public port's market. The operation and its bids are in the snapshot, the
console and the client since [L15c](../../03-done/graphical-client/p3-ft-l15c-the-owners-screens-the-rest.md).
