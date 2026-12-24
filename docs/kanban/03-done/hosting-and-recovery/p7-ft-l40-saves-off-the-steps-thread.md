---
title: 'Saves off the step''s thread'
description: 'No flush, snapshot or backup holds a step'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: null
---

Saves off the step's thread: no flush, snapshot or backup holds a step or a frame.

<!--more-->

The files are written durably beside the loop, the catalogue published only once what it names is on
disk, and the serialising brought under a step's budget as the world grows. **Done when** a flush
and a snapshot no longer stall the server's loop, and recovery holds as it does today.

## Must complete first

Taken up before a world outgrows a step, or a frame is drawn beside one. A reusable writer is
Jettison's.

**Plan:** [Persistence](../../../persistence.md), [D-115](../../../decision-ledger.md#d-115)

## Record

**Done 2026-12-24.** Before, all of it ran on the server's loop, inside `Journal::Advance`: a flush made its
batch, then wrote and synced it and the catalogue (four syncs, each file's and its directory's); an hourly
snapshot did that, made the world's save, checksummed, wrote and synced it and the catalogue, removed what was no
longer needed, then wrote the backup's three files. About 11 ms and 60 ms (2026-11-25), 325 ms with 60 bots.

**Built:** `Storage::beside`, which `manifest --serve` sets, gives the journal a thread for everything from the
finished bytes on: files, catalogues, removals and backups, in the order one thread did them. `Journal::Head` and `Step` name what is on the disk. The status line's `flush` and `snapshot` are now
what the loop was held, and `write` how long the disk took. Without `beside` a journal is as it was, the same code
run at once, which a restore and the older tests use.

**Decided** ([D-211](../../../decision-ledger.md#d-211)):

- An answer never promised durability ([D-113](../../../decision-ledger.md#d-113)), so none is held back. What a crash loses grows by
  the steps run while a flush is written: milliseconds, and 60 steps at most, where the world waits for the disk.
- Two flushes and snapshots at most are handed over; the next waits. Nothing is dropped.
- After a failed write nothing more is written; the journal's next call throws it and the server exits 1.
- **No writer was written:** Jettison's `Jobs::IoWorker` already runs work in order on one thread, hands
  completions and exceptions back, and waits for what is queued. So there is nothing to move to the engine.

**Met:** the `host` suite finds a world written beside the steps the same to the byte, file by file and in order,
as one written on them, backups included; recovers a copy of the world as each of its writes leaves it, to the hash the
run had at that step; and holds the disk still, to see steps run on, then the world wait and lose nothing, fails it at
each write of a flush, and stops with work handed over. `cli_serve` kills, stops and restores the server as before,
and sees it exit on a journal it cannot write. No older test or pinned hash changed. The thread sanitiser found
one race, in the server and not in the `host` suite: the journal's thread serialised a catalogue as the loop
registered a type at its first save. It is now given bytes alone, and `host` and `cli_serve` joined the
sanitiser's preset.

**Left:** making the save itself, [L118](../../01-to-do/hosting-and-recovery/p8-ft-l118-a-snapshot-made-over-several-steps.md).
A client playing alone has no journal: the save its player asks for is made and written by Jettison's shell
(`Application::Save`) on the frame's thread, and moving that write is the engine's. Neither a power cut nor the time
saved on a quiet machine was tested.
