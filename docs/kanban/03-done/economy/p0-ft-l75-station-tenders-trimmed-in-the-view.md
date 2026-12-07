---
title: 'Station tenders trimmed in the view'
description: 'A player''s view bounded as tenders grow'
date: '2026-12-06'
author: Ivan Hawkes
params:
    completionDate: '2026-12-07'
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

## Built (2026-12-07)

**The first rule did not help.** Dropping the untaken tenders 7 days after publication left the trading
scenario's view as it was: 162,269 bytes at day 30. The AI issuer re-tenders each of a region's needs daily
with a one-day bid window, 42 a day over nine regions, so a region's 16 closed ones filled in about four
days and `keptClosed` dropped them first, the awards' records among them. The view held 186 tenders.

**Settled with the user (2026-12-07), in its place:**

- **A view carries no tenders but its player's own:** those their company bid on or was awarded, and
  those of a region they direct. The administrator's carries all.
- **A market's tenders are sent when the player looks at it.** The client names the venue (`Watch`) and the
  session's views then hold that venue's tenders, public as before. A part of the view rather than a reply
  of its own, so it stays fresh, goes as a delta and costs one view a second however often it is asked.
- **No screen of every tender for now;** one would go market by market.
- **An untaken tender is dropped a day after it closes** (`PruneUntaken`, `procurement.untakenDays`), which
  leaves `keptClosed`'s 16 mostly to the awards. A region with more than 16 closed still drops its oldest,
  an award's record included.

The graphical client's market screen lists the open tenders, in four languages, above the goods, and its
panel now scrolls: the goods already ran off the window. The console has `tenders <venue>`.

**Met:** a new player's view in the trading scenario is 89,796 bytes at day 0, 89,364 at day 7, 88,644 at
day 30 and 88,356 at day 90 (`manifest-views`), under half of `kMaxMessageBytes`. The `procurement`,
`remote`, `console`, `client_model` and `client_screens` suites cover it. Two world hash pins moved
(`fixture_governance`, `fixture_development`); with `untakenDays` too long to act, both old hashes return.

## Why

A view must fit `Remote::kMaxMessageBytes` (192 KiB) as it expands, or it is not sent. In the
trading scenario a new player's view grows with the stations' needs tenders from 89,771 bytes at
day 0 to 162,269 at day 30, 85% of the limit, and level to day 90 ([L01](../../01-to-do/hosting-and-recovery/p1-ft-l01-hardening-capacity-and-a-soak.md),
measured with `manifest-views`, 2026-12-06). Compression and deltas make it cheap to send, but not
smaller once expanded, and the server keeps up to four of each session's views for deltas.

## What exists

Tenders, their pruning (`Procurement::Prune`, `source/game/procurement/src/Procurement.cpp`) and
the player's view (`Query::Observe`); `manifest-views` measures a view at any day of a world's life.

**Plan:** [Server](../../../server.md)
