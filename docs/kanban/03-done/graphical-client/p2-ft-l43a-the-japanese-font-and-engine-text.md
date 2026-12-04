---
title: 'The Japanese font and engine text'
description: 'The engine''s text in French and Japanese'
date: '2026-11-27'
author: Ivan Hawkes
params:
    completionDate: '2026-11-27'
    due: null
    dependencies: null
    references: null
---

The Japanese table's font and the engine's own text in French and Japanese.

<!--more-->

**Done 2026-11-27**: the pin at Jettison `fc3525a`, which ships the saves screen's, the number
format's and the reasons' tables in all four languages, so Manifest's copies (`strings/fr` and `ja`
`saves.yaml`, `numbers.yaml`, `reasons.yaml`) are gone and `client_strings` also reads the engine's
assets alone; and Noto's published Noto Sans JP subset (`NotoSansJP-Regular.otf`, tag `Sans2.004`,
SIL OFL 1.1) fetched by URL and SHA-256 at configure time and staged as
`fonts/NotoSansJP-Regular.otf`, which the shell loads as a fallback face, its licence in the bundle.
`client_screens` loads the fonts as the shell does and counts a character no face has as a problem:
none in any language ([the graphical client](../../../client.md#languages)).

**Must complete first:**
[J15](../../../../../jettison/docs/kanban/01-to-do/ui-and-localisation/p3-ft-j15-right-to-left-scripts-steams-language.md)
