---
title: 'Naming and renaming ships'
description: 'By their player, until an administrator'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: null
---

Players name their ships and rename them, a word filter over what they type; an administrator renames any, and the
name is then locked to all but administrators ([D-123](../../../decision-ledger.md#d-123)).

<!--more-->

## Built (2026-12-24)

- A ship is named as it is bought: `BuyShip`'s name, and a field over the Dry Dock's ships, filled with the name it would have
  otherwise ([naming a ship](../../../companies.md#naming-a-ship)).
- `Manifest.Company.RenameShip`, a player's, and `Manifest.Company.ModerateShipName`, an administrator's, which locks the
  name, saved with the ship. The company screen has *Rename* by each ship, or says that an administrator named it.
- The [word filter](../../../companies.md#the-word-filter), `filters/names.yaml` in four languages, asked as the server admits a
  command (`Requests::Screen`): of a ship bought or renamed, and of a company and its first ship as they are founded. A
  server edits it [by an overlay](../../../server.md#the-word-filter).
- The console's `ship rename` and `ship moderate`, and a name for `ship buy` ([console](../../../console.md)).

## Settled

The user's, 2026-12-24: "players can name their ships but are subject to filtering, and admins can rename them after, with the
name locked to all but admins from them onwards." It replaces the approval a rename was to need. How the filter reads a name, and
that an administrator's own names are not held to it, are [D-213](../../../decision-ledger.md#d-213), best guesses.

An administrator here is the host's console or a connection with an administrator's token. A player's account with the admin role
has the account commands alone, so it moderates no ship yet.

## Exit criterion

Met: a player names a ship as they buy it and renames it at once on every screen, a filtered name is refused, and one an
administrator has given stays theirs, saved, loaded and replayed (`company`, `content`, `command`, `query`, `console`,
`client_model`, `client_screens`).
