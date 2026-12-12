# Review: area 05, Manifest's `client_model` module

Reviewed at `0b4034c`, 2026-12-12, by the local model (pi), whole module.

## Findings

### F1 [major] [confirmed] docs/client.md's Limitations says the ships near a server-flown ship are
not drawn, but the module draws them

- Where: docs/client.md:352; contradicted by docs/client.md:273,
  source/apps/client/HelmView.cpp:209 (`HelmView::TrackNearby`) and the test "A ship flown on a
  server shows the ships streamed near it, and not one that leaves 10 km"
  (tests/ClientModelTests.cpp:1188).
- Code:
  ```
  - The ships near a ship flown on a server are not drawn.
  ```
  against HelmView.cpp:209-212:
  ```cpp
	if (pPrediction != nullptr)
	{
		for (const Remote::ShipMotion &ship : pPrediction->Near())
			wanted.push_back({ship.shipId, ship.hull, entt::null, ship.transform});
	}
  ```
  and docs/client.md:273: "ships near it are not in it, so `HelmView` draws `Prediction::Near` as it
  draws a local world's, a box of each one's dock hull, placed (`Scene::PlacementComponent`) in the
  frame the predicted ship is in".
- Why: the review asks for documents that mislead someone about how the module works. Two statements
  in the same document contradict each other, and the code and its test side with the "Flying on a
  server" section, not the Limitations line. The history shows how it happened: `cfc0f94` ("a ship
  flown on a server shows the ships streamed near it") updated the feature section but left the
  Limitations line, and `d0bdc06` later edited that very line — dropping its berth half ("The
  predicted world holds no berth, so the docks' lift and clamp are the server's alone") while keeping
  the near-ships half, which was already untrue by then.
- Verified: `rg -n 'The ships near a ship flown on a server are not drawn' docs/client.md` (line 352);
  `git show cfc0f94 -- docs/client.md` and `git show d0bdc06 -- docs/client.md`; read
  HelmView.cpp:202-216 and the test at tests/ClientModelTests.cpp:1188-1227; the suite passes.
**Fixed 2026-12-12** (the untrue Limitations line is removed from `docs/client.md`, 503606b).

### F2 [minor] [confirmed] the basic-income comment sits above the constant it does not describe

- Where: source/apps/client/src/ClientModel.cpp:62-74 (the constants block).
- Code:
  ```cpp
  // What a press moves a region's basic income by, in credits for each thousand people a day, and the
  // most the screen goes to; the world refuses one past its tuning's.
  // The most a Buy offers past a region's price as shown: its people's happiness moves it a little from
  // one step to the next, and a credit more would refuse it (D-147).
  constexpr std::int64_t kPriceRoomPercent = 1;

  constexpr std::int64_t kIncomeStep = 50;

  // What a press moves a region's fine by, in basis points, and the most the screen goes to; the world
  // refuses one past its tuning's.
  constexpr int kFineStepBps = 10 * static_cast<int>(kBpsPerPercent);
  constexpr int kMostFineBps = 30'000;
  constexpr std::int64_t kMostIncome = 1'000'000;
  ```
- Why: the first comment describes `kIncomeStep` and `kMostIncome`, but it is stacked directly above
  `kPriceRoomPercent`, which has its own comment; a reader takes both as describing
  `kPriceRoomPercent`. `kMostIncome` — the "most the screen goes to" the comment names — is defined
  six lines below the fine constants, apart from its comment. Moving the income comment down to
  `kIncomeStep`/`kMostIncome` makes the block read correctly. This is a comment that mislabels, not a
  matter of taste.
- Verified: read ClientModel.cpp:55-76; `rg -n 'kPriceRoomPercent|kIncomeStep|kMostIncome'` confirms
  the lines above.
**Fixed 2026-12-12** (the income comment sits over `kIncomeStep` and `kMostIncome`, which now sit
together, 503606b).

## What I tried that held

- Every payload aggregate the model sends initialises in its struct's field order: `Trade::Place`,
  `Company::Provision/Move/Service/SetRefuel/Buy`, `Travel::Travel/Helm/Fly/Undock/SetFines/Forgive`,
  `Trade::SetBasicIncome`, `Policy::Set` (ApplyAutopilot's positional form included), and
  `Remote::AccountRequest` — each checked against its declaration.
- The constant arithmetic: `World::kFullThrustBps` is 10000, so `kBpsPerPercent` is 100; travel sends
  1..100 percent as 100..10000 bps and 1..30 tenths as 100..3000 milli-g, inside Travel's bounds;
  `kLeastTenths` computes to 1.
- The outbox contract the model relies on (`Remote::Client.h:146-217`): nothing sent before the first
  welcome, actions kept while reconnecting, `Welcome` resending kept requests under their own
  sequences, `Redials` only after a welcome and not on a refusal — matching D-125/D-126 and the
  reconnect test's "held once, paid once".
- The prediction's lead and pacing: `Estimated()` extrapolates from the last second of Flights, the
  lead is the mean of the last twenty completions capped at `kMostLeadSeconds` (19 steps),
  corrections compare within the predictor's window and join outside it; the two server tests pin
  the lead and the joins, and pass.
- `HelmView` reads `shell.World()` while the shell shows the predicted world, and
  `Application::World()` returns the shown world when one is shown (jettison Application.cpp:2792).
- `SetAutopilot` is not a test-only API: the bot at source/apps/manifest/bot.cpp:193 calls it.
- The pilot pacing test pins the send cadence (`CHECK(step % keepAlive == 0)`, two sends per two
  keepalives), so it would fail if the throttle were loosened; the streamed-near test drops a ship
  the server stops naming.
- The save section round-trips and refuses foreign bytes with `FormatError`, tested; `Restore` is
  checked against the model it came from.
- The `client_model` suite passes: `ctest -R '^client_model$'` (33 s), after an incremental build.

## Verdict

changes
