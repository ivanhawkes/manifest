# Review: procurement

Reviewed at `40a81d22`, 2026-12-20, by Astra 6.3 at medium effort.

The suite covers partial payments, defaults and recovery well. The first change should be to run
projects in the promised entity order so that storage layout cannot decide when work starts.

## Findings

### 2. [bug] [medium] Storage order decides whether a ready successor works on the same step

**Fixed 2026-12-20.**

- **Where:** `source/game/procurement/src/Procurement.cpp:240` (`Work`), `:269` (call to `Advance`)
  and `:1040` (`Enqueue`).
- **Now:** A cancelled project keeps its goods and its entity. Queue it behind another project with
  all its inputs already delivered. When the head finishes, it promotes the successor inside the
  EnTT traversal. If the view has yet to visit the successor, it consumes the goods and works a step.
  If the view has passed it, it waits. That breaks the entity order promised in
  `docs/governance.md:441` and the simulation rule against letting storage order decide an outcome.
- **Better:** Visit projects in `Jettison::Sim::InEntityOrder<World::Project, World::Stock>` order.
  Read the phase on each visit. Test a stocked successor on both sides of the head in entity order,
  checking its stock and work count on the exact step the head finishes.
- **Checked:** Traced the requeue path in `source/game/procurement/tests/ProcurementTests.cpp:1748`.
  The successor at `:1767` lacks its inputs, so it must wait in either order. The SDK provides the
  ordered traversal in `source/engine/sim/include/jettison/sim/Order.h:21`.
- **Effort:** Small, in project stepping and the queue test.

### 3. [bug] [medium] A standing policy can reject a bid whose bond it can afford

**Fixed 2026-12-20.**

- **Where:** `source/game/policy/src/Policy.cpp:1473` (`BidOnTender`),
  `source/game/procurement/src/Procurement.cpp:570,1412` and
  `source/game/procurement/src/Freight.cpp:70,654` (both copies of `BondOf` and rate conversion).
- **Now:** The policy rounds a floating-point product up. Both awards convert the rate to basis
  points first and round the integer calculation up. At 7% on 100 credits the policy budgets eight
  credits and the award takes seven. A company with exactly enough for supplies and the bond skips
  the bid.
- **Better:** Give procurement one bond calculation shared by policy and both awards. Use the awards'
  basis points and integer rounding throughout. Test the policy at the exact funding threshold and
  one credit below it, then check what the winner actually pays.
- **Checked:** Evaluated `100 * 0.07` in binary64 (7.000000000000001) and the equivalent 700 basis
  points (seven credits). The rate is valid under `source/game/content/src/Content.cpp:1356`.
  The shipped rate is 10% (`data/tuning/balance.yaml:576`). The example is an arithmetic check.
- **Effort:** Small, across procurement, policy and their tests.

### 4. [dry] [medium] Freight and tenders implement the same sealed auction twice

**Fixed 2026-12-20.**

- **Where:** In `source/game/procurement/src/Procurement.cpp` and `source/game/procurement/src/Freight.cpp`
  respectively, `Bids` at 710 and 368, `Withdraws` at 774 and 411, and `AwardAt` at 591 and 220.
- **Now:** Both manage the same `World::Bid` revisions, limits, acceptance order, tie-breaks and
  search for a funded winner. Freight then scans every bid again in `DropBids` at line 168.
  Tenders already retain the matching entities and remove them in ranked order. D-174 gives both
  auctions the same rules apart from influence.
- **Better:** Share private functions for checking and recording a bid, withdrawing it and selecting
  the winner. Pass the score into the ranking step, keep the actual total for the bond and payment,
  and remove the gathered bids in ranked order. Keep influence charges and issuer refunds with
  their respective callers.
- **Checked:** Compared both paths and searched both trees for `PastUnbonded` and `World::BidId`.
  The two award loops independently choose the same four award reasons.
- **Effort:** Medium, within procurement. Check replay across simultaneous awards and bid removal.

### 5. [tests] [medium] Award tests let company ID win ahead of acceptance order

**Fixed 2026-12-20.**

- **Where:** `source/game/procurement/tests/ProcurementTests.cpp:967,1187,2344` (equal bids)
  and `:1004` (equal order).
- **Now:** Company B bids before C and also sorts first by ID, including when influence ties their
  scores. The equal-order case checks ID alone. Freight gives the earlier bid to Company3 ahead
  of Company2, then cancels the post. Moving ID ahead of acceptance time would pass these cases.
- **Better:** Let the higher ID bid first and win a tie, once across steps and once within a step.
  Replace that bid at the same price after its rival and check that it now loses. Run the freight
  tie through award in a separate case so cancellation stays covered.
- **Checked:** Traced the sort keys at `source/game/procurement/src/Procurement.cpp:610` and
  `source/game/procurement/src/Freight.cpp:227` against the winners asserted by the suite.
- **Effort:** Small, in the existing hosted and shipping tests.

## Looked at and sound

The wrapped clang-debug build passed and CTest ran `^procurement$` with 24 jobs, passing in 19.30 s.
The previous lotting finding is fixed in `Procurement.h:185` and agrees with `Issue` at line 1253.
Partial deliveries pay the cumulative difference. Default returns the unpaid balance and splits the
bond on undelivered totes. The suite also checks replay across a pause and a deadline, influence
charged once on retry, and freight occupying the hold across a save and load.
