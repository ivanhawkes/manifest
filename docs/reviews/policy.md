# Review: area 03, Manifest's `policy` module

Reviewed at `0b4034c`, 2026-12-12, by the local model (pi), whole module, read in full: `Policy.h` (164 lines),
`Policy.cpp` (2341), `PolicyTests.cpp` (1971), `CMakeLists.txt`, `docs/policies.md`, the ledger
entries it implements (D-097, D-100, D-101, D-107, D-129, D-135, D-140, D-147, D-148, D-155, D-157,
D-158) and the settled `docs/reviews/world.md` record whose policy finding is fixed and tested here.
The module is in good shape: the executor, the estimate, the tender choice, the seizure and the NPC
purchases all do what the feature document says, the tests pin the rounding, the pause, the fast-forward
parity and the refusals, and the suite passes. Two minor things are worth doing; nothing blocks.

## Findings

### F1 [minor] [confirmed] `Purchase` drops the `Act` result with no cast and no comment

- Where: `source/game/policy/src/Policy.cpp:2066` (`Purchase`)
- Code:
  ```cpp
  		rules.requests.Act(
  		    world, Actor{Command::ActorKind::Principal, principalId}, Company::kBuy, Company::kVersion,
  		    Company::Buy{cheapest->second, companyId, cheapest->first});
  ```
- Why: the coding standards ("Errors") allow no returned error dropped without a check or a comment
  saying why its failure cannot matter. Every other dropped result in this module is an explicit
  `(void)` (for example `Policy.cpp:1478`, `:1646`, `:1977`); this one is neither cast nor commented,
  so it reads as an oversight rather than a decision. The behaviour is right — a refused purchase
  retries at the next day's last step — so only the marker is missing.
- Verified: read `Policy.cpp:2058-2069`; `rg -n "rules.requests.Act" source/game/policy/src/Policy.cpp`
  shows the two other bare uses are both checked (`ProvisionTraders` throws, `:2188` and `:2210`).
**Fixed 2026-12-12** (`Purchase` casts the result to void with a comment that a refusal costs
nothing and is tried at the next day's last step, a6d7ae1).

### F2 [minor] [confirmed] `Priced`'s `lotTonnes` rule — the lot's mass is already counted when it is aboard — is written down nowhere

- Where: `source/game/policy/src/Policy.cpp:357-360` (`Priced`), callers at `:727-728` (`Overriding`),
  `:1288` (`ChooseDestination`) against `:1173` (`weigh`) and `:1622` (`Buy`)
- Code:
  ```cpp
  // The route's legs flown at the thrust, as EstimateRoute is.
  Route Priced(
      const entt::registry &registry, const World::Identities &identities,
      const Content::ContentSet &content, entt::entity ship, const World::Markets &markets,
      const std::vector<Leg> &legs, std::uint32_t thrustBps, double lotTonnes)
  ```
- Why: callers pass `lotTonnes` only for a lot not yet bought; where the lot is already cargo they pass
  `0.0`, because `Travel::TonnesAboard` (which `Priced` prices from, via `dry`) already counts every
  cargo tote — passing the tonnes there would double-count the lot's mass and overstate the fuel. The
  split is correct but nothing says so: the parameter's name invites the opposite "fix", and the
  standards' comment rule keeps a comment that names a hazard a reader would otherwise tidy away. The
  "Fuel burned with a lot aboard" test would catch a wrong edit, so this is a clarity gap, not a bug.
- Verified: read `Priced` (`Policy.cpp:357-500`), `Travel.h:305-312` (`TonnesAboard`: "its hull's mass,
  its tanks' and the fuel in them, its occupants and its cargo"), and the test at
  `PolicyTests.cpp:1043-1050`, which pins `EstimateRoute(..., 0.0)` with the lot aboard against
  `Travel::Burned` at `TonnesAboard`.
**Fixed 2026-12-12** (`Priced`'s comment says a lot aboard is counted by `Travel::TonnesAboard`, so
callers pass 0 for it, a6d7ae1).

## What I tried that held

- Seizure never meets an undocked ship: arrears arise only docked (berth fees, damage settled at
  docking) and `Travel::Started` pays them as the ship leaves (`Travel.cpp:512-530`, `:543-547`), so
  `Seize`'s `venueId` is never empty.
- `CancelRest` cannot cancel a player's order: job orders record `request == 0` and player sequences
  start at 1 (`Request.h:144-145`, `Requests.h:154`).
- The bid cap cannot leak: `World::Bid` entities exist only on open tenders — `AwardAt` and `Withdrawn`
  drop them (`Procurement.cpp:551`, `:876-878`) — so `BidOnTender`'s committed count stays true.
- The undeliverable-contract test is not vacuous: the suite's `Scenario()` helper zeroes
  `autopilot.biddingHours`, so the bid pause does not hide the delivery-window check.
- Determinism holds: entity-sorted iteration everywhere (`Run`, `Seize`, `Purchase`, `Retired`), the
  engine's `Random::FromKeys(step, entity)` for draws, ordered maps for keyed state, and
  `manifest_add_module` compiles the module with `-ffp-contract=off` (`cmake/ManifestModule.cmake:33`).
- `SellLimit`/`WalkLimit` rounding is pinned by a direct test over negative floors, tote counts and
  the worst fill split; the allowance is shared, never multiplied, and the cut-loss path is tested.
- `EstimateRoute` and `SellLimit` have no production caller, but L39 (policy scripts) plans bounded
  estimate and floor facts, so keeping them public is kept, not flagged.
- The `Go`/`LeaveLot` save break the world review found is fixed here and tested
  ("A policy whose departure opens its lot's last tote for the magazine chooses after the journey").
- The suite passes: `../jettison/scripts/heavy.sh ctest --test-dir build/clang-debug -j 4 -R '^policy$'
  --output-on-failure` — 1/1, 21.56 s, after an incremental build.

## Verdict

approve
