import assert from 'node:assert/strict';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import { after, test } from 'node:test';
import { createRaceServer } from '../server/server.mjs';
import { drive, newSim } from './autopilot.mjs';

const DAY = 24 * 60 * 60 * 1000;
const folder = mkdtempSync(join(tmpdir(), 'race-'));
after(() => rmSync(folder, { recursive: true }));
let files = 0;

const id = (n) => n.toString(16).padStart(32, '0');
const base64 = (inputs) => Buffer.from(inputs).toString('base64');

// A server on a spare port, with its own database and a clock the test can move.
async function serve(t, options = {}) {
  const clock = { now: Date.UTC(2026, 0, 5, 12) };
  const database = join(folder, `${++files}.db`);
  const server = await createRaceServer({ now: () => clock.now, database, production: false, ...options });
  await new Promise((ready) => server.listen(0, '127.0.0.1', ready));
  const url = `http://127.0.0.1:${server.address().port}`;
  const stop = () => new Promise((stopped) => { server.close(stopped); server.closeAllConnections(); });
  t.after(stop);

  const get = async (path, headers) => (await fetch(url + path, { headers })).json();
  const { race, track } = await get('/api/today');
  const sim = await newSim(await (await fetch(`${url}/tracks/${track}.txt`)).text());
  return {
    clock, database, url, stop, get, race, track,
    lap: (pace) => drive(sim, { pace }),
    board: (player) => get('/api/leaderboard', player ? { 'x-player': id(player) } : {}),
    async submit(player, lap, name = `P${player}`, extra = {}, headers = {}) {
      const body = JSON.stringify({ race, player: id(player), name, inputs: base64(lap.inputs), ...extra });
      const response = await fetch(url + '/api/scores', { method: 'POST', body, headers });
      return { status: response.status, ...await response.json() };
    },
  };
}

test('the server drives the run again and ranks the time it gets', async (t) => {
  const server = await serve(t), lap = server.lap(0.9);
  assert.deepEqual(await server.board(1), { race: server.race, total: 0, top: [], you: null });
  assert.deepEqual(await server.submit(1, lap, 'Ann'), {
    status: 200, race: server.race, timeMs: lap.timeMs, total: 1,
    top: [{ name: 'Ann', timeMs: lap.timeMs }], you: { name: 'Ann', timeMs: lap.timeMs, rank: 1 },
  });
});

test('only a faster run counts, and a slower one still changes the name', async (t) => {
  const server = await serve(t), slow = server.lap(0.6), fast = server.lap(0.9), middle = server.lap(0.75);
  assert.ok(fast.timeMs < middle.timeMs && middle.timeMs < slow.timeMs);
  await server.submit(1, slow);
  assert.equal((await server.submit(1, fast)).you.timeMs, fast.timeMs);
  const answer = await server.submit(1, middle, 'New name');
  assert.equal(answer.timeMs, middle.timeMs);
  assert.deepEqual(answer.you, { name: 'New name', timeMs: fast.timeMs, rank: 1 });
  assert.equal(answer.total, 1);
});

test('equal times rank by who was first, even after driving it again', async (t) => {
  const server = await serve(t), lap = server.lap(0.9);
  for (const player of [3, 1, 2]) {
    await server.submit(player, lap);
    server.clock.now += 1000;
  }
  await server.submit(3, lap);
  const ranks = await Promise.all([1, 2, 3].map(async (player) => (await server.board(player)).you.rank));
  assert.deepEqual(ranks, [2, 3, 1]);
});

test('the board shows the ten fastest, your own rank, and nobody\'s id', async (t) => {
  const server = await serve(t);
  const laps = Array.from({ length: 12 }, (_, i) => server.lap(0.5 + i * 0.035));
  for (const [i, lap] of laps.entries()) assert.equal((await server.submit(i + 1, lap)).status, 200);
  const board = await server.board(1), fastest = laps.map((lap) => lap.timeMs).sort((a, b) => a - b);
  assert.equal(board.total, 12);
  assert.deepEqual(board.top.map((row) => row.timeMs), fastest.slice(0, 10));
  assert.equal(board.you.rank, fastest.indexOf(laps[0].timeMs) + 1);
  assert.doesNotMatch(JSON.stringify(board), /0{20}/);
  assert.equal((await server.board()).you, null);
});

test('runs that prove nothing are refused and leave no trace', async (t) => {
  const server = await serve(t), lap = server.lap(0.9);
  const inputs = (list) => server.submit(1, { inputs: list });
  assert.equal((await inputs(lap.inputs.slice(0, -1))).status, 422, 'stops short of the finish');
  assert.equal((await inputs([...lap.inputs, 4])).status, 422, 'goes on after it');
  assert.equal((await inputs([])).status, 422);
  assert.equal((await inputs(new Uint8Array(21_601).fill(4))).status, 422, 'over three minutes');
  assert.equal((await inputs(new Uint8Array(40_000))).status, 413);
  for (const extra of [{ inputs: undefined }, { inputs: { a: 1 } }]) assert.equal((await server.submit(1, lap, 'A', extra)).status, 422);
  for (const player of [undefined, 7, 'short', id(1) + '0', id(1).replace('0', 'x')])
    assert.equal((await server.submit(1, lap, 'A', { player })).status, 400);
  assert.equal((await server.submit(1, lap, 'A', { race: '2026-01-05 something else' })).status, 409);
  for (const body of ['', '{', 'null', '[]', '7'])
    assert.ok([400, 409].includes((await fetch(server.url + '/api/scores', { method: 'POST', body })).status), body);
  assert.equal((await server.board(1)).total, 0);
  assert.equal((await server.submit(1, lap)).status, 200, 'and a good run still works');
});

