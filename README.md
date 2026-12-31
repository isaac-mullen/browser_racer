# Browser Racer

A small time trial for the browser. Pick a track, race against the clock, and your best
time goes on that track's leaderboard, where it stays. The quickest run on each track can be
raced as a ghost.

The arrow keys or WASD drive, Space drifts, the left Shift key is nitrous and R starts
over. Backspace leads back to the menu, where ← and → choose a track, G turns the ghost on
or off and Space begins the countdown. Letting go of the gas is enough to slow down; ↓ or S
brakes harder and reverses.

## Run it on your computer

```sh
./setup.sh      # once: fetches the compiler and raylib, about 1.6 GB
./build.sh      # after changing anything in src/ or art/
npm start       # then open http://localhost:8080
npm test
```

This needs Node 24 or newer (`nvm use` picks one), git, curl and python3.

After changing `web/`, reload the page. After changing a track, the physics or the
server, or adding a file, restart the server.

`?track=shoreline` in the address opens the menu with that track chosen, and `?theme=ember`
shows every track in a certain look.

`?dev=1` only works on your own computer. It adds the tracks for practice from
`test/tracks/` to the menu and shows live sliders for the handling. Times made that way do
not count. To keep new values, copy them into `Tuning` in `src/sim.h` and rebuild.

## Put it online

The game is played on itch.io: <https://isaac-mullen.itch.io/browser-racer>. The page there
is nothing but files and cannot store times, so the leaderboard runs on Cloudflare, on its
free plan.

**The first time** you need two free accounts:

