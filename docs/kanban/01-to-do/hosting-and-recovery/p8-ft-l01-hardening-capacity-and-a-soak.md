---
title: 'Hardening, capacity and a soak'
description: 'A server ready to host for the public'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

Deployment hardening, capacity profiling and an unattended soak, so a server can be hosted for the
public.

<!--more-->

**Done when** the supported persistent service is assessed: a measured capacity, a soak run
unattended, and the security a public host needs.

## Must complete first

Settle the operating platform, the security and the measured release limits. Encryption is in: every
connection sealed to the server's key, Jettison's
[J01](../../../../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j01-encryption.md)
([D-081](../../../decision-ledger.md#d-081)).

## Decided (the user's, 2026-12-06)

- **No play-test first:** whether it is fun is judged once the core loop is in.
- **The user's server** (2026-12-24) is slow: a four-core, fourth-generation Core i7 under Proxmox. So the year-long
  server life below is dropped, the 30-day one standing; this card and the [longer soaks](p9-ft-l74-the-seven-day-soak.md)
  are lower in the queue, the longer ones postponed with no date. Physics is built for AVX2, so the virtual machine's
  processor type must pass it through (`host`).
- **Where it runs:** first on a server of the user's own, on NixOS (or Debian 13), then on a rented
  one on NixOS. Players who host their own will expect Ubuntu, Debian, Fedora and the other common
  modern distributions.
- **How many:** a typical server 4 to 5 players at once, 10 at its peak; a guild's 50 to 60. Larger
  servers are designed for, not deployed.
- **Bandwidth:** both compression and deltas, Jettison's
  [J108](../../../../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j108-snapshots-compressed.md) and [J109](../../../../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j109-snapshot-deltas.md).
- **Who may join:** invited, each with an issued token; a token service comes later, as a project
  of its own.
- **The soak:** a short one first, lengthened as the project nears completion, up to the
  [seven-day soak](p9-ft-l74-the-seven-day-soak.md).
- **Saves off the step's thread** ([L40](../../03-done/hosting-and-recovery/p7-ft-l40-saves-off-the-steps-thread.md)) are built;
  spreading a snapshot's serialising ([L118](p8-ft-l118-a-snapshot-made-over-several-steps.md)) is pulled ahead only if it stalls the server's loop past a
  bound L01 sets, such as 250 ms.

## The security a public host needs (the user's, 2026-12-09)

Today every message is sealed and every bound in the server is capped. But eight unadmitted connections fill the queue, so a
flood of attempts can keep new players out, and nothing limits attempts by address.

1. **Reach:** anyone on the internet.
2. **The server's address** may be known. It may go behind Cloudflare later.
3. **Withstand** one bored person. A botnet is Cloudflare's to stop, if it is used.
4. **Limits by address:** 10 connections and 4 attempts a minute, in a YAML configuration file of the server's.
5. **Someone on the path** may cut a connection: accepted.
6. **Accounts:** the UI makes a player's account, with their email, and its token, which the operator copies and mails for now.
   Delivery by Discord is to be looked at.
7. **Administration.** An account has a role, an enum: `Admin`, `Moderator` or `Player`. An admin account is made only on the
   server, by editing its configuration files or through the TUI there. Every other admin power is an admin's from their own
   machine too, in an admin panel of the graphical client while they play: making accounts, locking them out, revoking tokens,
   banning and deleting. A moderator's powers in the game are not yet known, and a player has none.
8. **Bad behaviour:** tokens are revoked, for now. Bans by address are a firewall's, and its add-ons'.
9. **Loss:** an hour of play at worst; daily copies on another machine, kept 30 days.
10. **Kept about players:** addresses in logs for 14 days; username, email and token until they ask for deletion. An admin GUI
    deletes players, revokes tokens, and bans an email and username.
11. **Updates** are by hand for now. The server does not restart itself.
12. **Those who host their own** are safe by default.
13. **Places enough for connections:** the server keeps plenty free for players joining.

What was found (2026-12-09):

- **Cloudflare:** a game's own UDP protocol needs Spectrum on the Enterprise plan; Pro and Business carry only selected protocols
  ([Spectrum](https://developers.cloudflare.com/spectrum/get-started/)). Behind it every player has Cloudflare's address, so the limits by address would
  take them for one, until the server reads the 38-byte
  [header](https://developers.cloudflare.com/spectrum/reference/simple-proxy-protocol-header/) it puts on each datagram and puts it on the replies.
  It drops fragmented UDP packets. A host with UDP flood protection of its own needs none of this.
- **Discord:** a webhook only posts to its channel, where everyone there would read the token. A bot's direct message fails for
  anyone who blocks them or shares no server with it. A bot's reply to a slash command can be
  [seen by that user alone](https://docs.discord.com/developers/interactions/receiving-and-responding): `/join`, and it answers with the token.
- **One UDP port serves every player.** What runs out is places: 128 sessions and 8 waiting to be admitted, each for up to 2 s. ENet
  allows 4,095 in all, and caps connections from one address itself (`duplicatePeers`).

How it is to be built, in this order (the user's yes, 2026-12-09, to counting failed attempts alone, to keeping the token's digest and to a
ban outliving a deletion). [L03](../../03-done/corporate-power/p1-ft-l03-ai-regional-control-acquisition.md) comes between the first and the second:

1. **The server's YAML file:** port, sessions (128), places waiting (64, for 8), connections an address (10) and attempts an address a minute (4).
   Attempts that are admitted do not count, or a household reconnecting after a restart would lock itself out. The waiting places and the
   limits are Jettison's first.
   *Built (2026-12-09):* Jettison's [J112](../../../../../jettison/docs/kanban/03-done/network-and-scripts/p0-ft-j112-connections-limited-by-address.md) bounds an
   address's connections and its failed attempts in a window, and `--serve` reads its
   [settings file](../../../server.md#the-settings-file) ([D-146](../../../decision-ledger.md#d-146)), `remote` testing it.
2. **Accounts:** username, email and the token's digest, as now, never the token, which a stolen file would give away; a lost one is issued again.
   A ban outlives a deletion as a digest of the email and username.
   *Settled (the user's, 2026-12-09):* the ban's digest is keyed with a random secret of the file's; the username is the player's principal ID,
   and a deleted player's company passes to the AI; locking out refuses a login and keeps the account, revoking takes the token away
   and issuing again restores it; the server and the tools take a lock file to write the accounts.
   *Built (2026-12-09):* the token file holds the accounts, `manifest-token` makes, revokes, locks, sets the role of, deletes, bans and lists
   them, and the server closes and refuses what is revoked, locked or deleted, and retires the deleted
   ([accounts and roles](../../../server.md#accounts-and-roles), [D-148](../../../decision-ledger.md#d-148)).
3. **Roles, the TUI and the admin panel:** the account's role, the console's commands to make, list, lock out, ban and delete accounts
   and to revoke tokens, and then the same in a panel of the graphical client, shown to an admin alone and each command checked by the server
   against the session's own account. An admin account is also locked out, demoted or deleted only on the server (the user's yes), so a stolen
   admin login cannot shut the others out.
   *Built (2026-12-09):* the account's role, set only on the server; the console's `account` command; and the graphical client's admin panel,
   shown to an admin alone, each command checked by the server against the session's account, never an admin's account
   ([accounts and roles](../../../server.md#accounts-and-roles), [D-148](../../../decision-ledger.md#d-148)).
   **The admin web page** may come later: served by the server machine to itself alone, reached on a rented server through an SSH tunnel.
4. **Logs** kept 14 days, and the backups' daily copy, in the packaging below.
   *Built (2026-12-09):* the bundle's systemd service, its log in a journal namespace kept 14 days, and a daily timer
   copying the newest backup to another machine's mounted disk, kept 30 days
   ([host it as a service](../../../server.md#host-it-as-a-service), [D-149](../../../decision-ledger.md#d-149)).
5. **The Discord bot,** a program of its own beside the server, once accounts are in.
   *Built (2026-12-09):* `manifest-discord`, Discord's `/join` over its HTTP interactions behind the operator's reverse
   proxy: a member with the named role is answered with their token, seen by them alone, their account linked to their Discord
   ID; every request bounded, signed, never replayed, its fields matched by ASCII patterns, and limited by client, member and
   connection; its service given the accounts' directory alone ([join from Discord](../../../server.md#join-from-discord),
   [D-151](../../../decision-ledger.md#d-151)).

## The plan

In this order; the engine's parts follow
[game integration](../../../../../jettison/docs/game-integration.md#provisioning-a-capability).

1. **Measure first.** The server logs a status line every minute: steps behind the wall clock, the
   longest poll, flush and snapshot, sessions, requests run, resident memory, the journal's and
   backups' sizes, and traffic from Jettison's counts per session
   ([J107](../../../../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j107-traffic-counted-per-session.md)). A bot client, `manifest-bot`, opens N
   sessions with tokens from a file and plays a scripted trading loop through `Remote::Client`,
   reconnecting and retrying as the console does, and reconciles every request it sent against the
   ledger's answers at the end.
   *Built (2026-12-06):* the status line, every `--status-seconds`, and `manifest-bot`, through
   the client's model, with `bot_smoke` ([watch it run](../../../server.md#watch-it-run),
   [load it with bots](../../../server.md#load-it-with-bots)), and the traffic in it with Jettison
   pinned at J107.
2. **Bandwidth.** Measure a view's size and its compression at step 0 and in a grown world, then pin
   Jettison past J108 and J109.
   *Measured (2026-12-06, `manifest-views`, the trading scenario, a new player who does not
   trade):* a view is 89,771 bytes at day 0, 129,744 at day 7 and 162,269 at day 30, level to
   day 90; what grows is the tenders for the stations' needs, open and kept closed. That is 85% of
   `kMaxMessageBytes`. zstd at level 1 makes it 7,786 to 13,041 bytes, 11.5 to 12.5 times
   smaller, at 1.4 GB/s (about 0.1 ms a view); level 3 is within 2% of it, and level 19 is 17%
   smaller at 2 MB/s, too slow. Against the view of one or ten seconds before as zstd's prefix
   (`--patch-from`) it is 37 to 65 bytes: an idle player's view changes in about six bytes over ten
   seconds. At 60 sessions and day 30 that is 9.7 MB/s raw, 0.8 MB/s compressed, and under 10 KB/s
   as deltas with their seals and ENet's headers.
   *Pinned (2026-12-06):* Jettison `423199d0`, past J108 and J109, with only the server packing
   (a client's packed message closes its session). Ten bots on a local server
   settled at 0.8 KiB/s sent in all, about 80 bytes a second a session, where the views whole would
   be about 900 KB/s.
   *Level since (2026-12-07):* [L75](../../03-done/economy/p0-ft-l75-station-tenders-trimmed-in-the-view.md) took
   the galaxy's tenders out of the view: 88,356 to 89,796 bytes from day 0 to day 90.
   *Pinned (2026-12-08):* Jettison `01d9034d`, which passes over a platform's physics while nothing there moves.
   *Pinned (2026-12-09):* Jettison `9cdcf511`, whose clock is exact, so a baseline is taken on it or later.
3. **Capacity profile.** Fast-stepped runs, a short and a long server life, at 5, 10 and 60 players
   with bots: step time, memory, save growth, flush and snapshot stalls, traffic, and recovery time
   from the oldest snapshot. Sixty players need more than Jettison's 32 sessions, so the server's
   session cap becomes its own setting. The results set the release limits as constants, each with its
   measurement.
   *Decided (the user's, 2026-12-07, the long life of 365 days dropped 2026-12-24):* a server life is 30 simulated days. The
   bots trade as a player's ship does on autopilot, by its standing policy, not a tote at a time; they
   are also how play and the economy are balanced before people play.
   Alongside, a simple baseline of the planetary plan's economic measures
   ([planetary development](../../../planetary-development-plan.md)): policy-run companies joining on days
   0, 30 and 180 of a 365-day run, with each company's wealth, its days to the 200,000 credits a region
   costs to found, and each region's health and happiness logged monthly. It runs after
   [L76](../../03-done/players-tools/p1-ft-l76-auto-trading-worse-than-a-player.md), which changes what auto-trading earns. A full study, with
   players that hoard and corner markets, waits for L02 to L06.
   *Under way (2026-12-07):* the session cap (128), `--speed` and the autopilot bots are built. At real
   time, 60 bots in the `stargates` world (24 stations) take 1.7 ms at most to advance and 10 ms to
   publish, after 15 ms as all 60 choose a first trade; that choice was a 2.6 s stall before the search
   was pruned and the reports shared. In the two-planet world before that, sixty bots' snapshot took
   325 ms by day 5 on a busy machine, past L40's bound, and ten bots' 152 ms by day 30. A world of 60
   ships is seldom quiet, about 0.4 ms a step, so a simulated day takes over half an hour; a year's life
   at 60 is out of reach until that falls. Still to do: the 5, 10 and 60 runs in the new world, recovery
   time, and the limits as constants.
4. **Packaging and hardening.** For the user's servers, a Nix package and a NixOS module running the
   server as a service; for those who host their own, a systemd unit in the bundle, whose glibc floor
   of 2.39 covers Ubuntu 24.04, Debian 13 and Fedora 40 on. Either way: its own user,
   `ProtectSystem=strict`, `PrivateTmp`, no new privileges, write access only to the world, backups
   and log, `Restart=on-failure`; then [what the user settled](#the-security-a-public-host-needs-the-users-2026-12-09). An operator's section in
   [the server](../../../server.md): install, tokens and key, backups to another disk, a restore
   drill, upgrades.
   *Built (2026-12-09):* the systemd unit, its hardening and the operator's section
   ([host it as a service](../../../server.md#host-it-as-a-service)). The NixOS module followed, on the bundle with its loader
   pointed at Nix's glibc ([host it on NixOS](../../../server.md#host-it-on-nixos), [D-150](../../../decision-ledger.md#d-150)).
5. **The first soak.** 24 hours on the user's own server, bots at a 10-player load, with one
   `kill -9` and restart and one restore from a backup into a fresh directory, the bots
   reconnecting through both. It passes with no crash and no fault in the log, steps behind never
   over a second, memory flat but for the world's growth, disk and traffic within budget, and every
   bot request accounted for. Later soaks lengthen it ([L74](p9-ft-l74-the-seven-day-soak.md)).
6. **Record.** The measured capacity and limits in [the server](../../../server.md), the decisions in
   the ledger, and this card done.

**Plan:** [Server](../../../server.md)
