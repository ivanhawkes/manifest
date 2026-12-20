# Review: discord

Reviewed at `40a81d22`, 2026-12-21, by Astra 6.3 at medium effort.

The account rules follow D-151 and both previous fixes are present. The priority is to stop a delayed
renewal replacing a working token once Discord can no longer deliver the new one.

## Findings

### 3. [bug] [high] A queued renewal can replace a player's token after Discord's reply deadline

**Fixed 2026-12-20.**

- **Where:** `source/apps/discord/main.cpp:162-196` (`Answer`),
  `source/apps/discord/src/Interactions.cpp:423-439` (`Endpoint::Answer`) and
  `source/game/remote/src/Tokens.cpp:102-121` (`EditTokens`).
- **Now:** The five-second deadline covers reads alone. Each join waits without a limit for
  `m_accounts`, then starts its own two-second file lock wait. Suppose an operator's edit holds
  the lock for 3.5 seconds while two joins arrive together. The first times out after two seconds.
  The second can then acquire the lock and replace its player's token after 3.5 seconds.
  [Discord's initial reply deadline][reply] is three seconds. The player loses the old token
  and gets no replacement.
- **Better:** Give the whole request a steady-clock budget below three seconds, leaving time for
  the write and reply. Bound both lock waits by the remaining budget and check it again inside
  the edit callback before issuing. Return a busy reply while there is still time.
- **Checked:** Traced the waits with `source/game/remote/include/manifest/remote/Tokens.h:62,76-78`
  and checked Discord's documentation. No live timing run. Hold the file lock across two
  simultaneous joins and check that the old credentials still resolve after both time out.
- **Effort:** Medium, across the socket loop, endpoint and a contention test.

### 4. [resilience] [medium] A failed reply write leaves only a successful issue in the log

**Fixed 2026-12-20.**

- **Where:** `source/apps/discord/main.cpp:148-158,196` (`Send`, `Answer`) and
  `source/apps/discord/src/Interactions.cpp:428-439` (`Endpoint::Answer`).
- **Now:** Once the file is written, the endpoint logs issuance. If the proxy resets the connection
  during the edit, a failed send returns silently. Even an interrupted send ends the reply. The
  operator cannot distinguish a known write failure from a normal handover. This drops an error
  without explanation, contrary to the coding standards.
- **Better:** Retry interrupted writes. Report other failures with the response status and socket
  error, keeping the body out of the log. Do not repeat the account edit on a write failure.
- **Checked:** Traced the short-write loop and the single call after handling. The smoke test at
  `source/apps/discord/discord-smoke.sh:24-38` exercises idle reads. Test a closed socket peer
  and check for one diagnostic without the token. No socket failure injected.
- **Effort:** Small, in the socket writer and its test.

### 5. [bug] [medium] An IPv4-mapped proxy setting puts all clients under one request limit

**Fixed 2026-12-20.**

- **Where:** `source/apps/discord/main.cpp:106-118` (`PeerOf`) and
  `source/apps/discord/src/Interactions.cpp:84-96,270-271,282-299` (`Address`, `Endpoint::Screen`).
- **Now:** A valid proxy setting of `::ffff:192.0.2.1` keeps its prefix. The same socket peer becomes
  `192.0.2.1`. The comparison fails, so the endpoint ignores the forwarded address and refuses
  every client behind that proxy once they reach 30 requests together in a minute.
- **Better:** Use one address formatter for settings, peers and forwarded clients. Map IPv4-mapped
  addresses to their IPv4 spelling in all three places.
- **Checked:** Traced both representations and searched both trees for mapped address handling.
  Repeat `source/apps/discord/tests/DiscordTests.cpp:315-320` with a mapped proxy setting and
  the existing IPv4 peer. The second client should still get its own allowance.
- **Effort:** Small, in the two address conversions and the proxy test.

### 6. [tests] [medium] Renewal tests would miss an account lookup by username

**Fixed 2026-12-20.**

- **Where:** `source/apps/discord/tests/DiscordTests.cpp:348-369` (renewal) and
  `source/apps/discord/src/Interactions.cpp:220-240` (`Join`).
- **Now:** Every successful renewal repeats the original username. The rename after a ban stops
  before linked-account lookup. Matching a linked account by current name instead of Discord ID
  could pass both cases and break the rename guarantee in `docs/server.md:591-592`.
- **Better:** Renew under a changed username with the original ID. Check the new token resolves
  to the original principal and email. Then have another ID present the old name and check that
  it gets no token and the renewed token still works.
- **Checked:** Read the operator test at `source/apps/discord/tests/DiscordTests.cpp:437-467`.
  The taken-name seed reaches this distinction, but `source/apps/discord/fuzz/Fuzz.h:110-122`
  checks printable output and log contents only. The NixOS check at `nix/test.nix:86-94` joins once.
- **Effort:** Small, confined to the signed interaction tests.

## Looked at and sound

The wrapped Clang Debug build passed. CTest ran `^discord$` with `-j 24` and passed 1/1.
The suite checks that renewal invalidates the old token, that a fourth join is refused and that
the limit expires. The library now depends on `remote` alone among game modules. Only the executable
links `Manifest::Host` directly. The socket smoke, fuzz targets and live Discord were not run.

[reply]: https://docs.discord.com/developers/interactions/receiving-and-responding
