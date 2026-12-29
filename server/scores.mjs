// The leaderboard's storage: one SQLite table that holds each player's best time in
// each race. A race is one day's track, so every day starts with an empty board and the
// rows of earlier days are deleted.
//
// The board of the running race is kept in memory too, as Cloudflare counts every row
// that is read. It is read again every minute, so a row that you delete by hand is soon
// gone from the game as well.
const TOP = 100;    // how many of the fastest the board lists
const AROUND = 50;  // and how many on each side of whoever asks, if they are further down
const REREAD_MS = 60_000;

const byTime = (a, b) => a.timeMs - b.timeMs || a.setAt - b.setAt || (a.player < b.player ? -1 : 1);

// `sql` runs one statement with the values for its question marks, and returns the rows.
export function openScores(sql) {
  sql(`
    CREATE TABLE IF NOT EXISTS scores (
      race    TEXT    NOT NULL,     -- begins with the date, see web/today.js
      player  TEXT    NOT NULL,     -- random id that only this player's browser knows
      name    TEXT    NOT NULL,
      time_ms INTEGER NOT NULL,
      set_at  INTEGER NOT NULL,     -- decides ties: whoever got there first
      PRIMARY KEY (race, player)
    ) STRICT, WITHOUT ROWID`);
  let race, rows, readAt;

  function read(current, now) {
    if (race === current && now - readAt < REREAD_MS) return;
    const day = current.slice(0, 10);
    if (race !== current) sql('DELETE FROM scores WHERE race < ?', day);
    rows = sql('SELECT player, name, time_ms AS timeMs, set_at AS setAt FROM scores WHERE race = ?', current).sort(byTime);
    race = current;
    readAt = now;
  }

  return {
    board(current, player, now) {
      read(current, now);
      // Player ids stay in here: anyone who knew one could race under that name.
      const places = (from, to) => rows.slice(from, to).map(({ name, timeMs }, i) => ({ rank: from + i + 1, name, timeMs }));
      const you = rows.findIndex((row) => row.player === player) + 1;      // 0 without a time
      return {
        total: rows.length, you,
        rows: [...places(0, TOP), ...(you ? places(Math.max(TOP, you - 1 - AROUND), you + AROUND) : [])],
      };
    },
    // Only a faster time counts. A slower one can still change the name, which is how
    // players rename themselves.
    save(current, player, name, timeMs, now) {
      read(current, now);
      const before = rows.find((row) => row.player === player);
      const row = before && before.timeMs <= timeMs ? { ...before, name } : { player, name, timeMs, setAt: now };
      if (before && before.name === row.name && before.timeMs === row.timeMs) return;
      sql('INSERT OR REPLACE INTO scores (race, player, name, time_ms, set_at) VALUES (?, ?, ?, ?, ?)',
        current, player, name, row.timeMs, row.setAt);
      rows = [...rows.filter((other) => other !== before), row].sort(byTime);
    },
  };
}
