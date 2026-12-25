---
title: 'The traders tool slows past day 19'
description: 'Bots estimate months of cruising again and again'
date: '2026-12-25'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

The bots' run, `manifest-traders`, all but stops in a debug build from about day 19 of the `stargates` world.

<!--more-->

Found by [L49](../../03-done/economy/p7-ft-l49-the-physical-chain.md)'s trial of a monopoly, which had to end there, and
seen on the code before it too: each ship estimates journeys of months at the lowest burn, over and over. That is what
was seen, not a profile's answer.

## What remains

1. Profile the tool past day 19 on a quiet machine, in debug and release, and find what is asked for again unchanged.
2. Ask it once: a trade's estimate kept while the reports, the burn and the ship it was made from have not changed, or a
   journey too long to be worth its time left out before it is priced.

**Done when** the debug tool keeps its pace of the first days past day 30, and the `policy` and `fixture` suites'
pinned hashes have not moved, or have for a reason written here.

## Why

A run of a month or more is how a monopoly, a policy script's earnings and the regions' health are judged
([the balance script](../../../../scripts/balance.sh)). Release runs of five days are not held up by it.
