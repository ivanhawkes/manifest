---
title: 'The step journals and the catalogue'
description: 'Durable acceptance after the commit'
date: '2026-11-24'
author: Ivan Hawkes
params:
    completionDate: '2026-11-24'
    due: null
    dependencies: null
    references:
        - p2-ep-s5-stage-5-recovery-and-distribution
---

Implement ordered immutable step journals/catalogue and acknowledge durable acceptance only after
the tested commit boundary, including autonomous empty steps.

<!--more-->

**Done 2026-11-24**, [the
journal](../../../history/stage-5-recovery-plan.md#the-journal-and-its-snapshots-r03-r04-2026-11-24),
flushed after the fact every 30 s and not before each step, with no durable acknowledgement
([D-113](../../../decision-ledger.md#d-113)).

**Must complete first:** R02

## Record

[The journal as first built](../../../history/stage-5-recovery-plan.md#write-volume-and-wear), since
replaced (below), on pin
`02c61a0` with no engine edit: the engine's durable write, FNV-1a and binary archive were enough.
`Host::Journal` commits a run of steps, a batch file then the catalogue that names it, before the
server takes them; `Remote::Server` holds a queued receipt until the host acknowledges, so the
receipt is the durable one; `manifest --serve` takes `--world`, makes the world there or replays its
committed batches from the first step, and exits on a commit that fails. A world's `identity` file
is D-111's fields, the build named by git's tree hash of each checkout's build inputs, taken at
every build (`cmake/Revision.cmake`), and `Command::Requests` lists its commands.

What it found. One batch a step, as proposed, would have queued batches behind a slow disk; a run of
steps to a batch needs no queue, and `FastForward` already ran a wait's requests at the start of its
first step. The checksum a file needs is also the identity the chain needs. Measured on Lythir, a
commit is about 11 ms and an idle server makes 47 a second, 16 GB of 4 KiB blocks a day, which
nothing removes until R04; whether an idle server should commit a second's steps ahead instead is
left to the user. The replay from the first step was not R03's by the delivery order, and is here
because a journal nothing has read is not evidence: R04 starts it from a snapshot.
