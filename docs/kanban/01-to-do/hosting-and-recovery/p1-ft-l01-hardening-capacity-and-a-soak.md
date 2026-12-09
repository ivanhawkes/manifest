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
  [seven-day soak](p3-ft-l74-the-seven-day-soak.md).
- **Saves off the step's thread** ([L40](p7-ft-l40-saves-off-the-steps-thread.md)) are pulled
  ahead only if a snapshot stalls the server's loop past a bound L01 sets, such as 250 ms.

## Waiting on the user

**The security a public host needs:** an interview with the user, a day or two from 2026-12-06.
Today every message is sealed and every bound in the server is capped, but ENet's headers are
unsealed, so someone on the path can close a connection; eight unadmitted connections fill the
queue, so a flood of connection attempts can keep new players out; and nothing limits attempts by
address. The interview settles what the server must stop, and with what: the host's firewall,
handshakes limited by address in Jettison, or more.

The questions, put to the user on 2026-12-09, each with what is suggested:

1. **Reach:** may anyone on the internet reach the server's port, or only invited players, over a private network
   such as WireGuard or Tailscale? *Private for the first server, public for the rented one.*
2. **The home address:** may players learn the address of the user's own server? *Not strangers; a private network or the
   rented server avoids it.*
3. **Attacks to withstand:** a nuisance (one machine, one bored person) or a real flood (a paid botnet)? *The nuisance
   ourselves; a flood is the hosting company's, chosen for its UDP protection.*
4. **Limits by address:** how many connections and attempts may one address make, knowing a household or a university may
   share one? *Eight connections, and ten attempts a minute.*
5. **Cut connections:** someone on the path can close a player's connection, though not read or change it. Accept it, as the
   client reconnects by itself, or seal the headers too? *Accept it.*
6. **Invitations:** how does a token reach a player, does it expire, and what happens when one is shared or stolen? *Sent
   by private message, no expiry, revoked and issued again by the operator.*
7. **Administration:** may an administrator's token work over the internet, or only on the machine? *Only on the machine, or over
   SSH.*
8. **Bad behaviour:** is revoking a token enough, or are bans by address, temporary bans and a record of each player's
   commands needed? *Revoking is enough at first; the journal already records commands.*
9. **Loss:** how much play may a crash or a break-in cost, how long are backups kept, and where is the second copy? *An hour at worst
   for a lost machine; daily copies for 30 days, on another machine.*
10. **Privacy:** what is kept about players (addresses in logs, names), for how long, and where do they live? *Addresses for 14 days, nothing
    else; the European and Australian rules matter once strangers join.*
11. **Updates:** who installs security updates, and may the server restart by itself to take them? *Automatic, with a restart at
    a quiet hour.*
12. **Self-hosters:** are people who host their own expected to be safe by default, or is it their affair? *Safe by default.*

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
   *Decided (the user's, 2026-12-07):* a short server life is 30 simulated days and a long one 365. The
   bots trade as a player's ship does on autopilot, by its standing policy, not a tote at a time; they
   are also how play and the economy are balanced before people play.
   Alongside, a simple baseline of the planetary plan's economic measures
   ([planetary development](../../../planetary-development-plan.md)): policy-run companies joining on days
   0, 30 and 180 of a 365-day run, with each company's wealth, its days to the 200,000 credits a region
   costs to found, and each region's health and happiness logged monthly. It runs after
   [L76](../players-tools/p1-ft-l76-auto-trading-worse-than-a-player.md), which changes what auto-trading earns. A full study, with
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
   and log, `Restart=on-failure`; then what the security interview settles. An operator's section in
   [the server](../../../server.md): install, tokens and key, backups to another disk, a restore
   drill, upgrades.
5. **The first soak.** 24 hours on the user's own server, bots at a 10-player load, with one
   `kill -9` and restart and one restore from a backup into a fresh directory, the bots
   reconnecting through both. It passes with no crash and no fault in the log, steps behind never
   over a second, memory flat but for the world's growth, disk and traffic within budget, and every
   bot request accounted for. Later soaks lengthen it ([L74](p3-ft-l74-the-seven-day-soak.md)).
6. **Record.** The measured capacity and limits in [the server](../../../server.md), the decisions in
   the ledger, and this card done.

**Plan:** [Server](../../../server.md)
