#!/usr/bin/env bash
#
# What the smoke scripts that start a server share, sourced once the script's name is in smoke: a
# scratch directory, work, removed when the script exits, and with it the server whose process ID is in
# server, killed if it still runs; fail, which says why the run failed, shows the logs under work
# (*.log) and exits 1; and await_line, which waits for a server's line.

work="$(mktemp -d)"
server=
trap 'if [[ -n "$server" ]]; then kill -KILL "$server" 2>/dev/null || true; fi; rm -rf "$work"' EXIT

fail() {
  printf '%s: %s\n' "$smoke" "$*" >&2
  cat "$work"/*.log >&2 2>/dev/null || true
  exit 1
}

# Waits up to ten seconds for a line of the file that matches the extended pattern; false if none came.
await_line() {
  local _
  for _ in $(seq 100); do
    grep -qE "$1" "$2" 2>/dev/null && return 0
    sleep 0.1
  done
  return 1
}
