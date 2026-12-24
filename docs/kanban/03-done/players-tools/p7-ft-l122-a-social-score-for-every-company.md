---
title: 'A social score for every company'
description: 'Marks for conduct, seen by all, read by none'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: null
---

Every company, a player's or an NPC's, has a social score as in the episode of Black Mirror or China's system. What it
does marks it up or down, everyone it deals with sees it, and nothing in the world reads it yet.

<!--more-->

The user's, 2026-12-24: being caught smuggling can count against it, others see it when they deal with
you, and there are no penalties for a low score or bonuses for a high one, though those are likely later.

## Built (2026-12-24)

**Done:** the score, its marks and its drift are in the world, the save, the snapshot, the console and the client in four
languages, and nothing reads it.

- **One place** for the rules, `World::Judge` and `World::ScoreOf` (`manifest/world/Social.h`), called where each
  contract, loan or fine already ends. The drift is worked out in whole numbers as a score is read, so no system
  steps it and a world passed over agrees with one stepped.
- **The marks:** freight failed or delivered, a public tender's contract failed or fulfilled, a loan defaulted on or
  repaid, an override's fine, and smuggling caught, which customs (L120) makes.
- **Not farmed:** a good mark once a week a kind, for a deal of 1,000 credits or more, and none for a company's own
  freight or its own government's tenders. Two friends trading marks for ever hold at most 25 points a kind.
- **Seen** beside the name of every other company, by the client's one transform for names; the market's
  forwards, receipts, loans and auctions, and an open freight contract, named no company and now name the other side.
- **Numbers**, all best guesses: `social` in `data/tuning/balance.yaml`.

**Evidence:** `world` (marks, drift, rest, bounds, the save), `procurement`, `trade` and `travel` (each mark),
`policy` (four days of the trading world with the worst and best scores, the same hash once they are taken off),
`query`, `remote`, `console`, `client_model`, `client_screens` and `client_strings`. Five pinned
hashes moved for the new component alone: with it unregistered every old pin held.

**Open:** players rating one another after a deal, as in the episode, is not built. It would need a deal both sides
finished, a limit a pair, and an answer to spite and to friends. What a low or high score should cost or earn is the
user's to choose.

## The task

**Done when** the conduct the world already settles marks a company's score, the score drifts back, a player reads
their own marks and every other company's score wherever a screen names it, and a world of other scores steps the same.

**Plan:** [Companies: the social score](../../../companies.md#the-social-score),
[D-215](../../../decision-ledger.md#d-215)
