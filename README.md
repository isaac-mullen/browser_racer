# Daily Race

A small daily time trial for the browser. Everyone races the same track, the best
time counts, and at 00:00 UTC the leaderboard empties and a new track comes up.

## Run it

```sh
./setup.sh      # once: fetches the compiler and raylib, about 1.6 GB
./build.sh      # after changing anything in src/ or art/
npm start       # then open http://localhost:8080
npm test
```

This needs Node 24 or newer, git, curl and python3.

After changing `web/`, reload the page. After changing a track, the physics or the
server, or adding a file, restart the server.

## Try things out

- `?dev=1` shows a track menu and live sliders for the handling. To keep new values,
  copy them into `Tuning` in `src/sim.h` and rebuild.
- `?track=fast` loads a certain track and `?theme=ember` a certain look.

Runs made with `dev` or `track` are practice and never reach the leaderboard.

## Tracks

Each file in `tracks/` is one track:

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

`width` is the width of the road, 6 to 40 metres. Every other line is a point on its
centre line, in metres: x, then z, which grows to the right of someone looking along
x. The road curves smoothly through all of them, from the start at the first point to
the finish at the last. `cp` marks a checkpoint.

A third number is the height of the road there, and the ground rises and falls with it.
Height is only for show: the car handles the same everywhere. Where one point after
another says `bridge`, the road stands on pillars instead and can cross over other
parts of itself. Bridges get guard rails, so nobody falls off.

`scenery` says what the city looks like from the next point on: `city`, `forest` or
`plaza`. Lines with `train` or `river` draw a train line or a river from point to point:
x, z, and the height of the rails or the water. An empty line or a comment ends one, so
that another can begin. Nothing checks these for you: keep rivers under bridges, and
trains 8 metres above the road or 8.5 below it.

Every bridge needs a checkpoint. In a hairpin the checkpoint belongs at the tightest
spot, or it can be cut short.

`npm test` drives every track. It fails if one takes less than one minute or more than
two, if two parts of the road touch without a bridge and 8.5 metres of height between
them, or if driving straight across the city would be quicker than the road. The date
picks the track of the day, going through the files in alphabetical order.

## How it fits together

| Part | Where |
|---|---|
| Physics and track rules, no drawing | `src/sim.cpp` |
| Drawing, camera, themes | the rest of `src/`, with pictures in `art/` |
| Page, keys, results panel | `web/main.js`, `web/board.js` |
| Music and car sounds, all generated | `web/music.js`, `web/audio.js` |
| Web server and leaderboard rules | `server/server.mjs` |
| Leaderboard storage | `server/scores.mjs` |

The browser sends the keys that were pressed, not a time. The server drives the run
again with the same compiled physics and stores the time it gets, so nobody can simply
claim one. It cannot tell a person from a program that presses the keys perfectly.

The leaderboard is one SQLite table in one file, with one row per player: a nickname, a
random id and the best time. The first visit of a new day deletes the old rows. If the
track or the physics change during a day, a new board starts for that day.

## Launch it

The game needs one machine that is always on and keeps its disk, such as a small
rented server. Hosts that only serve files, or that start a fresh copy for every visit,
do not work, because the leaderboard is a file on the disk. Run one copy, not several.

1. Run `./build.sh`, then copy `server/`, `web/`, `tracks/`, `build/` and `package.json`
   to `/opt/race` on the machine. All it needs there is Node 24 or newer. The version a
   Linux system installs by itself is often older, so check with `node --version`.
   Install it for the whole system: a copy made by nvm sits in someone's home folder,
   where the service below cannot run it.
2. Save this as `/etc/systemd/system/race.service`, with the path that `which node`
   gives, then run `systemctl enable --now race`:

   ```ini
   [Unit]
   Description=Daily Race
   After=network.target

   [Service]
   WorkingDirectory=/opt/race
   ExecStart=/usr/bin/node server/server.mjs
   Environment=NODE_ENV=production DATABASE=/var/lib/race/scores.db
   StateDirectory=race
   DynamicUser=yes
   Restart=always

   [Install]
   WantedBy=multi-user.target
   ```

3. Put a web server with HTTPS in front. With [Caddy](https://caddyserver.com), this is
   the whole configuration:

   ```
   race.example.com {
       reverse_proxy 127.0.0.1:8080
   }
   ```

To update, copy the files again and run `systemctl restart race`. Scores stay.

| Setting | Meaning | Otherwise |
|---|---|---|
| `NODE_ENV=production` | only today's track can be downloaded | all tracks can |
| `DATABASE` | the leaderboard's file; keep it outside the game's folder | `data/scores.db` |
| `PORT`, `HOST` | where to listen; `HOST=0.0.0.0` lets other machines connect directly | `127.0.0.1:8080` |

`/api/today` answers as long as everything works, which makes it a good address for an
uptime check.

Names are free text, so someone should look at the board now and then. This removes one
while the game runs. It uses the database from the steps above and has to run as root:

```sh
node -e "new (require('node:sqlite').DatabaseSync)('/var/lib/race/scores.db')
  .prepare('DELETE FROM scores WHERE name = ?').run('Bad name')"
```
