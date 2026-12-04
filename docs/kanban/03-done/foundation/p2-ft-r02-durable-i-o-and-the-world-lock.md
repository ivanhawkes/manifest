---
title: 'Durable I/O and the world lock'
description: 'Directories made durably, one server'
date: '2026-11-24'
author: Ivan Hawkes
params:
    completionDate: '2026-11-24'
    due: null
    dependencies: null
    references:
        - p2-ep-s5-stage-5-recovery-and-distribution
---

Prove the required durable I/O, directory creation and world-lock contract; provision any missing
reusable primitive in Jettison and consume its committed pin.

<!--more-->

**Done 2026-11-24**, [the
contract](../../../history/stage-5-recovery-plan.md#durable-io-directories-and-the-world-lock-r02-2026-11-24).

**Must complete first:** R01

## Record

[The
contract](../../../history/stage-5-recovery-plan.md#durable-io-directories-and-the-world-lock-r02-2026-11-24),
on pin `02c61a0`. Jettison's `WriteFileDurably` flushed a file and its own directory but not the
directories it made on the way, and nothing held a directory to one process, so Jettison provisioned
`Core::CreateDirectoriesDurably` and `Core::FileLock` ([its
history](../../../../../jettison/docs/kanban/00-epics/foundation/p2-ep-j97-neutral-sdk-and-manifest-integration.md)).
Manifest's part is small: `Host::OpenWorldDirectory` makes a world's root durably and 0700 and holds
its lock, refusing a second opener by name (the `host` suite); and the token file, which was renamed
into place with no flush, goes through `WriteFileDurably`. No server opens a world yet: R03 gives
`--serve` the option with the first thing to write. Fault injection is R03's too, at its own seam.

The message longer than a packet, booked from Stage 4's review for this engine change, needed no
splitting of the engine's: a message is an ENet packet, which ENet splits into datagrams and
reassembles, and the 64 KiB was a limit a game sets. `Remote::kMaxMessageBytes` is 192 KiB on both
ends, three times the trading scenario's view. Jettison measured where that stops on loopback: an
unreliable message arrived every time at 256 KiB and never at 384 KiB, its fragments sent at once
into the receiver's 256 KiB socket buffer, so past that a view wants deltas. The `remote` suite
rests 24 bids on Ada's book in the trading scenario, her view 69,829 bytes, and it arrives; with the
limit left at the engine's default the server logs it as over the limit and the case fails.
