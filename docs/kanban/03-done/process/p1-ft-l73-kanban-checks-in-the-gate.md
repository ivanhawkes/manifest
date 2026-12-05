---
title: 'Kanban checks in the gate'
description: 'Card and link checks, with the pin move'
date: '2026-12-05'
author: Ivan Hawkes
params:
    completionDate: '2026-12-05'
    due: null
    dependencies: null
    references: null
---

The kanban's card check and the Markdown link check in Manifest's gate, with the pin moved to the
Jettison commit whose devenv has the packages `scripts/kanban.py` needs.

<!--more-->

The task: the pin moved to a Jettison commit at or after its `kanban-new` merge (2026-12-05), its
`devenv.nix`, `devenv.yaml` and `devenv.lock` copied as a pin move does, which adds pyyaml and
jsonschema to the shell's Python; then `scripts/ci.sh` runs, first and on every run as Jettison's
does, `lychee --offline --include-fragments` over every tracked `*.md`, `scripts/kanban.py check`
and `scripts/test_kanban.py`. **Done when** the gate fails on a card whose front matter breaks the
definition and on a broken link, and passes on the tree as it is.

## Record

Done 2026-12-05. The pin is Jettison `d9e70d9`, its kanban's second commit, with `devenv.nix`,
`devenv.yaml` and `devenv.lock` copied from it, which adds pyyaml and jsonschema to the shell's
Python; nothing else in the engine changed for Manifest since `57d2359`. `scripts/ci.sh` runs,
first and on every run, before the passed-gate cache is read, `lychee --offline
--include-fragments` over every tracked `*.md`, `scripts/kanban.py check` and
`scripts/test_kanban.py`; a failure stops the gate as "markdown links or kanban cards". The stage
is in [build and gates](../../../build-and-gates.md#the-gate).

Exit criterion as met: the stage passed on the tree (143 cards, 3,171 links), failed with this
card's title made 60 characters, and failed with a link to a file that does not exist, each restored
after. `scripts/check-env-parity.sh` matched Jettison `d9e70d9`, fetched from GitHub. The gate,
`--werror --asan --tidy` at 24 jobs, passed in about 21 minutes on Lythir against the new pin, built
cold: clang-debug, clang-notui, clang-release and clang-asan built and tested (61 suites in the last),
and tidy over 84 of 92 units, 8 unchanged since clean (`build/gate.log` in `manifest.lane-b`).
