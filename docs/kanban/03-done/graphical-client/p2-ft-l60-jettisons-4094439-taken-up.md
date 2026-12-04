---
title: 'Jettison''s 4094439 taken up'
description: 'The pin moved, no Manifest code changed'
date: '2026-11-28'
author: Ivan Hawkes
params:
    completionDate: '2026-11-28'
    due: null
    dependencies: null
    references: null
---

Jettison's `4094439` taken up.

<!--more-->

**Done 2026-11-28**: the pin moved from `9f800f5` with no Manifest code changed: J07's shape
offsets, compound shapes, collision layers and their picker and steering, and Jolt's debug renderer;
J33's fault injection under the durable writes; J14's UI reload, RmlUi's debugger and images off the
main thread; and `devenv.nix` with libpulse and libasound on the runtime library path, so a run
plays through PulseAudio rather than PipeWire's leaking JACK library. Every Debug suite passes
unchanged and no hash pin moved; `check-env-parity.sh` matches the pin.

**Must complete first:**
[J07](../../../../../jettison/docs/kanban/01-to-do/simulation/p2-ft-j07-physics-capacities-tuned.md),
[J14](../../../../../jettison/docs/kanban/03-done/ui-and-localisation/p2-ft-j14-a-documents-images-decoded-off-thread.md),
[J33](../../../../../jettison/docs/kanban/03-done/runtime-and-platform/p2-ft-j33-fault-injection-under-durable-writes.md)
