---
title: 'Names in each language'
description: 'Goods, venues and ships by their names'
date: '2026-12-05'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references:
        - p9-ft-l117-naming-and-renaming-ships
---

**Names.** Everything a screen shows by its name, in each language, rather than its ID.

<!--more-->

The screens show a ship by its name already, and the starting ship is named as its player founds
their company (L54). Naming a later ship and renaming one, once a line of this card, is a card of its own,
[L117](../../01-to-do/graphical-client/p9-ft-l117-naming-and-renaming-ships.md).

## Built (2026-12-24)

- [One lookup](../../../client.md#names), `NameOf`, which every document writes an ID through as `{{… | name}}`.
- `names.yaml` in each of the four languages: 377 names of goods, hulls, pad classes, systems, planets, gates,
  stations, ports, regions and organisations.
- The forms of the generated worlds' names, from the count and letter their IDs hold.
- The names players gave their companies, organisations and ships in the snapshot, `Query::Snapshot::names`.
- The lists in the order of the names, and a list to choose from for each field that took an ID typed.
- Text that breaks inside a word where it must, so no long name lies over the next column and Japanese paragraphs
  wrap; the travel screen's columns given room for their German headings.

## Decided

- [D-210](../../../decision-ledger.md#d-210): where a name comes from, and no name shortened to fit.
- An order is shown by its good and its venue, no longer by its number.
- No screen shows a region beside its planet, so its shorter name has no use yet.

**Exit criterion met:** `client_screens` fails when anything of a shipped scenario lacks a name in one of the four
languages, and when an ID is in the text of any screen in any of them; `query` and `remote` hold the given names. Looked
at on lavapipe at 1920 x 1080 and 2560 x 1440 in the four languages.
