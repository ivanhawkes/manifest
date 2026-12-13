---
title: 'Hull damage shown to the pilot'
description: 'A hard landing warned of, told and priced'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references:
        - p0-ft-l81-piloting-a-ship-by-hand
        - p0-ft-l94-helm-controls-for-a-gamepad-and-throttle
---

A pilot is warned as they come in too fast, told what a hard contact cost, and shown what the ship owes before
they undock.

<!--more-->

Asked for by the user on 2026-12-13, after flying the helm. A hard contact is billed already
([D-156](../../../decision-ledger.md#d-156), [travel: hard contacts](../../../travel.md#hard-contacts)), but no
screen says so: the bill is taken with the berth debt at the next `Travel` or `Undock`. The helm's closing speed
turns red past the clamp's 0.5 m/s, which says only that the clamps will not hold yet. The safe speed, the bill's
rate and the thrust stay as they are ([D-176](../../../decision-ledger.md#d-176)): this shows the risk, and changes
no rule.

**Done when**, in all four languages, in a local world and on a server:

1. **On the way in,** while the ship holds a berth and closes on it at `damage.safeSpeed` or more, the helm shows a
   warning, apart from the clamp's, with the repair a contact at that speed would cost.
2. **After a hard contact,** with a pad or anything else, a message gives the speed it closed at and its cost.
3. **While docked,** what the ship owes its venue is shown, with the part it owes for repairs where that is still
   known, before the player undocks or travels.

**Done 2026-12-13.** Built:

- **The warning** (`HelmReadout::hard`), through `Travel::RepairBill`, made public and the one home of the bill. It is for
  the speed along the berth's normal, which a contact with it is judged by, and shows from ten seconds before the berth's
  height is reached: holding a berth a kilometre off at 50 m/s is how a ship comes in, not a hard landing.
- **The message**, from `World::HardContact`: the last contact's step, speed and repairs, contacts within three seconds being
  one with their total. It is not state, as the engine's `Thrust` is not, so nothing is saved for it and no hash moves.
- **What is owed:** `Query::ShipView` carries the repairs held, the arrears where it is docked and the last contact, to the
  ship's own company alone. The sum owed is shown whole: the repairs' share is lost as they join the arrears, and keeping it
  would be saved state for a label.

The criterion is met by `travel` (a bounce told as one, a later contact as its own, the hash the same without it),
`client_model` (the 6 m/s dive warned of, told and owed for, a gentle landing none of them, the same warning from the world a
server's client predicts, the message on the player's own connection and not another's, and values no contact could have not
told) and `client_screens` (each text shown in four languages, the panel within 720 lines).

## What remains

The user's check in flight.
