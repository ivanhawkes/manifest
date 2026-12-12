# Review: area 01, Manifest's `company` module

Reviewed at `0b4034c71fe5ed31255460fe2490a2e167861a9d`, 2026-12-12, by the local model (pi), whole
module, no diff.
The module is in strong shape: the suite passes, the whole-credit arithmetic is overflow-safe,
determinism holds through entity and scenario order, and every command checks before it writes.
The one thing worth doing is naming the sender's-company lookup once instead of twice.

## Findings

### F1 [minor] [confirmed] The sender's company is looked up by the same seven-line scan in two commands

- Where: `source/game/company/src/Company.cpp:432` (`Claimed`) and `:643` (`Applied`)
- Code:

```cpp
	entt::entity company = entt::null;
	std::string companyId;
	for (const auto [entity, owned, identity] :
	     registry.view<const World::Company, const World::Identity>().each())
		if (owned.principalId == actor.id)
		{
			company = entity;
			companyId = identity.id;
		}
```

- Why: The module's rule "the sender's company is the one its principal owns" (D-122) is spelled
  out twice, identically, and both take the last match rather than stating the one-company-per-
  principal invariant they rely on. A small helper beside `Owned` (which already answers the ship
  case through `World::Owns`) would serve both commands and any future one ("Refused, writing
  nothing, for a sender with no company", per `Company.h:150` and `:163`), and would make the
  invariant explicit instead of incidental. The four-line `tierOf` lambda is duplicated the same
  way at `:177` (`Fits`) and `:1024` (`Upgraded`), but that one is too small to carry on its own.
- Verified: `rg -n "owned.principalId == actor.id" source/game/company/src/Company.cpp` returns
  435 and 646; read both functions in full; `rg -n "const auto tierOf"` returns 177 and 1024.
**Fixed 2026-12-12** (one `CompanyOf` helper beside `Claimed` serves it and `Applied`, stating that
a principal owns at most one company; `tierOf` left as is, 8bdb12e).

## What I tried that held

- The `company` suite builds and passes through `../jettison/scripts/heavy.sh` (21.84 s),
  including the pinned state hash `0x6ef0f32382d47802` and the save/replay round trips.
- UTF-8 name validation (`CodePoints`, `NameRefused`) refuses overlong forms, surrogates,
  cut-short sequences, C0/DEL/C1 and past-`kMaxNameCodePoints`, and the tests exercise each
  refusal with a registry check that nothing was issued.
- Whole-credit arithmetic is overflow-safe: `AtLevel`'s guard precedes `Math::MulDiv`, which
  multiplies in `__int128` and returns `optional` (read at the SDK pin); `Accrue`, `ShareOf`,
  `SaturatingAdd` and the `kMaxCredits - balance` caps hold in `Berth`, `Collect`, `Founded`,
  `Bought`, `Applied`.
- Determinism: `Breathe`, `Collect`, `Sweep` and `Berth` walk ships in entity order
  (`InEntityOrder`/`SortByEntity`), `Price` walks the scenario's venue order, `Applied` sorts
  treasuries by region ID, and `BreatheSkip`'s per-ship draws are order-independent; no
  unordered container decides an outcome.
- Every command checks before it writes; the tests confirm a refused command changes nothing,
  including IDs not spent (`Provisioned`'s `MalformedPayload` and `AlreadyProvisioned` paths).
- `Refuelled`'s `JETTISON_VERIFY`s cannot fire in ordinary play: the buyer gives zero for an
  untraded venue or item, and the pellet load's hold room is capped by the same `Hold` the
  `Moved` check uses.
- The save checks the documents promise are tested and pass: hold, systems (tier, order,
  duplicates, exclusive groups), fuel, life support, debts, fees and pricing, each refusing with
  the named reason and leaving state untouched.
- `docs/companies.md` and the header contracts match the code on the command order of refusals,
  the warehouse limit counting resting buy orders, `DefaultShipName`'s code-point cut,
  `PelletTotes`' fill-share rule and the booking-fee behaviour in `Berth` (D-158).
- `Claim`, `Apply`, `SetLicence`, `SetRefuel` and `Revoke` are covered by the integration and
  other module suites (`source/test/FixtureTests.cpp:1620–1818`, `TravelTests.cpp:163`,
  `PolicyTests.cpp:1911`), so the module suite's narrower scope is a deliberate split, not a gap.
- The settled records in `docs/reviews/world.md`, `trade.md` and `travel.md` whose findings
  touched `Company.cpp` (job reconciliation, holding keys, refuelled lot cutting) are marked
  fixed and were not re-reported.

## Verdict

approve