test('names keep any language but nothing invisible, and never run long', async (t) => {
  const server = await serve(t), lap = server.lap(0.9);
  for (const [sent, kept] of [
    ['  Zoë \t\n  Ünal ', 'Zoë Ünal'], ['레이서 🏎️', '레이서 🏎️'], ['a\u202Eb\u200B\u0000c', 'a b c'],
    ['<b>&amp;</b>', '<b>&amp;</b>'], ['x'.repeat(99), 'x'.repeat(16)], ['😀'.repeat(20), '😀'.repeat(16)],
    ['\u200B \u3000', 'Racer'], ['', 'Racer'], [undefined, 'Racer'], [42, '42'], ["'); DROP TABLE scores;--", "'); DROP TABLE s"],
  ]) assert.equal((await server.submit(1, lap, 'A', { name: sent })).you.name, kept);
});

test('scores survive a restart', async (t) => {
  const first = await serve(t);
  await first.submit(1, first.lap(0.9), 'Ann');
  const board = await first.board(1);
  await first.stop();
  const second = await serve(t, { database: first.database });
  assert.equal(board.total, 1);
  assert.deepEqual(await second.board(1), board);
});

test('at midnight UTC the track changes, the board empties and late runs are refused', async (t) => {
  const server = await serve(t), lap = server.lap(0.9);
  server.clock.now = Date.UTC(2026, 0, 5, 23, 59, 59, 999);
  assert.equal((await server.submit(1, lap)).status, 200);
  assert.equal((await server.get('/api/today')).msLeft, 1);

  server.clock.now += 1;
  const today = await server.get('/api/today');
  assert.equal(today.day, '2026-01-06');
  assert.equal(today.msLeft, DAY);
  assert.notEqual(today.track, server.track);
  assert.deepEqual(await server.board(1), { race: today.race, total: 0, top: [], you: null });
  assert.equal((await server.submit(1, lap)).status, 409);
  assert.equal((await server.submit(1, lap, 'A', { race: today.race })).status, 422, 'yesterday\'s run on today\'s track');

  const file = new DatabaseSync(server.database);
  assert.equal(file.prepare('SELECT count(*) AS rows FROM scores').get().rows, 0, 'the old rows are gone');
  file.close();
});

test('in production only today\'s track can be fetched', async (t) => {
  const server = await serve(t, { production: true }), open = await serve(t);
  const { tracks } = await open.get('/api/today');
  assert.ok(tracks.length > 1);
  assert.equal((await server.get('/api/today')).tracks, undefined);
  for (const track of tracks) {
    const status = async (url) => (await fetch(`${url}/tracks/${track}.txt`)).status;
    assert.equal(await status(open.url), 200);
    assert.equal(await status(server.url), track === server.track ? 200 : 404);
  }
});

test('files are compressed, and not sent again while they are unchanged', async (t) => {
  const { url } = await serve(t);
  const page = await fetch(url + '/game.wasm');
  assert.equal(page.headers.get('content-encoding'), 'gzip');
  assert.equal(page.headers.get('content-type'), 'application/wasm');
  assert.ok((await page.arrayBuffer()).byteLength > 100_000);
  const plain = await fetch(url + '/', { headers: { 'accept-encoding': 'identity' } });
  assert.equal(plain.headers.get('content-encoding'), null);
  assert.match(await plain.text(), /<canvas/);
  // Some proxies mark the tag as weak on the way.
  for (const tag of [page.headers.get('etag'), 'W/' + page.headers.get('etag')])
    assert.equal((await fetch(url + '/game.wasm', { headers: { 'if-none-match': tag } })).status, 304);
});

test('nothing outside the game is served', async (t) => {
  const { url } = await serve(t);
  for (const path of ['/server/server.mjs', '/..%2fserver/server.mjs', '/data/scores.db', '/tracks/', '/tracks/none.txt', '/%', '//', '/api/scores'])
    assert.equal((await fetch(url + path)).status, 404, path);
  assert.equal((await fetch(url + '/', { method: 'POST' })).status, 405);
});

test('one address can only send so many runs a minute', async (t) => {
  const server = await serve(t), lap = server.lap(0.9);
  const send = async (from) => (await server.submit(1, { inputs: [] }, 'A', {}, { 'x-forwarded-for': `${from}, 10.0.0.1` })).status;
  const answers = await Promise.all(Array.from({ length: 110 }, () => send('203.0.113.7')));
  assert.equal(answers.filter((status) => status === 422).length, 100);
  assert.equal(answers.filter((status) => status === 429).length, 10);
  assert.equal(await send('203.0.113.8'), 422, 'others can carry on');
  assert.equal((await server.submit(2, lap)).status, 200);
});
