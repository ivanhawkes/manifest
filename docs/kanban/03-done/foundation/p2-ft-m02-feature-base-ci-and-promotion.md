---
title: 'Feature-base CI and promotion'
description: 'T10: promotion to an exact commit'
date: '2026-11-18'
author: Ivan Hawkes
params:
    completionDate: '2026-11-18'
    due: null
    dependencies: null
    references:
        - p2-ep-s1-stage-1-the-host
---

Finish T10: inspect repository protections, implement exact-SHA promotion and CI triggers, verify
the final workflow and record evidence.

<!--more-->

**Must complete first:** M01

## Record

Repository rules, inspected with `gh api` before the change: `main` and `feature-base` have no
branch protection, the repository has no rulesets, and workflow tokens default to read. Before
M02 every push ran the full gate, so promoting `49a761b` ran it twice (runs 43802514814 and
43802711116). The workflow now runs on `feature-base` pushes, pull requests targeting
`feature-base` and manual dispatch ([D-053](../../../decision-ledger.md#d-053)).
`scripts/promote.sh` does the promotion.

`scripts/promote.sh --check`, run before this commit was pushed, with `origin/main` at `49a761b`:

| Commit | Case | Result |
| --- | --- | --- |
| `f671dd7` (`origin/feature-base`) | own push run 44186843328, success | can fast-forward, exit 0 |
| `3c11f01` | own push run 43853869237, cancelled | refused, exit 1 |
| `ca68066` (local, unpushed) | not on `origin/feature-base` | refused, exit 1 |
| `874df0d` (probe: parent `49a761b^`) | does not descend from `origin/main` | refused as divergence, exit 1 |

The local gate is M01's: `scripts/ci.sh` is unchanged.

CI, after `f99b444` was pushed to `feature-base` with `ca68066` and `5f0e1a2`:

- While run 44230423612 was in progress, `--check` refused `f99b444` (`in_progress`) and
  `ca68066`, which has no run of its own (`runs: none`).
- Run 44230423612 is a `push` run on `feature-base` at `f99b444`. It took 15 minutes and
  succeeded. Its `ci.log` (artifact `ci-log`, downloaded to `build/ci-44230423612/ci.log`) shows
  `clang-debug`, `clang-release` and `clang-asan` each configured, built and passing 11 of 11
  suites in that order, then a clean tidy, which prints only findings. This is also M01's CI
  evidence: `ca68066` is in the tested tree.
- `scripts/promote.sh` fast-forwarded `main` from `49a761b` to `f99b444`, run by the user. No
  run started for `main`: its newest is still 43802711116, at `49a761b`.
- A manual dispatch on `feature-base` started run 44232829065 (`workflow_dispatch`, `f99b444`),
  which was then cancelled.

Repository administration: the ruleset "main: fast-forward only" (27518688) blocks force pushes to
`main` and its deletion, with no bypass actors. T10 is closed.

Tested tree: `feature-base` at `5f0e1a2` plus this commit's `scripts/ci.sh` change, which moves the
tidy stage after the Release and ASan/UBSan stages ([D-052](../../../decision-ledger.md#d-052)).
Tidy keeps `--warnings-as-errors=*` and stays fatal under `set -euo pipefail`. The CI workflow calls
the same script, so it takes the same order. Ran on Lythir inside the development shell (Claude
Code's sandbox), with the host's 24 threads under D-051:

```sh
env CMAKE_BUILD_PARALLEL_LEVEL=24 CTEST_PARALLEL_LEVEL=24 MANIFEST_TIDY_JOBS=24 \
  ./scripts/ci.sh --werror --asan --tidy --log build/gate-m01.log
```

Controlled failure (`build/gate-m01-controlled-failure.log`): the same command, with a
redundant `std::string` initialisation added to `Decimal::ToString`. Formatting passed, then
`clang-debug`, `clang-release` and `clang-asan` each configured, built and passed all 11 suites.
Tidy then reported `readability-redundant-string-init` at `Decimal.cpp:44` and the gate exited 1.
The line was reverted. Passing gate (`build/gate-m01.log`): exit 0, formatting and tidy clean,
11 of 11 suites in each preset. The `sim` replay case passed in every preset at its pinned
values: generation `10355632731109243635`, 100 ticks `12410383246888723003`, raw prices
`15444164946577136117`. The SDK was the pinned fetch, `f850920`, with `JETTISON_SOURCE_DIR`
empty.

This is local evidence. CI on the pushed commit is not yet checked. T10 remains open for M02:
repository protections, exact-SHA promotion, triggers and their evidence.
