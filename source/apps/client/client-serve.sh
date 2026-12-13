#!/usr/bin/env bash
# Server play end to end (docs/client.md, "Server play"): a key, a principal's token and a server list
# written in a new directory, the dedicated server started on a new trading world and an ephemeral
# port, and the graphical client connected to it offscreen on lavapipe, which the engine's headless
# helper finds: no display, no window on any desktop. Driven by --run lines, the client founds the
# player's company and names its ship, reads the ship's name, buys a tote on the market screen and
# reads it held there. The server is stopped with SIGINT and started again on its world, and a second
# run of the client, given no server, connects to it from the server picker, its token saved in the
# player's list beside the pinned key, and reads the ship's name, the tote still held, and the control
# and the helm setting the first run changed, kept in Manifest's settings file; then takes
# the ship's helm, which shows the HUD over the flight predicted, and undocks it. An @<seconds>s line
# runs at the shown world's time, which is the server's once the flight is shown: those after the helm
# is taken run as it is shown, in order.
# It reads what the screens hold (the client's read), not pixels.
# Usage: client-serve.sh <manifest_client> <manifest> <manifest-token> <content directory>
#   <jettison>/scripts/lib/headless.sh
set -euo pipefail
client="$1"
manifest="$2"
token_cli="$3"
content="$4"
# shellcheck source=/dev/null
source "$5"
headless_use_lavapipe

work="$(mktemp -d)"
# Both programs' settings, saves and crash reports are the run's own, never the real home's.
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_STATE_HOME="$work/state"
server=
trap 'if [[ -n "$server" ]]; then kill -KILL "$server" 2>/dev/null || true; fi; rm -rf "$work"' EXIT

fail() {
  printf 'client-serve: %s\n' "$1" >&2
  for log in "$work"/*.log; do
    printf '== %s\n' "$log" >&2
    tail -n 60 "$log" >&2
  done
  exit 1
}

# Starts the server on the world and pins its key, at the port it took, in the player's server list,
# with the player's token for it saved there as the server picker saves it, the file theirs alone.
serve() {
  "$manifest" --content "$content" --scenario trading --serve --world "$work/world" \
    --tokens "$work/tokens.yaml" --key "$work/server-key" --port 0 --backups "$work/backups" \
    > "$work/server.log" 2>&1 &
  server=$!
  for _ in $(seq 100); do
    grep -q 'serving on 127.0.0.1:' "$work/server.log" && break
    sleep 0.1
  done
  port="$(sed -nE 's/.*serving on 127\.0\.0\.1:([0-9]+) .*/\1/p' "$work/server.log")"
  [[ -n "$port" ]] || fail 'the server did not start'
  mkdir -p "$work/config/manifest"
  (umask 077 && printf '%s\n' 'version: 1' 'servers:' "  - endpoint: 127.0.0.1:$port" \
    "    key: $public" '    name: Local' "    token: $(cat "$work/token")" \
    > "$work/config/manifest/servers.yaml")
}

stop() {
  kill -INT "$server"
  wait "$server" || fail "the server exited $?"
  server=
}

# The client, its arguments and --run lines given; its log is $work/<name>.log.
play() {
  local name="$1"
  shift
  env -u DISPLAY -u WAYLAND_DISPLAY "$client" --offscreen --gpu llvmpipe --no-sound "$@" > "$work/$name.log" 2>&1 \
    || fail "the client's $name run exited $?"
}

public="$("$token_cli" --key "$work/server-key" key)"
(umask 077 && "$token_cli" --tokens "$work/tokens.yaml" issue principal Ada --email ada@example.invalid > "$work/token")

serve
# A snapshot comes at most once a second, and the first after the founding has been seen to take
# four, so each read waits well past the answer.
play first --connect "127.0.0.1:$port" --token-file "$work/token" \
  --run '@2s found "Ada Freight" "Long Shot"' --run '@12s read company-name' \
  --run '@12s read ship-0' --run '@12s screen market' \
  --run '@12s press buy-0' --run '@18s read held-0' --run '@18s screen company' \
  --run "@18s screenshot $work/company.png" --run '@18s bind helm helm_view Key.B' \
  --run '@18s screen controls' --run '@18s press invertPitch-turn' --run '@19s quit'
grep -q 'company company-name: Ada Freight' "$work/first.log" || fail 'the company was not founded'
grep -q 'company ship-0: Long Shot$' "$work/first.log" || fail 'the ship is not shown by its name'
grep -q 'market held-0: 1$' "$work/first.log" || fail 'the tote bought is not held'
[[ -s "$work/company.png" ]] || fail 'no screenshot was written'
settings="$work/config/manifest/settings.yaml"
grep -q 'helm_view: Key.B$' "$settings" || fail 'a control bound is not kept in the settings'
grep -q 'invertPitch: true$' "$settings" || fail 'a helm setting is not kept in the settings'
[[ ! -e "$work/config/jettison" && ! -e "$work/data/jettison" && ! -e "$work/state/jettison" ]] \
  || fail "the client wrote to the engine's directories"
stop

serve
play second --run '@2s read server-0' --run '@2s press connect-0' --run '@10s read ship-0' \
  --run '@10s screen market' --run '@10s read held-0' --run '@10s screen controls' \
  --run '@10s read invertPitch' --run '@10s press rampSeconds-more' --run '@11s read bind-view-keyboard' \
  --run '@11s screen travel' \
  --run '@11s press take-helm' --run '@12s read helm-assist-on' --run '@12s read helm-speed' \
  --run '@12s press undock' --run '@12s quit'
grep -q 'servers server-0: Local$' "$work/second.log" || fail 'the picker does not list the saved server'
grep -q 'market held-0: 1$' "$work/second.log" || fail 'the tote is not held after the restart'
grep -q 'controls invertPitch: <span data-if="controls.invertPitch">on' "$work/second.log" \
  || fail 'the helm setting is not read again'
# Written again by the second run, whose shell writes only the bindings it read.
grep -q 'rampSeconds: 2.1$' "$settings" || fail 'the second run did not write its settings'
grep -q 'helm_view: Key.B$' "$settings" || fail 'the control bound is not read again'
grep -q 'controls bind-view-keyboard: B$' "$work/second.log" \
  || fail 'the controls screen does not show the control bound'
grep -q 'company ship-0: Long Shot$' "$work/second.log" || fail 'the ship lost its name in the restart'
grep -q 'travel helm-assist-on: Flight assist: on$' "$work/second.log" || fail 'the helm is not shown'
grep -qE 'travel helm-speed: [0-9]+\.[0-9]$' "$work/second.log" || fail 'the HUD reads no speed'
if grep -q 'usage: press' "$work/second.log"; then fail 'the HUD has no undock'; fi
if grep -qF "$(cat "$work/token")" "$work"/*.log; then fail 'a log holds the token'; fi
stop
