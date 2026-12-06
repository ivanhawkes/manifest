---
title: 'Station tenders trimmed in the view'
description: 'A player''s view bounded as tenders grow'
date: '2026-12-06'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

A reminder from the user (2026-12-06): the stations' tenders must be trimmed, so they do not grow a
player's view without bound: those no one took, once a week old.

<!--more-->

## Decided (the user's, 2026-12-06)

- **Tenders accepted or in progress are never trimmed:** an awarded tender whose contract runs
  (`TenderState::Awarded`) stays, and so does one fulfilled or defaulted, the record of an award.
- **A tender no one has accepted is trimmed 7 days after it was published** (`Tender::published`):
  an open one, one closed unawarded (`Unawarded`, no bid or none bonded), or one its issuer
  cancelled (`Cancelled`).

As tuned today a bid window is at most 7 days (`procurement.maxBidDays`), and at its bid close an
open tender is awarded or closes unawarded, so no tender is open past 7 days: in practice the rule
trims the unawarded and cancelled ones, which now stay among the 16 closed kept a region. If a
longer bid window is ever allowed, an open tender trimmed at 7 days must have its reserved budget
released as a cancel does. Whether an open tender holding bids counts as accepted is to be settled
when this is planned.

## What remains

The rule above, as a world rule (in `Procurement::Prune` or beside it), with a balance setting for
the 7 days. Then, if the view still grows with the galaxy, bound the tenders it carries. Today `Query::Snapshot::tenders` holds every tender the
world has, open and kept closed, for every player. Closed ones are already pruned per region past
`procurement.keptClosed` (16, `data/tuning/balance.yaml`), which is why the trading scenario's view
levels off. The open ones, and the 16 closed per region, still grow with the number of regions and
stations, so a bigger galaxy makes a bigger view. Further ways, if the rule is not enough: only the
regions or venues the player knows in the view, or a cap on the tenders a view carries.

## Why

A view must fit `Remote::kMaxMessageBytes` (192 KiB) as it expands, or it is not sent. In the
trading scenario a new player's view grows with the stations' needs tenders from 89,771 bytes at
day 0 to 162,269 at day 30, 85% of the limit, and level to day 90 ([L01](../hosting-and-recovery/p1-ft-l01-hardening-capacity-and-a-soak.md),
measured with `manifest-views`, 2026-12-06). Compression and deltas make it cheap to send, but not
smaller once expanded, and the server keeps up to four of each session's views for deltas.

## What exists

Tenders, their pruning (`Procurement::Prune`, `source/game/procurement/src/Procurement.cpp`) and
the player's view (`Query::Observe`); `manifest-views` measures a view at any day of a world's life.

**Plan:** [Server](../../../server.md)
