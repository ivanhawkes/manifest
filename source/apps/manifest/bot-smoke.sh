#!/usr/bin/env bash
# The bot client against the dedicated server, through a crash (about 30 s, most of it the players'
# 5 s timeout and the run after their reconnection): three players on their own tokens set
# their ships trading while the server logs a status line a second; the server is killed outright and
# started again on the same world and port, and the players reconnect and send again what they had not
# heard complete. The bot exits 0 only when every request it sent was answered, each player sent some,
# and the server's status lines name the sessions and the traffic sent them.
# bot-smoke.sh <manifest> <manifest-token> <manifest-bot> <content directory>
set -euo pipefail

work="$(mktemp -d)"
export XDG_STATE_HOME="$work/state"
server=
trap 'if [[ -n "$server" ]]; then kill -KILL "$server" 2>/dev/null || true; fi; rm -rf "$work"' EXIT

fail() {
  printf 'bot-smoke: %s\n' "$1" >&2
  cat "$work/server.log" "$work/bot.log" >&2 2>/dev/null || true
  exit 1
}

serve() {
  local started
  started="$(grep -c 'serving on' "$work/server.log" 2>/dev/null || true)"
  "$1" --content "$4" --scenario trading --serve --world "$work/world" --tokens "$work/tokens.yaml" \
    --key "$work/server-key" --port "$port" --flush-seconds 1 --snapshot-seconds 5 \
    --status-seconds 1 --backups "$work/backups" >> "$work/server.log" 2>&1 &
  server=$!
  for _ in $(seq 100); do
    [[ "$(grep -c 'serving on' "$work/server.log")" -gt "${started:-0}" ]] && break
    sleep 0.1
  done
}

for name in Ada Bea Cyd; do
  "$2" --tokens "$work/tokens.yaml" issue principal "Bot$name" --email "bot-$name@bots.invalid" >> "$work/bot.tokens"
done
public="$("$2" --key "$work/server-key" key)"
port=0
serve "$@"
port="$(sed -nE 's/.*serving on 127\.0\.0\.1:([0-9]+) .*/\1/p' "$work/server.log" | head -n 1)"
[[ -n "$port" ]] || fail 'the server did not start'

"$3" --content "$4" --scenario trading --server "127.0.0.1:$port" --key "$public" \
  --tokens "$work/bot.tokens" --seconds 25 --interval-ms 150 > "$work/bot.log" 2>&1 &
bot=$!
sleep 5
kill -KILL "$server"
wait "$server" 2>/dev/null || true
serve "$@"
grep -c 'serving on' "$work/server.log" | grep -qx 2 || fail 'the server did not start again'
wait "$bot" || fail "the bot exited $?"
kill -INT "$server"
wait "$server" || fail "the server exited $?"
server=

grep -q '3 players: every request answered' "$work/bot.log" || fail 'not every request was answered'
[[ "$(grep -cE 'player [0-9] \(Bot[A-Za-z]+\): [0-9]+ credits, [^;]*; [1-9][0-9]* sent' "$work/bot.log")" -eq 3 ]] \
  || fail 'a player sent nothing'
grep -qE 'player [0-9] .*[1-9][0-9]* reconnections' "$work/bot.log" || fail 'no player reconnected'
grep -qE 'status: step [0-9]+, .*, 3 sessions, ' "$work/server.log" || fail 'no status line named the sessions'
grep -qE 'status: .*, 3 sessions, .*, sent [0-9.]+ MiB \(([1-9]|0\.[1-9])' "$work/server.log" \
  || fail 'no status line counted the snapshots sent'
grep -F '[bot]' "$work/bot.log"
grep -m 1 -E 'status: .*, 3 sessions, ' "$work/server.log"
