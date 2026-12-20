# Review: client_model

Reviewed at `40a81d22`, 2026-12-21, by Astra 6.3 at medium effort.

The module was reviewed in two parts and joined here: the model, then the app around it. First come the two
high ones: auto-dock gives up the helm even when the approach fails (3), and taking back the helm can
restore full thrust (10).

## Findings

### 3. [bug] [high] Auto-dock gives up the helm even when the approach fails

**Fixed 2026-12-20.**

- **Where:** `source/apps/client/src/ClientModel.cpp:1696` (`AutoDock`), :1717 (`TakeBack`),
  :772 (`MakeReadout`) and :1545–1557 (`Admit`).
- **Now:** A queued journey immediately prompts a second command to leave the helm. Its sequence
  replaces the journey's. If the company cannot pay the docking fee, travel fails but leaving succeeds.
  The pilot loses control, sees success and stays in auto-dock with no approach under way.
  Taking back also clears the flag before the world agrees, even during cruise when it refuses.
- **Better:** Track the handover until each command completes. Keep piloting on a failed journey.
  On success, release a helm still held for the approach. Allow for navigation to have taken over
  already under D-155. Keep the take-back option until control returns or the ship docks.
- **Checked:** Traced `Started`, clearing and `Helmed` in `source/game/travel/src/Travel.cpp:930`,
  :1309 and :1774–1782. `source/apps/client/ClientGame.cpp:813` skips pilot input during auto-dock.
  Extend `source/apps/client/tests/ClientModelTests.cpp:1283` with an unaffordable return after lift.
- **Effort:** Medium. Both local outcomes and server replies need to drive the handover.

### 4. [bug] [medium] Taking over an undocked ship can leave the pilot without a reference station

**Fixed 2026-12-20.**

- **Where:** `source/apps/client/src/ClientModel.cpp:785` (`MakeReadout`), :1472 (`Follow`),
  :1749 (`Pilot`) and :1802 (`StationEntity`).
- **Now:** A watching session has no prediction, so it returns before remembering where the ship
  docked. If it takes over after undocking and before an approach, neither snapshot field sets
  the reference. The prediction has a station but the model looks up an empty ID, sends controls
  without a reference and hides both landing actions.
- **Better:** Initialise the remote reference from the station frame when joining a prediction.
  Keep it in step with frame changes and use the predicted station for the readout.
- **Checked:** `source/apps/client/src/Prediction.cpp:68` opens the station from the flight frame.
  `mods/manifest/ui/manifest/helm.rml:52` gates both buttons. Repeat the handover at
  `source/apps/client/tests/ClientModelTests.cpp:1785` after lift and check the reference and station.
- **Effort:** Small. Model and the two-session test.

### 5. [bug] [medium] Loading a save carries unsent edits into the restored world

**Fixed 2026-12-20.**

- **Where:** `source/apps/client/src/ClientModel.cpp:707` (`Restore`), :867 and :1031 (`MakeScreen`),
  `source/apps/client/ClientGame.cpp:1365` (`Loaded`).
- **Now:** Loading reuses the model. Restore clears the pending answer but keeps drafts keyed by
  world-local IDs. Edit a ship's policy, then load an earlier save with the same ship. The unsent
  policy still covers the saved one and can be applied. A tender can likewise inherit influence
  to spend. The old auto-dock flag and station can also survive a load in flight.
- **Better:** Recreate the local model on load before restoring the saved fields. Recover an airborne
  ship's reference from the loaded world. Compare a reused session with a fresh load after editing.
- **Checked:** `docs/client.md:318` promises a rebuilt model. The test at
  `source/apps/client/tests/ClientModelTests.cpp:212` restores into a fresh model only.
- **Effort:** Medium. Load path, flight reference and save tests.

### 6. [bug] [medium] Apply can report success while an earlier setting was refused

**Fixed 2026-12-20.**

- **Where:** `source/apps/client/src/ClientModel.cpp:1976` (`ApplyRegion`) and :2108 (`ApplyVenue`).
- **Now:** Each press tracks only the last command. Set the minimum wage to 205% and raise a valid
  wage tax. The wage fails, the tax succeeds and the screen reports success while the draft still
  shows 205%. A successful change of terms can likewise hide a refused fee change.
