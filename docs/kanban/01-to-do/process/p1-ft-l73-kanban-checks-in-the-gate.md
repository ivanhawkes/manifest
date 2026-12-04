---
title: 'Kanban checks in the gate'
description: 'Card and link checks, with the pin move'
date: '2026-12-05'
author: Ivan Hawkes
params:
    completionDate: null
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

## Must complete first

Jettison's kanban commits pushed, as `scripts/check-env-parity.sh` fetches the pin from GitHub.

**Plan:** [build and gates](../../../build-and-gates.md), [the kanban](../../README.md#how-to-work-the-kanban).
