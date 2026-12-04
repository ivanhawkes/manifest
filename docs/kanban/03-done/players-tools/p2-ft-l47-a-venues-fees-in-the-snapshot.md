---
title: 'A venue''s fees in the snapshot'
description: 'Seen before they are paid'
date: '2026-11-28'
author: Ivan Hawkes
params:
    completionDate: '2026-11-28'
    due: null
    dependencies: null
    references: null
---

A venue's fees in the snapshot, so a client sees them before it pays.

<!--more-->

**Done 2026-11-28**: each `Query::MarketView` carries its venue's `World::Fees` as posted at the
snapshot's step, live or stale report alike; a docked ship's venue is among a player's reports,
since observation reports it at the end of the step it docks. A `Company::SetFees` change shows from
the next snapshot (`query`), the field crosses the network as the view's `fees` (`remote`), and
`observe` prints each venue's fees under its report (`console`). The trading scenario's view for a
new player, twelve markets at step 2, is 89,618 bytes, 7,431 of them fees, under half of
`kMaxMessageBytes` (192 KiB). Commit `b2eb02d`.
