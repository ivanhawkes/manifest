---
title: 'Saves off the step''s thread'
description: 'No flush, snapshot or backup holds a step'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: null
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
