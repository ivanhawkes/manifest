---
title: 'The validation build graph'
description: 'Validator, staging and the pack checked'
date: '2026-11-19'
author: Ivan Hawkes
params:
    completionDate: '2026-11-19'
    due: null
    dependencies: null
    references:
        - p2-ep-s2-stage-2-validated-content
---

Verify directory/pack content-manifest identity and add the validation build graph: validator →
staged directory validation → pack → pack validation.

<!--more-->

**Done 2026-11-19**, [identity](../../../history/stage-2-content-plan.md#content-identity).

**Must complete first:** C06

## Record

As [content identity](../../../history/stage-2-content-plan.md#content-identity) records:
`manifest_validate_mod`,
`manifest_pack`, `manifest_validate_pack`, each scenario validated on the directory and on the pack,
the manifests compared to the byte. Scenario `trading` with `starterHull: HullNope` failed the build
at `manifest_validate_mod` and left no pack (checked by hand, restored). The `validate_*` tests add
a `--manifest` with no path (usage, 2) and an unwritable one (1, naming it). No Jettison gap.
