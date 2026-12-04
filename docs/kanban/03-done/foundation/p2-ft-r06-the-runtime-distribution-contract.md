---
title: 'The runtime distribution contract'
description: 'Dependencies and writable places'
date: '2026-11-24'
author: Ivan Hawkes
params:
    completionDate: '2026-11-24'
    due: null
    dependencies: null
    references:
        - p2-ep-s5-stage-5-recovery-and-distribution
---

Select and document the supported runtime distribution contract, dependencies and writable-data
locations.

<!--more-->

**Done 2026-11-24**, [the
contract](../../../history/stage-5-recovery-plan.md#the-runtime-distribution-contract-r06-2026-11-24),
[D-114](../../../decision-ledger.md#d-114); one engine gap, ImGui's backends out of `Devtools`,
provisioned in Jettison and pinned at `e9498c1` (2026-11-24).

**Must complete first:** R05

## Record

[The runtime distribution
contract](../../../history/stage-5-recovery-plan.md#the-runtime-distribution-contract-r06-2026-11-24),
a planning task on pin `02c61a0` ([D-114](../../../decision-ledger.md#d-114)). It selects a
standalone tarball: the four binaries, the packed content and the licences, for x86-64 Linux with
glibc 2.39 or newer (Ubuntu 24.04, Debian 13) and nix-ld on NixOS. Content is found from the
executable, and the world, backups, tokens and the TUI's transcript go under the XDG directories for
`manifest`.

What it found. The release binaries' interpreter and `RUNPATH` name the devenv shell's store paths.
Built against nixpkgs' glibc they ask for 2.43, though only `remainder`, `sqrtf` and
`__inet_pton_chk` need more than 2.38, so R07 binds those three to older versions. A binary started
through a loader
named on its command line would see `/proc/self/exe` as the loader, which rules out a bundled
`ld.so`. The TUI links `libvulkan.so.1` through the engine's `imgui` target without ever drawing,
and it reads its content from a source path compiled into it and writes its transcript under
`./build`. The first is Jettison's to provision; the rest is R07's.