- **Better:** Retain each admission and completion for the press. Report the first refusal after
  all answers arrive and keep only unapplied edits. Test mixed outcomes locally and over a server.
- **Checked:** `AdjustWage` at :2043 permits 205%. `data/tuning/balance.yaml:40` caps it at 200%.
  `source/game/trade/src/Trade.cpp:2595` returns `RateTooHigh`.
  `source/apps/client/ClientGame.cpp:1062` displays only `LastResult`.
- **Effort:** Medium. Share the result tracking between both actions.

### 7. [bug] [medium] The company screen counts contracted freight as free hold space

**Fixed 2026-12-20.**

- **Where:** `source/apps/client/src/ClientModel.cpp:184` (`MakeShip`),
  `mods/manifest/ui/manifest/company.rml:35` (occupied totes).
- **Now:** The numerator sums only the carrier's cargo lots. A ship full of someone else's freight
  can show an empty hold and then refuse a load with `CapacityExceeded`.
- **Better:** Include outstanding totes on awarded contracts assigned to that ship in occupancy.
  Keep them separate from goods the carrier may unload or sell, as D-174 requires.
- **Checked:** Compared `source/game/query/src/Query.cpp:63` and :281 with
  `source/game/world/src/State.cpp:858` (`Chartered`) and `source/game/company/src/Company.cpp:791`.
  At `source/apps/client/tests/ClientModelTests.cpp:2455`, check occupancy rises by two and falls
  again on delivery while the carrier's own furs stay unchanged.
- **Effort:** Small. The snapshot already holds the carrier's contracts.

### 8. [speed] [medium] Every refresh copies the entire screen for a result nobody uses

**Fixed 2026-12-20.**

- **Where:** `source/apps/client/src/ClientModel.cpp:761` (`Refresh`),
  `source/apps/client/include/manifest/client/ClientModel.h:678`.
- **Now:** Each frame copies every row and nested vector before rebuilding and comparing the screen.
  The client discards the result and copies and compares the screen again after adding its status.
  The first comparison even misses account changes already applied at :736.
- **Better:** Return void and remove the first copy and comparison. Leave change detection with
  the presentation code that has the final text.
- **Checked:** `rg 'Refresh\(\)' source` found no consumer of this return value. See
  `source/apps/client/ClientGame.cpp:745`, :1047 and :1071 and `source/apps/manifest/bot.cpp:204`.
  No planned caller found in either open queue. Frame time was not measured.
- **Effort:** Small. Declaration and definition only.

### 9. [tests] [medium] Freight and expedition checks retain row references across rebuilds

**Fixed 2026-12-20.**

- **Where:** `source/apps/client/tests/ClientModelTests.cpp:2226` (`row`), :2377 (`mine`) and :2389
  (`seen`).
- **Now:** The tests bind references to vector elements, then call Refresh directly or through
  Answer. `MakeScreen` clears both vectors, invalidating the references. Later checks through
  :2270 and :2475 depend on storage reuse and the same contract staying first.
- **Better:** Save the IDs by value and look up the current row by ID after each refresh. Require
  that the row still exists before reading it.
- **Checked:** Traced the clears at `source/apps/client/src/ClientModel.cpp:828` and :843.
  The passing single-row cases never force a change in capacity or order.
- **Effort:** Small. Two tests only.

### 10. [bug] [high] Taking back the helm can restore full thrust without a pilot input

**Fixed 2026-12-20.**

- **Where:** `source/apps/client/ClientGame.cpp:338–339` (panel events), :786–792 (`UpdateHelm`)
  and :813–832 (`PollInput`).
- **Now:** Ramp to full ahead, release the trigger, click Auto-dock and take back before landing.
  The shortcut clears the throttle but the button skips that step. The panel stays held throughout,
  so the context change never clears it either. The first manual controls ask for full ahead again,
  even with both hands off the controls on final approach.
