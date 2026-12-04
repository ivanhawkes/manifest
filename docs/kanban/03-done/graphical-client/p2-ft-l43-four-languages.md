---
title: 'Four languages'
description: 'English, French, German and Japanese'
date: '2026-11-27'
author: Ivan Hawkes
params:
    completionDate: '2026-11-27'
    due: null
    dependencies: null
    references: null
---

Four languages: the graphical client's string tables in English, French, German and Japanese, every
key in all four.

<!--more-->

**Done 2026-11-27**: `strings/fr`, `de` and `ja` hold every key of `strings/en/manifest.yaml`, and
French and Japanese tables of the engine's own text (its saves screen, number format and reasons),
which Jettison ships in English and German only; where a language orders words its own way, the key
holds the data expression (`Docked at {{ship.dockedAt}}`, `{{ship.dockedAt}}に停泊中`). The
`client_strings` suite fails naming the language and the key for a key missing or extra, a
placeholder or data expression that differs from English's, or a plural form the language's rule
lacks; `client_screens` loads every screen again in each language with no problem. The translations
are first drafts, for stress-testing the layout and for native translators to replace ([the
graphical client](../../../client.md#languages)). Japanese drew as empty boxes until the font below.
