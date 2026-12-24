# Policy scripts: open plan

A script ranks the trades of a [standing policy](glossary.md#policy-standing) today, chosen by its ship's owner from the content's
mods: how is in [policies: policy scripts](policies.md#policy-scripts), and what was settled in
[D-219](decision-ledger.md#d-219). This plan holds what scripts might come to do after that. No card is open for any of it.

## Who owns what

Manifest's rules are native C++ linked into its own host ([D-004](decision-ledger.md#d-004)). A script only answers a bounded
question the host asks. It may change a preference. It may never waive a check, create goods or credits, settle a trade or write
the world.

## Later hooks

- **Other rankings.** The same pattern fits other native choices (a destination for the lot aboard, a tender to bid on) once each
  offers bounded facts.
- **Player actions from scripts.** Only specific `send:<Command>` grants: post an order, cancel one's own order. Each is a command
  marked `Reflect::Attribute::Script` and validated natively, as a player's is. A handler is not a transaction: a send before a
  trap is not undone, so each command must keep the world's invariants on its own. Today a script sends nothing (the user's,
  2026-11-27).

## Engine gaps

None blocks what is built. In Jettison, each would make it simpler:

- `ScriptHost` lets one script answer an input, and has no call that asks a script by its name. So policy scripts have a host and
  a definition directory of their own.
- `ScriptHost::Input` answers 0 for a trap and for a 0 alike, so `TradeScripts::Score` compares the script's count of traps before and after.
- `JETTISON_SCRIPT_COMPILER`, which `jettison_add_script` runs for C, is a variable of Jettison's own directory, so a game that fetches
  Jettison reads it from there (`source/game/policy/CMakeLists.txt`).
- A module that sees none of the game's types still needs the bindings' `jettison_layouts` section, or it loads with a warning to rebuild it.

## Sources

[History: first script surface](history/host-script-boundary.md#first-script-surface-trade-preference),
[capabilities, failure and ABI](history/host-script-boundary.md#capabilities-failure-and-abi) and
[bounded policy scripts](history/standalone-mod-plan.md#6-add-bounded-policy-scripts-and-minimal-presentation).
