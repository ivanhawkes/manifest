#!/usr/bin/env bash
# The Discord endpoint's socket (docs/server.md, "Join from Discord"): it listens where its settings say,
# and refuses before any signature is checked a request of another method, of another target, with no
# stated length, chunked, past its bounds or not ASCII, and one unsigned; and a client past its requests
# a minute. discord-smoke.sh <manifest-discord>
set -euo pipefail

work="$(mktemp -d)"
endpoint=
cleanup() {
  [[ -n "$endpoint" ]] && kill "$endpoint" 2> /dev/null || true
  rm -rf "$work"
}
trap cleanup EXIT
fail() {
  echo "discord-smoke: $*" >&2
  [[ -f "$work/log" ]] && cat "$work/log" >&2
  exit 1
}

cat > "$work/discord.yaml" << 'EOF'
version: 1
port: 0
publicKey: 3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c
guild: "290926798626357999"
role: "539082325061836999"
EOF
"$1" --settings "$work/discord.yaml" --tokens "$work/accounts/tokens" > "$work/log" 2>&1 &
endpoint=$!
port=
for _ in $(seq 50); do
  port="$(sed -nE 's/.*listening on 127\.0\.0\.1 port ([0-9]+)$/\1/p' "$work/log")"
  [[ -n "$port" ]] && break
  sleep 0.1
done
[[ -n "$port" ]] || fail 'it never listened'
url="http://127.0.0.1:$port/interactions"

# Sixteen connections at once, each idle: a seventeenth is closed unanswered, and after their five
# seconds the idle ones are closed and the endpoint answers again.
idle=()
for _ in $(seq 16); do
  exec {fd}<> "/dev/tcp/127.0.0.1/$port"
  printf 'POST /interactions HTTP/1.1\r\n' >&"$fd"
  idle+=("$fd")
done
sleep 0.5
[[ "$(curl -s -o /dev/null -w '%{http_code}' -d '{}' "$url" || true)" == 000 ]] ||
  fail 'a seventeenth connection was answered'
sleep 5
timed_out="$(head -n 1 <&"${idle[0]}")"
[[ "$timed_out" == *' 408 '* ]] || fail "an idle connection was answered $timed_out"
for fd in "${idle[@]}"; do exec {fd}<&-; done

expect() {
  local want="$1" got
  shift
  got="$(curl -s -o /dev/null -w '%{http_code}' "$@")"
  [[ "$got" == "$want" ]] || fail "curl $* answered $got, not $want"
}

expect 405 "$url"
expect 404 -d '{}' "http://127.0.0.1:$port/other"
expect 401 -d '{"type":1}' "$url"
expect 401 -d '{"type":1}' -H 'X-Signature-Ed25519: 00' -H 'X-Signature-Timestamp: 1' "$url"
expect 400 -d '{}' -H 'Transfer-Encoding: chunked' "$url"
expect 400 -d '{}' -H $'X-Name: caf\xc3\xa9' "$url"
head -c 32769 /dev/zero > "$work/large"
expect 413 --data-binary "@$work/large" "$url"
expect 431 -d '{}' -H "X-Long: $(head -c 9000 /dev/zero | tr '\0' a)" "$url"
# No stated length: written by hand, since curl always states one.
reply="$(exec 3<> "/dev/tcp/127.0.0.1/$port" && printf 'POST /interactions HTTP/1.1\r\nHost: x\r\n\r\n' >&3 &&
  head -n 1 <&3)"
[[ "$reply" == *' 411 '* ]] || fail "a request with no length was answered $reply"

# Thirty requests a minute from one address, counted from those that reach the target: past them, 429.
for _ in $(seq 28); do
  expect 401 -d '{"type":1}' "$url"
done
expect 429 -d '{"type":1}' "$url"
kill -0 "$endpoint" || fail 'it stopped'
grep -q 'token' "$work/log" && fail 'the log names a token'
echo 'discord-smoke: passed'
