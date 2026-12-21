---
title: 'Colony claims that lapse'
description: 'A claim held by a deposit and a deadline, saved'
date: '2026-12-21'
author: Ivan Hawkes
params:
    completionDate: '2026-12-22'
    due: null
    dependencies:
        - p3-ft-l90-terraforming-and-a-colonys-market
    references: null
---

A colony's claim on a frontier world costs nothing and never lapses, so one company could claim every generated world
and hold the frontier without paying to settle it; and a colony that waits or fails has no state a save keeps for it.
The [planetary plan](../../../planetary-development-plan.md#l13-settlement-and-terraforming)'s "saved claim races and
waiting states", moved to [L90](p3-ft-l90-terraforming-and-a-colonys-market.md) and left
by it. Asked for by the user on 2026-12-21.

<!--more-->

**Done when** a claim on a frontier world holds a deposit and lapses unfounded at a deadline, a rival may then claim
it, a company may give up its claim, and a colony that goes too long without its needs fails in a state that is saved,
logged and shown; each through replay and a save and load mid-way.

## Built (2026-12-22)

- **A claim with a deposit and a deadline** ([D-189](../../../decision-ledger.md#d-189), best guesses for the user's
  review; [a company's colony](../../../economy.md#a-companys-colony)): `StartColony` holds `colony.deposit` from its
  company's account, refused `InsufficientFunds` short of it, and saves `Colony::deposit` and `Colony::deadline`,
  `colony.deadlineDays` of steps on. Founding returns the deposit whole. `manifest.colonies` wakes at a gathering
  colony's deadline and lapses it (`colony-lapsed`); `Manifest.Company.AbandonColony{colonyId}`, its company's
  principal's, gives it up first (`colony-abandoned`). Either keeps `colony.chargeBps` of the deposit, returns the
  rest and the goods delivered to the company's stock where they were delivered, and leaves the colony
  `ColonyPhase::Lapsed`, its region free to claim.
- **A failing colony:** each day's end counts a founded colony's short days in a row (`Colony::shortDays`), only
  while it has a market to buy from, on a generated world from its port's completion; at `colony.failDays` it is
  `ColonyPhase::Failed` (`colony-failed`): its own people (`Colony::people`, the founders as they grew) leave the
  region, those there before it staying, its governor cleared, so any company may claim the world again; a colony
  founded there later keeps what the failed one terraformed.
- **Shown:** the console's `concession state` gives the claim's terms, each gathering colony's deposit and lapsing
  step and a colony's short days, and `concession abandon` sends `AbandonColony`; the client's `frontier` screen
  shows a claim's deposit and the day it lapses on, the short days, a failed or lapsed colony, and *Abandon* on the
  player's own gathering one.
- **Proved** in `company`: two claims in one step, the first accepted holding the region, in either order and the
  same hash run again; a claim refused short of its deposit, lapsing at its deadline with its charge kept and its goods
  returned, a rival's claim after it, an abandoning's refund and its refusals, and the deposit back whole on founding;
  a colony on a region with 25,000 people of its own failing on its tenth short day in a row and not after a day
  supplied, leaving those people, saved and loaded failed, refused supplies and abandoning, and claimed and founded
  again keeping its terraforming; a claim gathering and a colony
  failing, each saved and loaded mid-way, the same hash as the run straight through. `company_expeditions`: a
  generated world's colony, unfed while its port is built, counting no short day till it is, then its first; and the
  deadline in `Broken`. `console` and `client_model` the shown terms. No fixture pin moved.

**Decided:** a lapsed or abandoned claim is kept as `ColonyPhase::Lapsed` rather than destroyed, so the colonies'
system writes no `Identity` and is ordered against the observation where the policy module is not registered; the
failed colony's polity is kept, governing nothing, since licences and fines may still name it.

**Exit criterion met:** a claim on a frontier world holds a deposit and lapses unfounded at a deadline, a rival may then
claim it, a company may give up its claim, and a colony that goes too long without its needs fails in a state that is
saved, logged and shown; each through replay and a save and load mid-way.

**Left out:** the starter company's 25,000 credits are short of the deposit, as they are of a colony's goods.

## Addendum (2026-12-22)

- **A port-less colony's grace** (the user's decision, [D-189](../../../decision-ledger.md#d-189)): a founded colony
  on a generated world with no port counts short days once `colony.portGraceDays` (21, a best guess) of its founded
  days have passed (`Colony::portlessDays`, saved), so a company cannot hold a world by never building its port; it
  fails at `portGraceDays + failDays` days if unfed. The console's `concession state` names the grace; the client's
  frontier screen only shows the count, which needs no new text.
