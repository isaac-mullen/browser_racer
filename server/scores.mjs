// The leaderboards' storage: one SQLite table that holds each player's best time on each
// track. Times stay until someone deletes them.
//
// All of it is kept in memory too, as Cloudflare counts every row that is read. It is read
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
  let boards, readAgain = 0;        // the rows of each track, fastest first, and when to look again

  function read(now) {
    if (now < readAgain) return;
    const rows = sql('SELECT track, player, name, time_ms AS timeMs, set_at AS setAt FROM scores').sort(byTime);
    boards = Map.groupBy(rows, ({ track }) => track);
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
        total: all.length, you,
        rows: [...places(0, TOP), ...(you ? places(Math.max(TOP, you - 1 - AROUND), you + AROUND) : [])],
      };
    },
    // Only a faster time counts.
    save(track, player, name, timeMs, now) {
      rename(player, name, now);
      const all = boards.get(track) ?? [], before = all.find((row) => row.player === player);
      if (before && before.timeMs <= timeMs) return;
      sql('INSERT OR REPLACE INTO scores (track, player, name, time_ms, set_at) VALUES (?, ?, ?, ?, ?)', track, player, name, timeMs, now);
      boards.set(track, [...all.filter((row) => row !== before), { player, name, timeMs, setAt: now }].sort(byTime));
    },
  };
}
