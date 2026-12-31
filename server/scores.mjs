// The leaderboards' storage: one SQLite table that holds each player's best time on each
// track. Times stay until someone deletes them. A second table holds one run for each track,
// the quickest one, to race against as a ghost.
//
// All times are kept in memory too, as Cloudflare counts every row that is read. They are read
// again every minute, so a row that you delete by hand is soon gone from the game as well.
// With thousands of rows that takes longer, to stay within the 5 million a day that are free.
const TOP = 100;    // how many of the fastest a board lists
const AROUND = 50;  // and how many on each side of whoever asks, if they are further down

const byTime = (a, b) => a.timeMs - b.timeMs || a.setAt - b.setAt || (a.player < b.player ? -1 : 1);

// `sql` runs one statement with the values for its question marks, and returns the rows.
export function openScores(sql) {
  sql(`
    CREATE TABLE IF NOT EXISTS scores (
      track   TEXT    NOT NULL,     -- the name of its file, without the .txt
      player  TEXT    NOT NULL,     -- random id that only this player's browser knows
      name    TEXT    NOT NULL,
      time_ms INTEGER NOT NULL,
      set_at  INTEGER NOT NULL,     -- decides ties: whoever got there first
      PRIMARY KEY (track, player)
    ) STRICT, WITHOUT ROWID`);
  sql(`
    CREATE TABLE IF NOT EXISTS ghosts (
      track     TEXT    NOT NULL PRIMARY KEY,
      player    TEXT    NOT NULL,   -- whose run it is
      time_ms   INTEGER NOT NULL,
      recording TEXT    NOT NULL    -- see src/recording.h
    ) STRICT`);
  let boards, readAgain = 0;        // the rows of each track, fastest first, and when to look again
  let ghosts;                       // the time of each track's ghost, if it has one

  function read(now) {
    if (now < readAgain) return;
    const rows = sql('SELECT track, player, name, time_ms AS timeMs, set_at AS setAt FROM scores').sort(byTime);
    boards = Map.groupBy(rows, ({ track }) => track);
    ghosts = new Map();
    for (const { track, player, timeMs } of sql('SELECT track, player, time_ms AS timeMs FROM ghosts')) {
      // Their own best is never slower than that, unless you deleted it. Then the ghost goes too.
      if (boards.get(track)?.some((row) => row.player === player && row.timeMs <= timeMs)) ghosts.set(track, timeMs);
      else sql('DELETE FROM ghosts WHERE track = ?', track);
    }
    readAgain = now + Math.max(60_000, rows.length * 25);
  }

  // A player goes by the same name on every board.
  function rename(player, name, now) {
    read(now);
    for (const [track, rows] of boards) {
      const row = rows.find((one) => one.player === player);
      if (!row || row.name === name) continue;
      sql('UPDATE scores SET name = ? WHERE track = ? AND player = ?', name, track, player);
      row.name = name;
    }
  }

  return {
    rename,
    board(track, player, now) {
      read(now);
      const all = boards.get(track) ?? [], you = all.findIndex((row) => row.player === player) + 1;     // 0 without a time
      // Player ids stay in here: anyone who knew one could race under that name.
      const places = (from, to) => all.slice(from, to).map(({ name, timeMs }, i) => ({ rank: from + i + 1, name, timeMs }));
      return {
        total: all.length, you, ghost: ghosts.get(track) ?? 0,
        rows: [...places(0, TOP), ...(you ? places(Math.max(TOP, you - 1 - AROUND), you + AROUND) : [])],
      };
    },
    // The run to race against on a track, or nothing if there is none.
    ghost(track, now) {
      read(now);
      return ghosts.has(track) ? sql('SELECT time_ms AS timeMs, recording FROM ghosts WHERE track = ?', track)[0] : undefined;
    },
    // A time only counts if it beats the player's best. The run becomes the ghost if it beats
    // the one before, which it replaces, or if there is none. So a track has a ghost from the
    // first run on, even if the times on its board are older than ghosts and have no run.
    // `record` gives the recording, and is only asked for one that is kept.
    save(track, player, name, timeMs, now, record) {
      rename(player, name, now);
      const all = boards.get(track) ?? [], before = all.find((row) => row.player === player);
      if (!before || timeMs < before.timeMs) {
        sql('INSERT OR REPLACE INTO scores (track, player, name, time_ms, set_at) VALUES (?, ?, ?, ?, ?)', track, player, name, timeMs, now);
        boards.set(track, [...all.filter((row) => row !== before), { player, name, timeMs, setAt: now }].sort(byTime));
      }
      if (timeMs >= (ghosts.get(track) ?? Infinity)) return;
      sql('INSERT OR REPLACE INTO ghosts (track, player, time_ms, recording) VALUES (?, ?, ?, ?)', track, player, timeMs, record());
      ghosts.set(track, timeMs);
    },
  };
}
