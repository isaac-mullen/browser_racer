// The leaderboard's storage: one SQLite table in one file, holding each player's
// best time in each race. A race is one day's track, so every day starts with an
// empty board and the rows of earlier days are deleted.
import { mkdirSync } from 'node:fs';
import { dirname } from 'node:path';
import { DatabaseSync } from 'node:sqlite';

const TOP = 10;     // how many places the board shows

export function openScores(file) {
  mkdirSync(dirname(file), { recursive: true });
  // If something else is using the file, such as you taking a look, wait for it.
  const db = new DatabaseSync(file, { timeout: 3000 });
  // A write-ahead log keeps the file in good order through a crash or power cut.
  db.exec(`
    PRAGMA journal_mode = WAL;
    PRAGMA synchronous = NORMAL;
    CREATE TABLE IF NOT EXISTS scores (
      race    TEXT    NOT NULL,     -- begins with the date, see today() in server.mjs
      player  TEXT    NOT NULL,     -- random id that only this player's browser knows
      name    TEXT    NOT NULL,
      time_ms INTEGER NOT NULL,
      set_at  INTEGER NOT NULL,     -- decides ties: whoever got there first
      PRIMARY KEY (race, player)
    ) STRICT, WITHOUT ROWID;
    CREATE INDEX IF NOT EXISTS by_time ON scores (race, time_ms, set_at, player);
  `);

  // A slower time still updates the name, which is how players rename themselves.
  const save = db.prepare(`
    INSERT INTO scores (race, player, name, time_ms, set_at) VALUES (?, ?, ?, ?, ?)
    ON CONFLICT DO UPDATE SET
      name = excluded.name,
      time_ms = min(time_ms, excluded.time_ms),
      set_at = iif(excluded.time_ms < time_ms, excluded.set_at, set_at)`);
  const top = db.prepare(`
    SELECT name, time_ms AS timeMs FROM scores WHERE race = ? ORDER BY time_ms, set_at, player LIMIT ${TOP}`);
  const total = db.prepare('SELECT count(*) AS total FROM scores WHERE race = ?');
  const own = db.prepare(`
    SELECT name, time_ms AS timeMs, 1 + (
      SELECT count(*) FROM scores AS ahead WHERE ahead.race = mine.race
        AND (ahead.time_ms, ahead.set_at, ahead.player) < (mine.time_ms, mine.set_at, mine.player)
    ) AS rank FROM scores AS mine WHERE race = ? AND player = ?`);
  const forget = db.prepare('DELETE FROM scores WHERE race < ?');

  return {
    save(race, player, name, timeMs, at) { save.run(race, player, name, timeMs, at); },
    // Player ids stay in here: anyone who knew one could race under that name.
    board(race, player) {
      return { total: total.get(race).total, top: top.all(race), you: own.get(race, player) ?? null };
    },
    forgetBefore(day) { forget.run(day); },
    close() { db.close(); },
  };
}