- **Better:** Clear the held throttle and detent on entry to auto-dock for both input paths. Keep
  the current setting on a refused handover. Test both paths through take-back with a released trigger.
- **Checked:** Traced a successful local handover through `source/apps/client/src/ClientModel.cpp:808–810`
  and :1711–1722. `source/apps/client/src/PilotInput.cpp:181–185` returns the old setting at rest.
  The handover test at `source/apps/client/tests/ClientModelTests.cpp:1318` bypasses pilot input.
- **Effort:** Small. Client input and a screen test.

### 11. [bug] [medium] Play here alone can leave the player connected to a server

**Fixed 2026-12-20.**

- **Where:** `mods/manifest/ui/manifest/servers.rml:34` (Play here alone),
  `source/apps/client/ClientGame.cpp:633–686` (`Pick`, `TakePicked`) and :1190 (`Show`).
- **Now:** Press Connect and then Play here alone while waiting for the welcome. The start screen
  opens but the pending connection still owns the model. A late welcome starts server play on the
  same screen. A refusal puts the explanation on the picker the player just left.
- **Better:** Give local play its own action that cancels the pending connection, drops the remote
  model and attaches the local world before showing Start. Test a delayed welcome and a refusal.
- **Checked:** Traced `Attach` at :704–730 and the unconditional local button. The picker test at
  `source/apps/client/tests/ScreensTests.cpp:1348` chooses local play only with no connection.
- **Effort:** Small. Picker event, connection teardown and screen test.

### 12. [bug] [medium] A prediction join puts the ship and its berth at different times

**Not a fault, checked 2026-12-21.** `SimWorld::StartAt` has physics put every body on rails at the new step
(`PhysicsWorld::StartAt`), so the station and its berths are there as the ship is. The prediction test in
`client_model` now checks a clamped ship's berth distance right after each join.

- **Where:** `source/apps/client/src/Prediction.cpp:70` (construction), :226 (`Write`) and :284 (`Join`).
- **Now:** The station and its berths start at time zero. Joining a later flight moves the clock and
  ship but leaves the station and berths where they were until physics steps. Even a clamped ship
  can show a large berth distance on joining a running server. A jump after falling behind repeats it.
- **Better:** Place the station and its berths at the joined step using the fleet's rail calculations
  before publishing the world. Check a docked ship's distance and clamp readings immediately after
  a first join well into an orbit and after a second jump, without stepping in between.
- **Checked:** At the SDK pin, `source/engine/dock/src/Docks.cpp:305–324` places both at creation,
  :1068–1091 clamps only the vehicle and `source/engine/sim/include/jettison/sim/SimWorld.h:413`
  restores only the clock. `source/apps/client/src/HelmReadout.cpp:226–243` reads the old berth.
  `source/apps/client/tests/ClientModelTests.cpp:1757–1764` checks the clock and join count.
- **Effort:** Medium. Prediction, rail placement and server flight tests.

### 13. [bug] [medium] A freight post can commit only the first digit of the displayed fee

**Fixed 2026-12-20.**

- **Where:** `source/apps/client/ClientGame.cpp:530–544` (`postFreight`),
  `mods/manifest/ui/manifest/freight.rml:48` and :73.
- **Now:** The table shows 3,000 credits. Type that same amount into the fee box and the unchecked
  conversion stops at the comma. With the other fields valid, the world takes three credits and
  advertises that as the maximum. Totes and both deadlines use the same conversion.
- **Better:** Parse whole fields with Jettison's `Core::ParseNumber` and show a field error before
  sending if any fails. Use the same whole-text rule in `Number` at :191. Test typing a grouped
  fee and a plain fee through the form, checking both the contract and the balance.
- **Checked:** `source/game/procurement/src/Freight.cpp:296–337` accepts a positive fee and debits it.
  `source/apps/client/tests/ScreensTests.cpp:667` checks the grouped display, but :686–693 posts
  the valid example directly through the model. The SDK helper checks the end at
  `source/engine/core/include/jettison/core/Text.h:30–32`.
- **Effort:** Small. Form validation, translated feedback and screen tests.

### 14. [bug] [medium] Deny can add the company typed at a different station

