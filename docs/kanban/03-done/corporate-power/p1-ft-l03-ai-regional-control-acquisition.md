---
title: 'AI regional-control acquisition'
description: 'A player buys an AI region''s decision rights'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-09'
    due: null
    dependencies: null
    references: null
---

AI regional-control acquisition: a player buys the public decision rights of an eligible AI region,
and AI portfolio policies do the same.

<!--more-->

Treasury funds stay public; companies, ships and stations stay with their owners. **Done when** a
purchase transfers only the rights, and player-governed regions are shown protected.

## Must complete first

Define the pricing and transfer rules.

**Plan:** [Planetary plan](../../../planetary-development-plan.md),
[governance](../../../governance.md)

## Proposal (2026-12-09), and what the user settled

**Settled (the user's, 2026-12-09):** the prices are a good starting point, the price goes to the region's treasury, and the
tender loophole is closed (points 1 to 3). The rest was put to them and not changed.

What is already selected is in the [planetary plan](../../../planetary-development-plan.md#l03).

1. **Price:** 5 credits for each person, for each rank the region has reached on average, less up to half as its
   people's happiness falls, so a region run down is cheap. At full happiness, in the `stargates` world:

   | Region | People | Rank | Price |
   | --- | --- | --- | --- |
   | A colony (Fells, Hvammr, Shoals) | 50,000 | 1 | 250,000 |
   | A mine (Deeps, Birka, Brokkr) | 30,000 | 4 | 600,000 |
   | Steppe, Reach, Skalholt | 100,000 | 3 | 1,500,000 |
   | A developed port (Coast, Vale) | 125,000 | 4 | 2,500,000 |

   A 15-ship run's companies average 440,000 credits at day 5 and 650,000 at day 15, the magnate's in it. Founding costs 200,000.
2. **Who is paid:** the region's treasury, as founding pays it.
3. **No looting.** A governor's tender may have any budget its treasury holds, so a buyer could pay 1.5 million for
   the Steppe, tender its 14.9 million treasury for a few totes of machinery, and bid for it through their own company.
   A governor's budget is held to twice what the AI issuer would offer for the same goods. This goes for founded
   homeworlds too, which can do it today.
4. **The handover** takes one step. Open tenders, awarded contracts, the development queue, the wage tax, the quota and the
   basic income carry on as they stand, and the new governor changes them by command. The development policy
   starts off, so nothing new is tendered until they say. The planet's gates come with the region whose main station serves
   them, as at founding.
5. **The offer:** the buyer names the region and the most they will pay. A price past that, a region no longer AI-run
   or too little money is a refusal, with nothing paid. The first of two buyers in a step wins.
6. **How many:** no cap. Each region after the first costs a quarter more than the last, so a portfolio gets dearer
   and a newcomer's first stays cheap.
7. **AI companies** may buy too, one region each at first, and only with three times its price in hand. They
   never buy a player's. A magnate away from the game loses nothing.
8. **The regions screen** shows the price of each AI-run region, with *Buy*.

Left for later: selling a region on, upkeep of a portfolio, and a region throwing its governor out.

## Built (2026-12-09)

**Done:** a purchase transfers only the rights, and a region a player governs is never for sale; the regions screen
shows each AI-run region's price with *Buy*. As settled, with these choices of the build's
([D-147](../../../decision-ledger.md#d-147), [buying a region](../../../governance.md#buying-a-region)):

- `Manifest.Company.Buy` names the region, the company and the most the buyer pays. The price is worked out when it
  runs, from `company.regionPrice` in `balance.yaml`; the client offers a percent over the shown price, since
  happiness moves it a little from step to step. A region no one governs is refused `NotForSale`: it is founded.
- The buyer's one polity governs every region they hold: the homeworld's, or a new one named for their company. A
  player who has bought cannot found afterwards (`AlreadyFounded`, one homeworld each).
- NPC companies are those whose principal is the world's own (`World::Principal`'s `npc`), in
  `manifest.purchases` of the `policy` module, after the seizure. The balance runs' bots are players, not NPCs, so
  they do not buy.
- A player's tender is held to `procurement.mostBudgetTimes` (2) what the AI issuer would offer; an item with no
  price at the venue cannot be tendered by a player.

Tested in `company` (the price, each refusal, a dearer second, a race), `policy` (an NPC's purchase),
`procurement` (a treasury emptied into a tender), `client_screens` (*Buy* on the regions screen) and `travel`
(the step's order). The open work left is in the [planetary plan](../../../planetary-development-plan.md#l03).
