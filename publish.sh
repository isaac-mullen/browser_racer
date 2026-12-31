#!/usr/bin/env bash
# Puts the game online, and later every change to it: the leaderboard on Cloudflare and
# the page on GitHub Pages. It also packs the file for itch.io. See README.md for what
# you need the first time.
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
gh auth status >/dev/null 2>&1 || stop 'Please log in to GitHub first: gh auth login'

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

step 'The page, on GitHub Pages'
if [ -t 0 ]; then
  echo "Everyone who opens the game can see the leaderboard's address: https://$host"
  read -rp 'Put the page online now? [y/N] ' answer
  [[ $answer == [yY]* ]] || stop 'The page has not gone online. To change the name in the address, see README.md.'
fi
# The branch gh-pages holds nothing but the packed page, always as a single commit.
source=$(git describe --always --dirty)
export GIT_INDEX_FILE=$PWD/build/pages.index
rm -f "$GIT_INDEX_FILE"
git --git-dir="$(git rev-parse --absolute-git-dir)" --work-tree=dist/github-pages add --all --force
commit=$(git commit-tree "$(git write-tree)" -m "The game as of $source")
unset GIT_INDEX_FILE
git push --quiet --force origin "$commit:refs/heads/gh-pages"

# GitHub may switch Pages on by itself when it sees a branch of that name.
shown() { gh api 'repos/{owner}/{repo}/pages' --jq .source.branch 2>/dev/null; }
show() { gh api 'repos/{owner}/{repo}/pages' --silent -X "$1" -f 'source[branch]=gh-pages' -f 'source[path]=/'; }
if ! branch=$(shown); then
  show POST || [ "$(shown)" = gh-pages ]
elif [ "$branch" != gh-pages ]; then
  show PUT
fi

page=$(node -p 'require("./package.json").homepage')
version=$(basename dist/github-pages/*/)
echo 'Waiting until GitHub shows it. The first time can take a few minutes.'
for ((i = 0; i < 60; i++)); do
  if [[ $(curl -fsS "$page" 2>/dev/null) == *"$version"* ]]; then
    printf '\nThe game is online:  %s\nFor itch.io, upload: %s\n' "$page" "$PWD/dist/browser-racer-itch.zip"
    exit
  fi
  sleep 5
done
stop "GitHub is still working on it. Look at $page in a few minutes."
