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

## Waiting on the user

The plan below (2026-12-06) needs these settled first. Each has a recommendation.

1. **Played first?** The queue's notes hold L01 until the first loop has been played for a day or two
   ([tasks](../../../history/tasks.md)). Has it, and did it leave anything to fix first?
2. **Where it runs.** (a) A rented Linux host, Ubuntu 24.04 or Debian 13, where the bundle is already
   tested, running the server as a systemd service under its own user; (b) the same in a container;
   (c) a home machine behind its router. *Recommended: (a).* A container adds an image to keep and
   gains little for one program with no dependencies; a home machine shares its uplink and its
   uptime with the household, and Lythir's random crashes would fail any soak run on it.
3. **How many players.** The server admits 32 sessions, three an actor. The first public tier sets
   the release limits the soak proves: (a) an invited group of about 10 players; (b) 32 sessions,
   the default; (c) more, which needs Jettison's `maxSessions` raised and measured. *Recommended:
   (a), measured at (b).*
4. **The bandwidth budget.** A new player's view is 89,618 bytes (measured 2026-11-28) and goes to
   each session once a second, so 32 sessions send about 2.9 MB/s, 7.4 TB a month, and 10 players
   about 2.3 TB, beyond what many rented hosts include. Choose one or more: (a) compress snapshots
   (zstd is already Jettison's), a new engine provision; (b) send a view only when it has changed,
   or every few seconds when it has not; (c) deltas against the last view a client acknowledged,
   the larger engine change Jettison's networking already lists as open. *Recommended: measure the
   compression first, then (a) and (b); (c) only if those leave it over budget.*
5. **Who may join.** (a) Invited only: the operator issues each token by hand (`manifest-token`)
   and gives it out privately, as today; (b) open sign-up, which needs an account service the game
   does not have. *Recommended: (a) for L01.*
6. **What the security has to stop.** Today every message is sealed and every bound in the server is
   capped, but ENet's headers are unsealed, so someone on the path can close a connection; eight
   unadmitted connections fill the queue, so a flood of connection attempts can keep new players
   out; and nothing limits attempts by address. Choose: (a) the host's firewall alone (nftables
   rate-limiting new UDP flows to the one port); (b) that, plus Jettison limiting handshakes by
   address, an engine provision. *Recommended: (b).* Out of scope either way: on-path attackers
   who drop traffic, and distributed floods, which only an upstream service stops.
7. **How long the soak runs.** (a) 72 hours; (b) 7 days; (c) a month, the planning notes'
   "month-long real-time availability". *Recommended: (b) at the target load, with a kill and a
   restore inside it.* The fast-stepped runs cover a longer server life.
8. **Saves off the step's thread** ([L40](../hosting-and-recovery/p7-ft-l40-saves-off-the-steps-thread.md),
   p7). A snapshot held the server's loop about 60 ms when measured. *Recommended: L01 measures it
   as the world grows, and L40 is pulled ahead only if a snapshot stalls the loop past a bound set
   here, such as 250 ms.*

## The plan

Once the above is settled, in this order. Engine provisions follow
[game integration](../../../../../jettison/docs/game-integration.md#provisioning-a-capability).

1. **Measure first.** The server logs a status line every minute: steps behind the wall clock, the
   longest poll, flush and snapshot, sessions, requests run, resident memory, and the journal's and
   backups' sizes. Jettison provides bytes sent and received per session (`net`, a provision), so
   the line also gives traffic. A bot client, `manifest-bot`, opens N sessions with tokens from a
   file and plays a scripted trading loop through `Remote::Client`, reconnecting and retrying as the
   console does; it reconciles every request it sent against the ledger's answers at the end.
2. **Bandwidth.** Measure the view's size and how well zstd compresses it, at step 0 and in a
   grown world; then build what decision 4 chose, the engine part first.
3. **Capacity profile.** Fast-stepped runs, a short and a long server life, at the target sessions
   with bots: step time, memory, save growth, flush and snapshot stalls, recovery time from the
   oldest snapshot. Alongside, the planetary plan's economic measures (concentration, entrants'
   chances; [planetary development](../../../planetary-development-plan.md)). The results set the
   release limits as constants with the measurement beside each.
4. **Hardening.** A systemd unit in the bundle (its own user, `ProtectSystem=strict`, `PrivateTmp`,
   no new privileges, write access only to the world, backups and log; `Restart=on-failure`), an
   nftables example for the one UDP port, the handshake limit if chosen, and an operator's section in
   [the server](../../../server.md): install, tokens and key, backups to another disk, a restore drill,
   upgrades.
5. **The soak.** On the target host for the length chosen, bots at the target load: one `kill -9`
   and restart, one restore from a backup into a fresh directory, and the bots reconnecting through
   both. It passes with no crash and no fault in the log, steps behind never over a second, memory
   flat but for the world's growth, disk and traffic within budget, and every bot request
   accounted for.
6. **Record.** The measured capacity and limits in [the server](../../../server.md), the decisions in
   the ledger, and this card done.

Size: steps 1 and 4 are about a day each; 2 and 3 depend on the choices; the soak is its length.

**Plan:** [Server](../../../server.md)
