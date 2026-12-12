# Review: area 02, the `procurement` module

Reviewed at `0b4034c`, 2026-12-12, by the local model (pi), whole module. A review of
`source/game/procurement` (include/, src/, tests/), its callers, and the documents it owns.

The module is in very good shape: the money paths conserve credits (every transfer is checked
before anything is written, and the tests assert the treasury to the credit), determinism is held
by byte-equality tests across stepping and passing, and every refusal order in the header matches
the code. One document misleads: the `kTenders` header comment contradicts the lotting the AI
issuer actually does for `lotCredits` projects, which `docs/governance.md` documents correctly.

## Findings

### F1 [minor] [confirmed] The `kTenders` header comment contradicts the lotting loop for `lotCredits` projects

- Where: `source/game/procurement/include/manifest/procurement/Procurement.h:171-173` (the
  `kTenders` comment); the code it misdescribes is
  `source/game/procurement/src/Procurement.cpp:1053` and `:1093` (`Issue`'s `tendered` lambda).
- Code:
  ```
  // project still needs, in the project's order, with no tender open for it, is tendered, the totes still
  // needed at the tender price (Trade::Pricer) times one and the project's priorityPremium
  ```
  against
  ```
  if (totes == 0 || (open && plan.lotCredits == 0))
      return false;
  ...
  for (const Content::ItemTotes &input : plan.inputs)
      while (tendered(input) && plan.lotCredits > 0) {}
  ```
- Why: for a project with `lotCredits` — every shipped rank project has `lotCredits: 45000`
  (`data/tuning/balance.yaml:414` ff) — the issuer tenders in lots of about `lotCredits` and
  issues further tenders for the same item while an open tender stands (`open` only stops it when
  `lotCredits == 0`), so several live tenders per item are published in one step and the totes are
  the lot's, not all that is still needed. The header says the opposite ("with no tender open for
  it", "the totes still needed"). `docs/governance.md:316` states the lotting correctly, so the
  module's own header — the contract a reader meets first — is the one untrue. The behaviour itself
  is tested ("An AI-run region develops its skills rank by rank" expects two one-tote tenders for
  one two-tote input); only the comment is wrong.
- Verified: read both files in full; `rg -n "with no tender open for it"` finds the header line
  172 and no other; `rg -n "open && plan.lotCredits == 0"` finds `Procurement.cpp:1053`; the
  procurement suite passes, including the two-tender case.
**Fixed 2026-12-12** (the `kTenders` comment now states the lotting of a project with `lotCredits`,
9622b3f).

## What I tried that held

- The suite passes: `ctest -R '^procurement$'` after an incremental build (28 s, 100%).
- clang-tidy on `src/Procurement.cpp` alone: no warnings in the module's code.
- `Prune` keeps the newest `keptClosed` closed tenders and drops the oldest: the tuple sorts
  ascending by `(closed, id, entity)` and `resize` discards the tail, so the destroyed set is the
  oldest — as documented and as the bounded-tenders test pins (`keptClosed: 16`, 17 closed keeps
  2..17).
- The award tie-break `(score, step, order, companyId, total, entity)` matches the document: one
  bid per company per tender (`BidId` is tender and company), so the total never decides, and
  "Equal totals accepted in one step and order go to the company of the lower ID" tests it.
- Influence: charged once at acceptance, never refunded, bounded by `kMaxCredits` against what the
  bid already holds, refused after every other check, and worth nothing at award in a region a
  player directs (`AiRun` false, corruption 0) — header order, D-157 and the three influence tests
  agree.
- The money paths conserve credits: `Delivers` computes `paid` and the closing bond and checks both
  against the supplier's room before writing anything; `Settle` splits the bond forfeit down and
  the rest up; `Close` returns the tender account's remainder; the tests assert the public account
  to the credit through award, delivery, default and abandon.
- `Issue`'s lot loop terminates: every iteration that returns true publishes a tender of at least
  one tote, `StillNeeded` drops by it, and `Check`'s `maxOpenTenders` bounds the rest.
- Refusal orders in `Publishes`, `Bids` and `Delivers` match the header enumerations line for line.
- The D-147 bound `budget - offered > (mostBudgetTimes - 1) * offered` is exactly `budget >
  mostBudgetTimes * offered`; the treasury-emptied-into-one-tote test pins it.
- `Work`/`WorkSkip` byte-equality across stepping and passing, and the save/load equivalence tests,
  all pass; the load checks (`Unplanned` here, `Broken` in world) reject the corrupted saves the
  tests throw at them.
- `kScoreVersion` has no code consumer, but its versioning is a settled L02/D-157 decision
  ("Versioned: the score's terms are `Procurement::kScoreVersion's"), so it is not reported.
- Callers: policy uses `kBid`/`kDeliver`, the console all nine commands, the app and fixtures
  `kQueue`/`kSetDevelopment`/`Steps`; nothing in the public surface is uncalled.

## Verdict

approve
