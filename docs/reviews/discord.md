# Review: area 06, Manifest's `discord` module

Reviewed at `0b4034c`, 2026-12-12, by the local model (pi), whole module (no diff): `source/apps/discord` in full,
its callers in `source/`, `docs/server.md` "Join from Discord", D-151 and the settled `remote` record.
The module is in good shape: the bounds, the signature checks and the join rules match the documents
and the tests, and the suite passes. Only two small things are worth doing: a test comment that
misstates the join limit, and a declared dependency the module does not use.

## Findings

### F1 [minor] [confirmed] The join-limit test's comment says the third join is refused; it is the fourth

- Where: `source/apps/discord/tests/DiscordTests.cpp:371` (and `source/apps/discord/src/Interactions.cpp:52`, `kJoinsPerWindow`)
- Code:
  ```
  371:	// A third join in ten minutes is refused; after them, one is allowed again.
  372:	CHECK(TokenIn(send(JoinBody(ada, "ada.l", Quoted(kRole)))).has_value());
  373:	CHECK(Content(send(JoinBody(ada, "ada.l", Quoted(kRole))))
  374:	          ->starts_with("You have asked to join often"));
  ```
  with `constexpr std::size_t kJoinsPerWindow = 3;`
- Why: three joins in the window are allowed (`kJoinsPerWindow = 3`): line 372 asserts the third join
  succeeds, and line 373's fourth is the one refused. The comment on line 371 reads as if the limit
  were two joins, misleading a future reader about a rate limit the documents state as "Three joins a
  member in ten minutes" (docs/server.md). The test itself tests the right thing.
- Verified: read the test case and `kJoinsPerWindow`; `rg -n 'A third join in ten minutes'
  source/apps/discord/tests/DiscordTests.cpp` gives line 371; the `discord` suite builds and passes.
**Fixed 2026-12-12** (the test comment names the fourth join as refused, three allowed, 09803ad).

### F2 [minor] [confirmed] The discord module declares a dependency on `host` that nothing in it uses

- Where: `source/apps/discord/CMakeLists.txt:4-6` (`manifest_add_module(discord DEPENDS remote host`)
- Code:
  ```
  3:manifest_add_module(discord
  4:	DEPENDS
  5:		remote
  6:		host
  ```
- Why: no source, header, test or fuzz target of the module includes `manifest/host/...`; the only
  user is `main.cpp`, the executable, which links `Manifest::Host` itself
  (`target_link_libraries(manifest-discord PRIVATE Manifest::Discord Manifest::Host manifest_warnings)`,
  CMakeLists.txt:28). `manifest_add_module` links every DEPENDS target PUBLIC into `manifest_discord`
  (cmake/ManifestModule.cmake:24-31), so the library carries a dependency no code in it uses — a
  dependency that could go, and one the module graph does not need.
- Verified: `rg -n 'manifest/host|Host::' source/apps/discord/` matches only `main.cpp` (lines 6, 10,
  230, 231); read `cmake/ManifestModule.cmake` for what DEPENDS links.
**Fixed 2026-12-12** (`host` is gone from the module's `DEPENDS`; the executable still links
`Manifest::Host` and the build and suite pass, 09803ad).

## What I tried that held

- `ParseHead`'s bounds and rules (8 KiB head, 64 headers of 1 KiB, request line within 300 bytes and
  its target within 256, POST alone, stated Content-Length, no Transfer-Encoding, duplicate
  signature/timestamp/forwarded-for/content-length refused) match Http.h, docs/server.md and the
  tests; the suite passes.
- `Endpoint::Verify` checks the timestamp window (±300 s, boundary consistent: the replay entry
  expires exactly when the timestamp becomes invalid), decodes and verifies the Ed25519 signature over
  timestamp+body before any parsing, and records the digest only after verification, so unsigned
  traffic cannot grow `m_answered`; its full-then-refuse branch is unreachable for the only signer
  that matters (Discord) under the 30-a-minute client limit.
- Thread safety: every shared member is guarded (`m_mutex` for the two rate limits and the answered
  map, `m_accounts` for token edits), no lock is nested, and `main.cpp`'s per-connection threads
  reference an `Endpoint` and counter that live for the process's life.
- `main.cpp`'s read bounds agree with the documents and `discord-smoke.sh`: 431 past the head, 411
  without a length, 413 past the body, 408 on a slow or closed client, the seventeenth connection
  closed unread, and the smoke script's rate-limit arithmetic (two counted refusals, then 28, then
  429) is correct because 404, 405, 400, 413 and 431 refusals are answered before the count.
- `Screen` trusts `X-Forwarded-For` only from the configured proxy's address, takes its last entry,
  and the proxy address is canonicalised at construction to match `PeerOf`'s `inet_ntop` output,
  including the IPv4-mapped strip.
- `Join` follows D-151: ban checked by Discord ID first, a linked account renewed only when it is a
  Player and not locked, a taken name (held or retired) refused, first join without email refused,
  and email refusals conflated so no one's email is revealed; the duplicated retired-name check is
  settled by the `remote` review's fixed finding 5 ("Discord keeps its own check for its 'name is
  taken' wording"), so it is not reported.
- The fuzz harness signs as Discord does, rewrites the accounts it has changed, and aborts on a
  non-ASCII answer or a token in the log; the seeds replay as tests per its CMakeLists.
- `discord-smoke.sh`'s `grep -q 'token' ... && fail` idiom is errexit-safe (checked bash semantics:
  a failing left side of `&&` does not trip `set -e`).
- The `discord` suite builds (`heavy.sh cmake --build --preset clang-debug -j 4`) and passes
  (`heavy.sh ctest --test-dir build/clang-debug -j 4 -R '^discord$'`, 1/1 passed).

## Verdict

approve
