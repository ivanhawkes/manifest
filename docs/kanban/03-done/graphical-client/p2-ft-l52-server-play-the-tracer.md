---
title: 'Server play, the tracer'
description: 'The client plays on a dedicated server'
date: '2026-11-28'
author: Ivan Hawkes
params:
    completionDate: '2026-11-28'
    due: null
    dependencies: null
    references: null
---

Server play, the tracer.

<!--more-->

**Done 2026-11-28**: `manifest_client --connect <host:port> --token-file <file>` plays on a
dedicated server as the token's actor, the key pinned from the server list as the console pins it,
the token never on the command line, and no `Host::Game` handed to the shell. `ClientModel` is one
class over a local world or a `Remote::Client`: snapshots and replies polled, actions submitted as
the welcome's actor, no fast-forward. A principal's token provisions its own company once
([D-122](../../../decision-ledger.md#d-122), `Command::Newcomers`), another's refused
`NotAuthorised` as it runs, a second `AlreadyProvisioned`. The client's console `found <company
name>` founds the company, locally or connected; `read <element>` logs what a screen holds.
Connected, the saves refuse, the fast-forward toggle is hidden and a closed connection's reason is
in the status line, in four languages. `client_serve` (`client-serve.sh`): `manifest --serve` on a
new trading world, the client offscreen on lavapipe founds "Ada Freight", buys a tote and reads it
held; after SIGINT and a restart a second run reads it still held; `client_model` plays the slice
over an in-process server; `company` and `remote` cover D-122. No hash pin moved.
