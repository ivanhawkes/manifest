---
title: 'Hull damage shown to the pilot'
description: 'A hard landing warned of, told and priced'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: null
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

**Must complete first:** L101, whose live key names change the same screen and string tables.

## Plan

- The estimate and the bill come from one function: `RepairBill` (`Travel.cpp`) made public, not a copy in the
  client.
- A remote client needs the contact and what its ship owes, so find what the snapshot and the session's messages
  carry already before adding to the protocol. Only the ship's own company is sent them.
- `World::Damage` becomes part of `World::Arrears` at the dock, so the repairs' share is not kept today. Show the
  one sum unless keeping the share is cheap; no saved state is added for a label alone.
- Contacts in quick succession, a bounce, make one message with their total, not a message each.
- Tests: `client_model`'s 6 m/s dive already bills 16,000 credits, so it checks the warning, the message and the sum
  owed; a landing under 2 m/s shows none of them; `client_screens` checks the texts fit in each language; and a
  remote client is shown what a local one is.
