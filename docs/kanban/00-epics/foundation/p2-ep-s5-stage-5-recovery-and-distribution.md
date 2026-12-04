---
title: 'Stage 5: recovery and distribution'
description: 'The journal, backups and the distribution'
date: '2026-11-24'
author: Ivan Hawkes
params:
    completionDate: '2026-11-25'
    due: null
    dependencies: null
    references: null
---

Stage 5: persistence, recovery and the distribution (2026-11-24 to 11-25).

<!--more-->

Task records as they were written at the time, newest first. Moved from `docs/history.md` on
2026-11-25; the [history index](../../../history.md) lists every record.

## Stage 5 cross-review — 2026-11-25

Codex reviewed `e1def0f..cdde5ab` and the stage's three engine provisions (`build/reviews/stage-5`).
Round 1's six findings: a clean stop's last replies were dropped, the engine's server closing every
connection at once as it was destroyed, so the stop now closes each session and polls until its
client has what it was sent, to two seconds (Jettison's `Server::Closing`); `ComponentNames` and
`ServiceNames` returned views a later registration could leave dangling (copies now); an actor's ID
was unbounded, so a batch of the most requests could outgrow what a start reads (256 bytes now, a
`static_assert` on the batch's bound and a check before it is written); a restore checked each file
as it copied it, and now checks every one first; a program writing only its tokens needed every XDG
variable or HOME (Jettison's `ResolvePath`, one directory at a time); and no test cut a snapshot's
write or its catalogue's off, which the `host` suite now does. Round 2 found each resolved and one
more: provisioning made a principal whose ID was past that bound, so it could never act, and now
refuses it as malformed. Round 3, aimed at what the first two had not examined, found F7 resolved
and
two more: making a default place's directories chmodded an existing parent named through `new/..`,
now normalised first; and one long `Advance` flushed and snapshotted once at its end, now at each
step due on the way, as the journal suite's long advance against short ones shows. Round 4, the last
the user allowed, found F9 resolved and F8 open where the world's and the backups' directories are
made, the normalising fix wrong across a symlink (F10), and D-111 and build-and-gates stale (F11).
All three were fixed after it: every directory is made a component at a time, each made private
through the path it was made by, and the documents say what is built. Round 5, which the user added,
found them resolved and three more: a world within its backups could be removed by the backup named
as its directory is, and backups led into the world by a symlink after a directory made on the way
passed the check; both are refused, the check made again once the backups' directory is. And a
directory made and then made private stayed open to everyone when its parent's flush between the two
failed, so Jettison's `CreateDirectoriesDurably` makes it 0700 from the start (pin `cefda11`).
Round 6 was stopped twice by OpenAI's filter before it wrote a review; its probes, kept in
`build/reviews/stage-5/round-6a-scratch`, found F12 to F14 refused as intended. A symlink planted in
a
world's directory leads its writes outside, but planting one needs the owner's access to that
private
directory already, so the user settled it as no threat and the review closed there.

## The engine's ImGui split, pin e9498c1 — 2026-11-24

The engine gap R06 named, provisioned in Jettison before R07: its `imgui` target is ImGui's core
and its FreeType rasteriser, and `imgui_backends` the GLFW and Vulkan backends, which `render`
alone links ([Jettison's
history](../../../../../jettison/docs/kanban/00-epics/foundation/p2-ep-j97-neutral-sdk-and-manifest-integration.md)).
Its `devtools_alone` test links `Devtools` alone and fails on a `libvulkan` or `libglfw` among its
`NEEDED` or mapped while it runs. Here, `manifest_tui` on pin `02c61a0` needed `libvulkan.so.1`;
on `e9498c1` it needs `libdl`, `libstdc++`, `libm`, `libgcc_s`, `libpthread` and `libc`, and ran
on a terminal with neither mapped. No Manifest code changed.

## Cards

- [x] [The save and compatibility contract](../../03-done/foundation/p2-ft-r01-the-save-and-compatibility-contract.md)
- [x] [Durable I/O and the world lock](../../03-done/foundation/p2-ft-r02-durable-i-o-and-the-world-lock.md)
- [x] [The step journals and the catalogue](../../03-done/foundation/p2-ft-r03-the-step-journals-and-the-catalogue.md)
- [x] [The journal's snapshots](../../03-done/foundation/p2-ft-r04-the-journals-snapshots.md)
- [x] [Shutdown, backups and restore](../../03-done/foundation/p2-ft-r05-shutdown-backups-and-restore.md)
- [x] [The runtime distribution contract](../../03-done/foundation/p2-ft-r06-the-runtime-distribution-contract.md)
- [x] [The distribution](../../03-done/foundation/p2-ft-r07-the-distribution.md)
- [x] [Reconnect and recovery](../../03-done/foundation/p2-ft-r08-reconnect-and-recovery.md)
- [x] [Stage 5 closed](../../03-done/foundation/p2-ft-r09-stage-5-closed.md)
