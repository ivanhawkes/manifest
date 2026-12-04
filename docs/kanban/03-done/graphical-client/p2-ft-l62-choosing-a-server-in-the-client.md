---
title: 'Choosing a server in the client'
description: 'The servers screen'
date: '2026-11-28'
author: Ivan Hawkes
params:
    completionDate: '2026-11-28'
    due: null
    dependencies: null
    references: null
---

Choosing a server in the client.

<!--more-->

**Done 2026-11-28**: the servers screen, opened when the command line names no server and no
scenario, lists the servers the player saved in their own servers.yaml (a name and token beside each
pin, written 0600, D-128), saves, removes and connects to one with its key pinned as the console
pins it, refusals in all four languages; Client::ServerPicker and Client::Dial; client_model,
client_screens, client_serve (its second run connects through the saved list), remote
