---
title: 'Private-port bookings'
description: 'An owner''s access and priority policy'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies: null
    references: null
---

Private-port bookings and the owner's access and priority policy.

<!--more-->

Jettison's docks have berth queues and reservations; the admission, refusal and ranking a game
decides is Jettison's
[J35](../../../../../jettison/docs/kanban/03-done/simulation/p2-ft-j35-dock-control-a-game-decides.md),
provisioned before Manifest's policy. **Done when** an owner's changed terms apply only to later
requests, and accepted bookings are honoured.

## Must complete first

Settle the service windows and the failure terms.

**Plan:** [Planetary plan](../../../planetary-development-plan.md#l04),
[stations](../../../stations.md#private-port-bookings)

## Settled (the lead's, 2026-12-12)

The plan's selected points stand. Its open proposal, settled as written
([D-158](../../../decision-ledger.md#d-158)):

1. **The states:** Quote, Pending, Accepted, Visit, Closed, reserving admission, a price and a priority class,
   not a berth or a time. An accepted booking saves its company, ship, station, services, a fee cap, the
   priority class and its windows (arrival, queue wait, service).
2. **The money:** the cap is reserved on acceptance; only completed service is taken, the rest released at
   close. A stale quote returns the new terms.
3. **The outcomes:** a technical refusal, a missed arrival, a queue timeout and a station that cannot serve,
   the last refunded and a reported breach.
4. **The queue:** ties by accepted order, then stable ship identity.
5. **Automation:** reroutes, or reports a blocked job with its reason; it never waits for ever.
6. **The owner:** sets fees, priority and denial of rivals on a private station it operates; a public one keeps
   basic access ([D-048](../../../decision-ledger.md#d-048)); changed terms apply to later requests only
   ([D-041](../../../decision-ledger.md#d-041)).
7. **The windows:** best-guess balance numbers in `balance.yaml`. **Services:** docking, with connected life
   support in the berth fee where offered; the rest candidates. Storage collection terms out of scope, as no
   station offers storage.
8. **Admission:** every ordinary arrival, player or NPC, passes the game's; `Docks::Park` stays the trusted
   path for the initial world.

## Built (2026-12-12)

**Done:** an owner's changed terms apply only to later requests, and accepted bookings are honoured: their
admission, price and priority stand through a denial, a dearer premium and doubled fees. As settled, with these
choices of the build's ([stations: private-port bookings](../../../stations.md#private-port-bookings)):

- `World::Terms`, on a private venue's market once its owner sets them: a revision, the priority premium in
  basis points of the standard price, and the companies denied. None set is revision 0, the tuning's premium
  and no one denied. `Manifest.Travel.SetTerms`, from the operator's director, raises the revision; fees stay
  `SetFees`'.
- `World::Booking`, on the ship, one at a time, kept closed until the next: venue, company, state, outcome,
  class, life support included, the revision and step accepted, `arriveBy`, `queueSteps` and `queueBy`,
  service `hours` and `served`, `docked`, and the price: `docking` (with the premium), `perHour` (life
  support included), `cap` and `taken`. The cap is held on the booking itself, out of the company's
  account, rather than in an account entity of its own.
- `Manifest.Travel.Book{shipId, venueId, priority, revision, most}`: a revision other than the terms' is
  `StaleRevision` before anything else is judged by the new terms, and a price above `most` is too, as fees
  change without a revision. New results: `AlreadyBooked` and `NotBookable` (a public venue), worded in the
  four languages; `StaleRevision`'s wording made general. `Manifest.Travel.CancelBooking` closes `Cancelled`.
- Classes: standard and priority, the premium the owner's (`bookings.priorityBps`, 50%, until set; at most
  `maxPriorityBps`, 1,000%). The windows: `arrivalHours` 168, `queueHours` 6, `serviceHours` 24.
- Travel: a booked ship pays no docking fee as it leaves; asking for its pad in its window begins its visit,
  past it the booking closes `Missed`; docked, the booking takes its docking fee; queued past its window it
  gives its place up, closes `TimedOut` and the journey fails `QueueTimeout`; the docks' refusal or a lost
  place closes `Refused`. A denied company's `Travel` is `NotAuthorised`; one denied on its way fails
  `Denied`. New `World::Failure`s: `Denied`, `QueueTimeout`.
- The berth system: a visit's hours come from the booking at its price until served (`Served`); unconnected
  where it bought life support, it closes `Breached`, all it took refunded from the venue's account, and the
  hour is charged as posted. Each hour also closes an open booking past its arrival window (`Missed`) or
  whose ship has left (`Served`).
- Jettison's `Dock::Control`: `admit` refuses a denied company's ship with no booking
  (`reason.manifest.denied`); `rank` puts a booked ship on its visit first, by class, accepted step, then
  ship ID, others 0 and first come, first served.
- A standing job's venues are those that admit its company (`World::Admits`), so it routes round a denying
  port; a refused or timed-out journey blocks the job `JourneyFailed`, the journey's failure its reason.
- The snapshot carries `MarketView::terms` and `ShipView::booking`. Console: `terms`, `booking quote|book|cancel`
  (the quote priced from the snapshot); `observe` shows a booking and a venue's terms. The activity log adds
  `booking` and `booking-<outcome>` lines. The graphical client has no owner's or booking screen, so nothing
  was added there; that is [L15b](../../02-in-progress/graphical-client/p3-ft-l15b-the-owners-screens.md)'s.

Tested in `travel` (`BookingTests.cpp`: the terms' refusals; a booking honoured through a denial, a dearer
premium and doubled fees, its price taken by the hour and the rest returned; a stale quote; the owner's queue
serving priority, then accepted order and ship ID, then the unbooked; cancelled, missed, refused, timed out and
breached, each refunded; a ship denied on its way; a job routing round a denying port; a save before and after
acceptance, mid-visit and closed, with a retried `Book` paying once and a second refused `AlreadyBooked`; broken
bookings and terms refused on load), `content` (the tuning's bounds), `host` (the inventory), `command` and
`console`. The state hash pins in `company`, `fixture`, `fixture_alone`, `fixture_governance` and
`fixture_development` moved: with `Booking` and `Terms` unregistered, all five held their old pins, so the
moves are the save's two new empty storages, bytes alone.

Left open: storage collection terms, with consignment storage
([L16](../../01-to-do/economy/p3-ft-l16-consignment-storage.md)); services beyond docking; the client's screens
([L15b](../../02-in-progress/graphical-client/p3-ft-l15b-the-owners-screens.md)).
