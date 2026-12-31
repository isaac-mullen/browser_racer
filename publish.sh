#!/usr/bin/env bash
# Puts the game online, and later every change to it: the leaderboard on Cloudflare and
# the game on itch.io. See README.md for what you need the first time.
set -euo pipefail
cd "$(dirname "$0")"

step() { printf '\n== %s\n' "$1"; }
stop() { printf '\n%s\n' "$1" >&2; exit 1; }

# If the usual Node is too old, the newest one that nvm has may do.
recent() { node -e 'process.exitCode = parseInt(process.versions.node) < 24 ? 1 : 0' 2>/dev/null; }
if ! recent; then
  newest=$(ls -d "${NVM_DIR:-$HOME/.nvm}"/versions/node/v*/bin 2>/dev/null | sort -V | tail -1) || true
  [ -z "$newest" ] || PATH="$newest:$PATH"
fi
recent || stop 'This needs Node 24 or newer. With nvm: nvm install 26'

page=$(node -p 'require("./package.json").homepage')
[[ $page =~ ^https://([a-z0-9_-]+)\.itch\.io/([a-z0-9_-]+)$ ]] || stop "homepage in package.json should be the game's address on itch.io, not $page"
target=${BASH_REMATCH[1]}/${BASH_REMATCH[2]}:html5
butler=third_party/butler/butler
[ -x "$butler" ] || stop 'Run ./setup.sh first: it fetches butler, which uploads to itch.io.'
# Without a terminal, this only says whether there is a login already.
if ! "$butler" login </dev/null >/dev/null 2>&1; then
  [ -t 0 ] || stop "Please log in to itch.io first, in a terminal: $butler login"
  "$butler" login
fi

step 'Building and testing'
npm ci --ignore-scripts --no-audit --no-fund --loglevel=error
./build.sh
npm test >build/test.log 2>&1 || { tail -40 build/test.log; stop 'A test failed, so nothing has gone online.'; }
echo 'Everything works.'

step 'The leaderboard, on Cloudflare'
export WRANGLER_SEND_METRICS=false WRANGLER_HIDE_BANNER=true WRANGLER_OUTPUT_FILE_PATH=$PWD/build/deployed.json
wrangler() { node_modules/.bin/wrangler "$@"; }
if ! wrangler whoami --json >/dev/null 2>&1; then
  echo 'Log in to your Cloudflare account in the browser, and compare the code it shows with this one.'
  wrangler login --device
  echo
  echo 'If you are asked for a workers.dev name: it becomes part of an address that everyone can see.'
fi
rm -f "$WRANGLER_OUTPUT_FILE_PATH"
wrangler deploy
host=$(grep -oE 'browser-racer\.[a-z0-9-]+\.workers\.dev' "$WRANGLER_OUTPUT_FILE_PATH" | head -1) ||
  stop 'Cloudflare did not say where the leaderboard is.'
echo 'Waiting until it answers. The first time, that can take up to half an hour.'
node server/check.mjs "https://$host"

step 'Packing'
node pack.mjs "https://$host"

version=$(basename dist/*/)

step 'The game, on itch.io'
if [ -t 0 ]; then
  echo "Everyone who opens the game can see the leaderboard's address: https://$host"
  read -rp "Upload it to $page now? [y/N] " answer
  [[ $answer == [yY]* ]] || stop 'The game on itch.io has not changed.'
fi
"$butler" push --if-changed --userversion "$version" dist "$target"

# The game runs in a frame, whose address is on its page and changes with every upload. After
# an upload that is missing until the first visitor's browser asks for it, so this does.
shown() {
  local html load frame
  html=$(curl -fsS -m 20 "$page")
  load=$(grep -oE '"load_url":"[^"]+' <<<"$html" | cut -d'"' -f4 | tr -d '\\') || true
  [[ $load != "$page"/* ]] || curl -fsS -m 20 "$load" >/dev/null
  frame=$(grep -oE 'https://html[a-z-]*\.itch\.zone/html/[^"&]+' <<<"$html" | head -1) || return
  curl -fsS -m 20 "$frame" | grep -q "$version/main.js"
}
echo 'Waiting until players get it.'
for ((i = 0; i < 60; i++)); do
  if shown 2>/dev/null; then
    printf '\nThe game is online: %s\n' "$page"
    exit
  fi
  [ "$i" != 6 ] || echo 'If this is the first upload with this script, choose it on the page now: see "itch.io" in README.md.'
  sleep 5
done
stop "It is uploaded, but $page does not show it yet. See \"itch.io\" in README.md, or look again in a few minutes."
