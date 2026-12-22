---
title: 'Loans against stored goods'
description: 'At interest; the goods kept on default'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-23'
    due: null
    dependencies:
        - p3-ft-l16-consignment-storage
    references: null
---

Loans against stored goods, at interest, the goods kept by the lender on default.

<!--more-->

**Done when** a loan is repaid, and another defaults and its goods pass to the lender.

## Built (2026-12-23)

- **World.** `World::Loan` on its own entity, "Loan<n>" (`Kind::Loan`, issued): borrower, lender, receipt, principal,
  interest, days and due step; and `Warrant::loanId`, the loan a receipt is pledged for. A load refuses a loan broken,
  between companies the world does not hold, or whose receipt is not its borrower's and pledged for it, and a receipt
  pledged for no such loan.
- **Trade.** `Manifest.Trade.AskLoan`, `GrantLoan` and `EndLoan` (see
  [trading: loans against receipts](../../../trading.md#loans-against-receipts)). `manifest.economy` settles those due on
  each day's last step, after the storage fees, forward contracts and auctions. A pledged receipt is refused offered,
  collected or delivered (`Closed`). The activity log gets `loan`, `loan-repaid` and `loan-default`.
- **Seen and played.** `Query::Snapshot::loans`, over the protocol; the console's `loan ask|grant|end|list` and
  `observe`'s `loans:`; the market screen's form, *Borrow* on a receipt, and its list to *Lend*, *Withdraw* or *Repay*,
  each loan with its goods' value at the ask, in the four languages.

## Decided (best guesses, for the user's review: [D-194](../../../decision-ledger.md#d-194))

- **Lender:** any other company, as asked and whole. It judges the goods' worth: nothing limits the principal by it.
- **Interest:** the borrower names a yearly rate up to the usury limit (`charges.maxArrearsRateBps`, 35%); it is simple,
  fixed for all the days as it is asked and rounded down, 28 credits on 1,000 for 30 days.
- **Limits:** 1 to 30 days (`market.loanMostDays`), one loan a receipt.
- **Repayment:** when the borrower likes, and by itself on the due step from its account, so nobody who can pay loses
  goods for being away.
- **Default:** the receipt passes to the lender, who keeps any worth over the debt and bears any under it. A day's storage
  unpaid is a default too, or the goods would go to [auction](p4-ft-l24-auctions-of-seized-goods.md) from under the lender.

## Exit criterion

Met: a loan is repaid, and another defaults and its goods pass to the lender. In `trade`, Bea borrows from Ada against
three totes and repays with interest, credits conserved and the receipt free again; one due is taken from her account; a
credit short, or with its storage unpaid, the receipt is Ada's; each bound is refused; a save keeps one, repays it the
same, and refuses three broken ones. `console` and `client_screens` ask, lend and repay between two players, the screen
in every language; `remote` carries the view and `host` pins the inventory. Registering the component moved five pinned
world hashes (`fixture`, `fixture_alone`, `fixture_governance`, `fixture_development` and `company`'s save-and-replay
case), proved bytes alone: with the component unregistered every old pin held.

**Plan:** [Economy plan](../../../economy-and-development-plan.md#l22-loans-against-stored-goods)
