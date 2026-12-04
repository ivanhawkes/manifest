---
title: 'Manifest''s model drawn by meshlets'
description: 'The pin past GPU culling, J40'
date: '2026-11-30'
author: Ivan Hawkes
params:
    completionDate: '2026-11-30'
    due: null
    dependencies: null
    references: null
---

A model of Manifest's own drawn by meshlets in the graphical client.

<!--more-->

**Done 2026-11-30**: the pin is Jettison `57d2359`, past GPU culling and mesh-shader drawing
([J40](../../../../../jettison/docs/kanban/03-done/geometry-and-ray-tracing/p2-ft-j40-gpu-culling-and-mesh-shader-drawing.md))
and streaming
([J43](../../../../../jettison/docs/kanban/00-epics/geometry-and-ray-tracing/p6-ep-j43-geometry-streaming.md)),
with no change to Manifest's code and devenv's files already its. `hauler-a`, a cargo hauler 23 m
long of 77,584 triangles in three library materials (hull, cargo, engine), is made by
`scripts/make-demo-models.py` in Blender into `art/source/`, the source tree until the art
repository ([D-119](../../../decision-ledger.md#d-119)) exists; `manifest_cook` cooks that tree with
`jettison_cook` into the build tree (a 760 KB GLB and a 1.5 MB page file), `manifest_mod` stages its
models and materials, and the client's scene places the hauler before its camera. `client_smoke`
fails if a model falls back to the indexed path. Met: offscreen on the 5060 Ti the client draws it
by meshlets (3 pages streamed beside the pinned ones), from the staged directory and from the pack;
on lavapipe, which now has mesh shaders, by meshlets too, within 0.05 pixels of the 5060 Ti's frame,
and on the indexed path with `--no-meshlets`, 209 pixels apart by its levels of detail; every Debug
suite passes. The source tree is in the [art standards](../../../art-standards.md#the-trees).

**Must complete first:** Jettison's J40 and J43