1. One at [dash.cloudflare.com/sign-up](https://dash.cloudflare.com/sign-up). It asks for no
   card. Confirm your email address with the link they send.
2. One at [itch.io](https://itch.io), with a project for the game: see below.

**Then, and after every change**, in a terminal:

```sh
./publish.sh
```

It builds and tests everything, puts the leaderboard on Cloudflare and waits until it
answers, asks once more, uploads the game to itch.io and waits until players get it. The
first time it also opens the browser so that you can log in to both. Your logins stay on
your computer and are never part of what goes online.

The leaderboard's address is brand new then, and it can take up to half an hour until your
computer finds it. The script waits for that. If it stops for any reason, just run it again:
that is always safe.

Cloudflare may ask for a `workers.dev` name, or make one from your email address. It
becomes part of the leaderboard's address, which everyone can see. To change it, open
*Workers & Pages* in the Cloudflare dashboard, select *Change* next to *Your subdomain*,
and run `./publish.sh` again.

### itch.io

The upload is done by [butler](https://itch.io/docs/butler/), itch.io's own tool, which
`./setup.sh` fetches. The project on itch.io needs these settings:

| Setting | Choice |
|---|---|
| Kind of project | HTML |
| Uploads | the one called *html5*, with *This file will be played in the browser* ticked, and no other |
| Embed options | *Click to launch in fullscreen*: it fills the window, while a frame in the page gets cut off on a small laptop |
| Mobile friendly | off, as the game needs a keyboard |
| Cover image | `promo/cover.png` |

The upload called *html5* only appears once `./publish.sh` has uploaded something. So the
first time, tick it while the script is waiting, delete any older upload and save the page.
Later uploads take its place by themselves. The title, the texts and the cover are only
ever changed on itch.io.

If the project's address on itch.io changes, change `homepage` in `package.json` as well.

### Look after the leaderboards

Times stay for good, so nothing tidies up the leaderboards but you. All of them are in one
table, `scores`, with one row for each player and track:

| Column | What it holds |
|---|---|
| `track` | the name of the track's file, such as `skyline` |
| `player` | a random id that only this player's browser knows |
| `name` | what the player calls themselves |
| `time_ms` | the best time, in milliseconds |
| `set_at` | when it was set, which decides ties |

To see it, open *Durable Objects* in the Cloudflare dashboard, select the one of
*browser-racer*, then *Data Studio*, and enter the name `leaderboard`. The game follows
within a minute of any change you make there.

- **Remove someone.** Names are free text, so have a look now and then:
  `DELETE FROM scores WHERE name = 'whoever'`
- **Start one board over**, for example after changing its track so much that the old times
  are no longer fair: `DELETE FROM scores WHERE track = 'skyline'`

A second table, `ghosts`, holds one run for each track, the quickest one. It looks after
itself: a track without a ghost takes the next run that someone finishes, then only a quicker
one replaces it, and no other run is ever kept. If you delete the time of whoever drove it,
the ghost goes too, and the next run brings a new one.

On your own computer, the same tables are in the file `data/scores.db`.

The tables belong to the names in `wrangler.jsonc`. If `browser-racer` or `Leaderboard`
changes there, the next `./publish.sh` starts with empty ones.

Only pages on itch.io may use the leaderboard. Any other address would have to be added to
`PAGES` in `wrangler.jsonc`.

`node server/check.mjs https://browser-racer.NAME.workers.dev` tells whether the leaderboard
is up and runs the same version as your files. To take it off the web, with all times on it,
run `npx wrangler delete`. The game itself comes off the web in the project's settings on
itch.io.

## How it is protected

- **Times cannot be claimed.** The page sends the keys that were pressed, and the
  leaderboard drives the run again with the same compiled physics. The time it gets is the
  one that counts. A ghost only tells where the car was and not which keys were pressed, so
  it cannot simply be handed in again under another name.
- **Nothing a player types can run.** Names are only ever shown as text, and the page
  refuses every script that is not its own or itch.io's.
- **The leaderboard only answers the game's own pages**, checks everything it is sent,
  takes no more than 52 kB at a time, and 100 requests or 20 runs a minute from one address.
- **There are no secrets in here**, and nothing to log in to in the game.
- **It keeps very little:** a nickname, a random id and the best time on each track, and one
  run for each track, the quickest. Addresses are only counted in memory, for a minute. The game
  sets no cookies.

What it cannot do:

- It cannot tell a person from a program that presses the keys perfectly.
- Names are not reserved, so two players can use the same one. There is nothing to log in
  to either, so someone with patience can fill a board with made-up players. You can delete
  them as described above.
- On itch.io all games share one storage in the browser, so another game there could read
  a player's random id and race under that name.
- The free plan answers 100,000 requests and reads 5 million rows a day. A lap takes one or
  two requests, and getting a ghost another. If that is ever used up, the leaderboard cannot be
  reached for the rest of that day. No time is lost, it never costs money, and the game goes
  on without it.

## Tracks

Each file in `tracks/` is one track. All of them are in the menu, which gets a card for
every file by itself. A leaderboard and a ghost also come by themselves, with the first lap
that someone finishes. The files in `test/tracks/` are only for practice on your own computer.

To add one:

1. Put its file into `tracks/`, as described below. The file's name is the track's name, in
   the game as well as on the leaderboard, so it should not change later.
2. Give it a line in `STYLES` at the top of `web/menu.js`: its place in the menu, its song
   and its look. Without one it comes last, looks like Skyline and plays the arcade beat.
3. Put a picture of 240 × 120 pixels for its card into `web/pictures/`.
4. Run `npm test`. It says which number to add to `LAPS` in `test/sim.test.mjs`.

```
# Lines like this are comments.
width 14
0 0
170 0
194.2 3.0 cp
205.8 6.6
scenery forest
260 24 4 bridge
330 47 12.5 bridge cp
400 70 4 bridge
520 110
train 330 -200 1
train 330 300 1
```

`width` is the width of the road, 6 to 40 metres. A line of numbers is a point on its
centre line, in metres: x, then z, which grows to the right of someone looking along
x. The road curves smoothly through all of them, from the start at the first point to
the finish at the last. `cp` marks a checkpoint.

A third number is the height of the road there, and the ground rises and falls with it.
Height is only for show: the car handles the same everywhere. Where one point after
another says `bridge`, the road stands on pillars instead and can cross over other
parts of itself. Where they say `tunnel`, it runs inside the rock. Nobody can leave
either of them sideways.

These lines count from the next point on:

- `scenery` says what lies along the road: `city`, `forest` or `plaza` in town, `ruins` in
  a town that has been abandoned, and `mountain` or `woods` outside it.
- `rails` puts up guard rails: `left`, `right`, `both` or `none`. A number after that is
  how many metres from the kerb they stand, as in `rails both 4`.

A line that says `snow` puts snow everywhere but on the road, freezes the rivers and lets it
snow through the whole race. The pictures for that are in `art/winter.png`, which has the
same layout as `art/sprites.png`.

Lines with `train`, `river` or `sea` draw a train line, a river or a shore from point to
point: x, z, and the height of the rails or the water. The sea is to the right of its
shore, and a shore that ends where it begins is an island. An empty line or a comment ends
one, so that another can begin. Nothing checks these for you: keep water under bridges,
and trains 8 metres above the road or 8.5 below it.

After the main road come its branches, each a way of its own that a driver may take:

```
branch 11 dirt
600 110
650 112
740 150
850 110
```

The number is its width, and `dirt` makes it a dirt road, which is slower. The points
that follow lead from one point of the main road to a later one, so the first and the last
have to be the same as there. Let the two run side by side for the first metres, and keep
rails away from where they part and meet.

Every bridge and tunnel needs a checkpoint, and none can be on a branch or beside one. In
a hairpin the checkpoint belongs at the tightest spot, or it can be cut short.

`npm test` drives every track, by every way. It fails if that takes less than one minute
or more than two, if a branch saves nothing or more than three seconds, if two parts of the
road touch without a bridge or a tunnel and 8.5 metres of height between them, or if
driving straight across country would be quicker than the road.

Which track plays which song is in `STYLES` in `web/menu.js`. The songs are `web/music.js`,
the arcade beat, `web/music-coast.js` and `web/music-frost.js`, and `web/music-worker.js`
lists them. The notes, drums and the loudness of each part are at the top of each file.

A changed track or changed physics keep the times on the leaderboards. As those may not be
fair any more, `npm test` fails when a lap takes longer or shorter than before, and says what
to do about it. The ghost stays as well. It still fits when only the handling has changed, but
if you move the road, it goes on driving where that used to be until you start the board over.
Players who still have an old page open are asked to reload it.

## How it fits together

| Part | Where |
|---|---|
| Physics and track rules, no drawing | `src/sim.cpp` |
| The ghost, and what is recorded of a run for it | `src/ghost.cpp`, `src/recording.h` |
| Drawing, camera, themes | the rest of `src/`, with pictures in `art/` |
| Page, keys and the race itself | `web/main.js` |
| Menu, and which track has which song and look | `web/menu.js` |
| Leaderboards on the page, best runs, the player's name | `web/board.js` |
| The box for the ghost, and getting its run | `web/ghost.js` |
| Car sounds, all generated | `web/audio.js` |
| Songs, all generated | `web/music.js`, `web/music-coast.js`, `web/music-frost.js`, all made with `web/synth.js` |
| Leaderboard rules and storage | `server/leaderboard.mjs`, `server/scores.mjs` |
| The leaderboard on Cloudflare | `server/worker.mjs`, `wrangler.jsonc` |
| The game and leaderboard on your computer | `server/server.mjs` |
| What goes to itch.io | `pack.mjs` |

All leaderboards are one SQLite table with one row per player and track, and the ghosts are
another with one row per track. On your computer both are in the file `data/scores.db`. On
Cloudflare they belong to a Durable Object, a tiny server with a disk of its own, which keeps
them through restarts and updates. `npm test` runs the same checks on both, the second in
Cloudflare's own engine once `npm ci` has fetched it.
