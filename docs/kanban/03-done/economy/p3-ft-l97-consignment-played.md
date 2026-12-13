---
title: 'Consignment played'
description: 'Consigning from the console and the client'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references: null
---

A player consigns goods ([L16](p3-ft-l16-consignment-storage.md)) from the console and the client, as they place any
other order.

<!--more-->

**Built.** The console's `trade consign`, and `, consigned` on such an order in `observe`; the market screen's
*Consign*, which lists every tote of a good held there at the best ask, with the day's fee stated above the goods; and
the company screen's orders, which name a consignment as one and withdraw it with *Cancel*. In the four languages.

**Met.** `client_model` consigns two totes at the ask, reads the order back as a consignment and withdraws it;
`client_screens` draws both screens in every language; `console` sends the verb and reads its refusal.

## What remains

The warehouse owner's own fee ([D-098](../../../decision-ledger.md#d-098)), and a price of the player's choosing on the
client's screen, which has none for any order.
