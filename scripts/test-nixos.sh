#!/usr/bin/env bash
# Boots a NixOS machine in a VM with services.manifest on the given bundle (nix/test.nix), as
# docs/server.md, "Host it on NixOS", sets it up. Needs KVM; the flake reads the files git tracks.
# test-nixos.sh <bundle.tar.gz>
set -euo pipefail
cd "$(dirname "$0")/.."

bundle="$(realpath "${1:?usage: test-nixos.sh <bundle.tar.gz>}")"
nix build --no-link --print-build-logs --impure \
  --expr "(builtins.getFlake \"git+file://$PWD\").lib.test /${bundle#/}"