**Fixed 2026-12-20.**

- **Where:** `mods/manifest/ui/manifest/stations.rml:81–82` (venue fields),
  `source/apps/client/ClientGame.cpp:454–456` (`denyId`, `deny`).
- **Now:** Each private venue has a separate box but all write one company ID. Type A at one venue,
  then B at another and press Deny beside A. The first venue's draft now denies B. Apply can put
  that restriction into force.
- **Better:** Key the typed ID by venue and pass the venue ID on change. Exercise two private venues,
  edit both before pressing either button and check each resulting list.
- **Checked:** `source/apps/client/src/ClientModel.cpp:2096–2105` inserts the supplied company into
  the selected venue's draft. Only the click carries the venue ID.
- **Effort:** Small. Stations document, event bindings and screen test.

### 15. [bug] [medium] Changing language leaves invisible form values ready to submit

**Fixed 2026-12-20.**

- **Where:** `source/apps/client/ClientGame.cpp:311–315` (founding), :397–411 (accounts),
  :519–544 (freight) and :588–605 (server picker).
- **Now:** Changing language replaces the documents. The new boxes show their defaults or are empty,
  but the event handlers still submit the previous text. A player who changes language after typing
  a ship name can found with a different name from the one shown. D-123 makes that name a one-off choice.
- **Better:** Bind each form to a draft that also supplies its displayed values. Clear sensitive fields
  and their drafts together on replacement. Type names, switch language, submit and compare the names
  in the snapshot with the visible fields.
- **Checked:** The pinned SDK's `source/engine/ui/src/UiSystem.cpp:329–357` loads fresh documents and
  :72–79 preserves visibility alone. `mods/manifest/ui/manifest/start.rml:14–19` supplies literal defaults.
- **Effort:** Medium. Form state across the client documents and language tests.

### 16. [tests] [medium] The HUD test switches settings through a hidden screen

**Fixed 2026-12-20.**

- **Where:** `source/apps/client/tests/ScreensTests.cpp:1202–1209` and
  `source/apps/client/ClientGame.cpp:1333–1339` (`Press`).
- **Now:** The test hides Controls, then successfully presses its HUD button again. Press searches
  the remembered document even when hidden. Scripted checks can therefore pass with a button the
  player cannot reach, contrary to the command described in `docs/client.md:70–72`.
- **Better:** Require a shown document and a visible target, including its ancestors. Assert the
  hidden press fails, reopen Controls through the helm, change the setting and close it again.
- **Checked:** Traced `TurnScreen` at :1181 and the pinned SDK's
  `source/engine/ui/src/UiSystem.cpp:592–600`. Click checks only that the element exists.
  The current hidden press passed in `client_screens`.
- **Effort:** Small. Press and the HUD test, with a visibility check in the SDK if needed.

### 17. [docs] [medium] The picker guide sends local players to the wrong scenario

**Fixed 2026-12-20.**

- **Where:** `docs/client.md:24` (Composition) and :461 (Choosing a server).
- **Now:** Both say Play here alone starts `trading`. The client starts `stargates`, so following the
  guide gives a different world from an explicit trading run.
- **Better:** Name `stargates` in both places and give `--scenario trading` for the trading world.
- **Checked:** `source/apps/client/main.cpp:38` and :157 select the default before the picker opens.
  The picker test at `source/apps/client/tests/ScreensTests.cpp:1314` supplies its own trading session.
- **Effort:** Small. Client guide only.

## Looked at and sound

**The model.** The clang-debug build succeeded and the headless `client_model` suite passed in 72.54 seconds.
The reconnect test checks both stock and credits after a lost completion. Pilot pacing checks
the steps between sends, and the streamed-neighbour test drops a ship omitted from the next flight.
Both earlier fixes are present. The findings above come from source traces, without new test cases.

**The app.** The clang-debug build succeeded. The headless `client_model`, `client_screens` and `client_strings`
suites passed. The findings above are source traces and observations of existing tests.
The binding tests preserve the other camera axis and check both console contexts. The scene tests
check clamp placement, streamed neighbours and teardown. Both fixes in the previous record are present.
