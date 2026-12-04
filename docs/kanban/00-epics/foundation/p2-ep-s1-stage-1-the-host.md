---
title: 'Stage 1: the host'
description: 'The host and the SDK import'
date: '2026-11-16'
author: Ivan Hawkes
params:
    completionDate: '2026-11-18'
    due: null
    dependencies: null
    references: null
---

Stage 1: the host and the SDK import (2026-11-16 to 11-18).

<!--more-->

Task records as they were written at the time, newest first. Moved from `docs/history.md` on
2026-11-25; the [history index](../../../history.md) lists every record.

## Completed prerequisites

[T1/T9](../../../history/planning-2026-11-15.md#t1t9-local-verification--2026-11-16) established the
model-library baseline and fixed the two tidy findings. Do not repeat them as open tasks.

## Status, 2026-11-18

Done: M01–M04, H01, H06 and H07 in Manifest ([session handoff](../../../session-handoff.md));
H02–H05, and the Jettison rows A01 and W01 ahead of their place in this order, in Jettison
([history](../../../../../jettison/docs/kanban/00-epics/foundation/p2-ep-j97-neutral-sdk-and-manifest-integration.md)).
**Stage 1 is closed** (H07): the SDK pin is `e53681e`, which answers the engine cross-review of
H02–H05, A01 and W01, and the acceptance matrix passed against its fetch with no sibling checkout.
C01 is done (2026-11-18): the [schema
contract](../../../history/stage-2-content-plan.md#schema-contract-c01-2026-11-18) names no Jettison
gap, and its open authoring decisions gate C04 and C05. C02 is done (2026-11-18): the definitions
load through the engine registry beside the legacy loaders, which they reproduce, and the content
manifest is defined; no Jettison gap. C03 is done (2026-11-18): the host, the console and the data
suite load one validated content set through the engine, and the legacy loaders and merged documents
are retired; no Jettison gap. C04 is done (2026-11-19): the user selected its authoring values
([D-059](../../../decision-ledger.md#d-059)); eight items, three hull definitions on Jettison's map
fields (pin `4d60ea0`) and T4's balance record are authored and validated. C05 is done (2026-11-19):
drinking water is authored ([D-060](../../../decision-ledger.md#d-060)), and the trading and
governance [scenarios](../../../history/stage-2-content-plan.md#scenario-and-frames) are validated,
starting access and the Bronze project's references included; no Jettison gap. C09 is done
(2026-11-19): the shared ship and station definitions ([D-062](../../../decision-ledger.md#d-062))
are authored as Jettison's own records and checked as the engine checks them, venues name a station
layout, and starting access asks the engine's fit rule, provisioned without a world in pin
`15e2561`. C06 is done (2026-11-19): `manifest-validate` takes the host's options
([D-070](../../../decision-ledger.md#d-070)), the package, ordered overlays named by their
`mod.yaml` and a required scenario, and loads what the host loads with no world, through the
engine's package rules provisioned in pin `30ea3f3`. C07 is done (2026-11-19): the build validates
the staged directory with each scenario, packs it, and validates the pack against the directory's
manifest to the byte; no Jettison gap. C08 is done (2026-11-19): **Stage 2 is closed**, its checks
each held by a gated test
([delivered](../../../history/stage-2-content-plan.md#delivered-c08-2026-11-19)); no Jettison gap.
Next: Codex's cross-review of the stage's commits, then A02.

- Jettison's G01, a generic rendered shell with the space gameplay moved to its sample, is done
  (2026-11-18,
  [history](../../../../../jettison/docs/kanban/00-epics/foundation/p2-ep-j97-neutral-sdk-and-manifest-integration.md)),
  with a game of no space run in its smoke test. It did not gate Stage 1; L15's graphical client
  stands on it.

A01 and W01 were built against these plans before C01 settled the planet, region and company
identities. C01 confirmed that a Jettison frame (`Sim::InFrame`, the star system) and a save's
details (`SaveInfo::details`) still fit, unchanged. M05 is done (2026-11-18, [session
handoff](../../03-done/foundation/p2-ft-m05-the-editor-examples.md)); its launches moved to CodeLLDB
under NixOS `nix-ld`, and the user confirmed them from the editor (2026-11-19).

## Cards

- [x] [The SDK import contract](../../03-done/foundation/p2-ft-h01-the-sdk-import-contract.md)
- [x] [Jettison's public host](../../03-done/foundation/p2-ft-h02-jettisons-public-host.md)
- [x] [Jettison's CPU-only build](../../03-done/foundation/p2-ft-h03-jettisons-cpu-only-build.md)
- [x] [An independent CPU consumer](../../03-done/foundation/p2-ft-h04-an-independent-cpu-consumer.md)
- [x] [The engine's sample extracted](../../03-done/foundation/p2-ft-h05-the-engines-sample-extracted.md)
- [x] [The host adapter and start-up check](../../03-done/foundation/p2-ft-h06-the-host-adapter-and-start-up-check.md)
- [x] [Stage 1 closed](../../03-done/foundation/p2-ft-h07-stage-1-closed.md)
- [x] [Strict tidy after the builds](../../03-done/foundation/p2-ft-m01-strict-tidy-after-the-builds.md)
- [x] [Feature-base CI and promotion](../../03-done/foundation/p2-ft-m02-feature-base-ci-and-promotion.md)
- [x] [A shared SDK environment](../../03-done/foundation/p2-ft-m03-a-shared-sdk-environment.md)
- [x] [The pin's environment parity](../../03-done/foundation/p2-ft-m04-the-pins-environment-parity.md)
- [x] [The editor examples](../../03-done/foundation/p2-ft-m05-the-editor-examples.md)
