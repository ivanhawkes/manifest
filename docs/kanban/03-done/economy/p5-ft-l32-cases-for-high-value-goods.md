---
title: 'Cases for high-value goods'
description: 'A litre container for gold and gems'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-23'
    due: null
    dependencies: null
    references: null
---

Cases for high-value goods: a litre container beside the [tote](../../../glossary.md#tote) for gold,
the other precious metals, gems and jewellery.

<!--more-->

Each item names its container and is held, moved, ordered, quoted and laddered in it; a hold's
capacity counts both. **Done when** a case of gold is bought, carried and sold, and a tote good is
unchanged.

## Built (2026-12-23)

- An item's `container`, `Tote` unless it says `Case`: gold, silver, the platinum group, gems, diamonds and
  jewellery. A [case](../../../glossary.md#case) is a litre exactly, 125 to the tote. Every count of such a good is of
  cases; its price stays per unit.
- A hold, a market's consignment caps and the storage fee go by volume, in litres. One rule,
  `World::Identities::Room`, says what a hold has room for, in place of a sum in each of the commands and the policy.
- The scenarios' gold venues start with 2 cases each, in place of a tote or two; `stargates` makes that ten. The market screen says which goods
  come in cases, in all four languages.

## Decided (best guesses, for the user's review)

- **No secure hold:** a case travels in any hold, and raiders and the insurer treat it as any cargo.
- **Fine art stays in totes:** fifteen pieces to the cubic metre, none would fit a litre.
- **Brokers ladder cases as they do totes,** an eighth of the stock they quote around to a rung, at least one.
- **A day's storage** is a 125th of a tote's fee a case, up to the next whole credit for each listing or receipt.

**Exit criterion met:** `trade` buys a case of gold from one venue's broker for over a million credits and sells it at
another; `company` loads cases beside totes to the last litre, and saves and loads a hold with more cases than it has
totes. With gold put back in totes and its old stock, every pinned world hash held, so tote goods are unchanged. In
`manifest-traders` on `stargates`, where brokers have a billion credits, the rich company hauled gold two cases at a time
and made about a million credits on all its trade in twelve hours; no other could pay for a case, as
[D-104](../../../decision-ledger.md#d-104) means it. A run seeded with eight cases (forty there) had made it some thirteen
million in eleven hours, so the stock is two. The run is as fast as before.

On `trading` a broker starts with a million credits, less than a case costs, so it sells gold and never bids for it.
