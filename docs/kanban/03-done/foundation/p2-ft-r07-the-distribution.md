---
title: 'The distribution'
description: 'Relocatable and read-only, outside Nix'
date: '2026-11-24'
author: Ivan Hawkes
params:
    completionDate: '2026-11-24'
    due: null
    dependencies: null
    references:
        - p2-ep-s5-stage-5-recovery-and-distribution
---

Build and test the relocatable read-only distribution outside both checkouts/development
environment; retain graphics-free consumer coverage.

<!--more-->

**Done 2026-11-24**,
[delivered](../../../history/stage-5-recovery-plan.md#the-distribution-r07-2026-11-24), on pin
`e9498c1` with no engine edit.

**Must complete first:** R06

## Record

[The distribution](../../../history/stage-5-recovery-plan.md#the-distribution-r07-2026-11-24), on
pin `e9498c1` with no engine edit, staged from `0ac13fe`. The release preset now links the four
binaries to run outside the toolchain, every build tree is laid out as the bundle with the
contract's defaults, and the tarball, staged from a clean checkout, ran from a read-only directory
under `env -i` on Lythir and in Ubuntu 24.04 and Debian 13 containers: a start, a validation, a
token, a server served, the TUI connected, a stop and a restore.

What it found. The clang wrapper's gcc does carry `libstdc++.a`, in its `lib/`, though
`clang++ -print-file-name` does not find it there; the wrapper's `-L` does. Nix's wrapper gives
every
executable a `RUNPATH` into the store, which no link option takes back, so `patchelf` removes it
after the link; `--dynamic-linker` sets the interpreter. The static `libstdc++` names the loader
among its `NEEDED` and asks for nothing above glibc 2.38, so the three symbols R06 found are all
there is to bind, and `--wrap` binds them for the static libraries' calls as well as Manifest's,
where a `.symver` in each source would not reach them. The TUI connects in a pseudo-terminal from
`script` fed a line at a time, which is how `bundle_smoke` runs it on every build tree. MikkTSpace
has
no licence file, only its header's comment. `--serve` without `--world` or `--tokens` no longer
fails
its parse, so `cli_serve_no_tokens` and `cli_serve_no_world` gave way to the default-place tests.
