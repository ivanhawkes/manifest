---
title: 'Customs and contraband'
description: 'Bans, searches, fines and what smuggling pays'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references:
        - p7-ft-l122-a-social-score-for-every-company
---

A station searches ships that dock with contraband aboard: goods its government licenses, when the company has no
licence, or bans. Caught, a company loses the goods and pays a fine, and keeps its ship.

<!--more-->

The user's, 2026-12-24: the station checks when a ship docks, and the chance grows with the ship's size and the
contraband aboard, so a compact usually slips through; they take the goods and fine you, but you keep your ship;
contraband is what the local government licenses, when you do not have the licence, and each
government could also ban goods of its own.

## Built (2026-12-24)

**Done:** stations search ships that dock with contraband, governments ban goods, a good that is banned pays a smuggler,
and the console and the client say so in four languages.

- **The law** is one place, `World::LawsAt` (`manifest/world/Customs.h`), and the search another, `Travel::Search`
  (`manifest/travel/Customs.h`): the chance, the goods destroyed, the fine shared and owed, the mark.
- **What was open in the user's words.** "Local government" is the polity that runs the station and the governors of the
  regions it serves. Pulse units spare in a hold count, being licensed. What a government called for by tender does not.
  Goods taken are destroyed, so no one profits by a search. A carrier answers for its shipper's contraband.
- **Smuggling pays** because a ban stops the station's own making and selling while people still buy, at up to three
  times the going price. Furs at Andvari, whose government bans them, are bid for at 350 credits a unit
  against 109 without the ban, and cost about 47 at Kaupangr. The price falls as a load is sold, so a
  small one pays best.
- **AI governments' bans**, as data: the Delta Council's of furs and the Steppe Assembly's of wellness products, two
  goods of the optional kind that no need, recipe of an essential or ship depends on.
- **Told before:** beside each trip on the travel screen, and in the galaxy panel's journey.
- **Numbers**, all best guesses: `customs` in `data/tuning/balance.yaml`; the chances are in [travel](../../../travel.md#customs).

**Evidence:** `travel` (the chances, how often searches come, a smuggler caught, a fine owed, freight, licences,
tenders, bans made and lifted on the way, a save and a replay), `trade` (the price, the making stopped, orders and
stores left), `policy` (no policy carries any), `content`, `world`, `query`, `remote`, `console`, `client_model`,
`client_screens` and `client_strings`. The hashes that moved for the layout held with it unregistered; the AI
governments' bans then moved the trading world's two alone.

**Limits:** the market screen lists the bans of the governors a station serves, not of an operator that governs none of its
regions; no scenario has one that bans.

## The task

**Done when** a player directing a government bans a good and allows it again, a ship carrying contraband is
searched as it docks or waved through, a player is told the risk before setting out and what happened after, and
smuggling a banned good in a small ship pays.

**Plan:** [Travel: customs](../../../travel.md#customs), [D-214](../../../decision-ledger.md#d-214)
