// The leaderboards, asked the same things twice: once as they run on your own computer and
// once in the engine that Cloudflare uses, if wrangler is installed (npm ci).
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { existsSync, mkdtempSync, rmSync } from 'node:fs';
import { request } from 'node:http';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import { after, test } from 'node:test';
import { fileURLToPath } from 'node:url';
import { openSim, readTracks } from '../server/files.mjs';
import { createLeaderboard } from '../server/leaderboard.mjs';
import { openScores } from '../server/scores.mjs';
import { createGameServer } from '../server/server.mjs';
import { drive, newSim } from './autopilot.mjs';

const SECOND = 1000, MINUTE = 60 * SECOND, HOUR = 60 * MINUTE, YEAR = 365 * 24 * HOUR;
const PAGE = 'https://html-classic.itch.zone';      // one of those in wrangler.jsonc
const tracks = readTracks(), practice = readTracks('test/tracks/');
const folder = mkdtempSync(join(tmpdir(), 'racer-'));
after(() => rmSync(folder, { recursive: true, force: true }));

const id = (n) => n.toString(16).padStart(32, '0');
const base64 = (inputs) => Buffer.from(inputs).toString('base64');
const own = ({ rows, you }) => rows.find(({ rank }) => rank === you);

// A lap of a track by the autopilot, which dares more with a higher pace.
const sims = {}, laps = {};
for (const { name, text } of tracks) sims[name] = await newSim(text);
const lap = (pace, { name } = tracks[0]) => laps[`${name} ${pace}`] ??= drive(sims[name], { pace });
// The recording of one, see src/recording.h.
function recorded({ inputs }, { name } = tracks[0]) {
  const sim = sims[name];
  sim.replay(inputs);
  return Buffer.from(sim.HEAPU8.buffer, sim._sim_recording(), sim._sim_recording_bytes()).toString('base64');
}

// ----------------------------------------------------------------- two servers

async function thisComputer(database, clock) {
  const server = await createGameServer({ now: () => clock.now, database: database + '.db', tracks });
  await new Promise((ready) => server.listen(0, '127.0.0.1', ready));
  const url = `http://127.0.0.1:${server.address().port}`;
  return {
    url, page: url, empty(table) { change(database, `DELETE FROM ${table}`); },
    stop: () => new Promise((stopped) => { server.close(stopped); server.closeAllConnections(); }),
  };
}
// What you can do by hand while the server is running.
function change(database, statement) {
  const file = new DatabaseSync(database + '.db');
  file.exec(statement);
  file.close();
}

const wrangler = fileURLToPath(new URL('../node_modules/wrangler/bin/wrangler.js', import.meta.url));
async function cloudflare(database, clock) {
  const child = spawn(process.execPath, [wrangler, 'dev', 'test/worker.mjs', '--ip', '127.0.0.1', '--port', '0', '--persist-to', database], {
    cwd: new URL('../', import.meta.url), env: { ...process.env, CI: '1', WRANGLER_SEND_METRICS: 'false', WRANGLER_HIDE_BANNER: 'true' },
  });
  let said = '';
  const url = await new Promise((ready, failed) => {
    for (const stream of [child.stdout, child.stderr]) stream.on('data', (text) => {
      const address = /Ready on (\S+:\d+)\s/.exec(said += text);
      if (address) ready(address[1]);
    });
    child.once('exit', () => failed(new Error(said)));
  });
  return {
    url, page: PAGE, async stop() { child.kill(); await once(child, 'exit'); },
    empty: (table) => fetch(url + '/api/boards', { method: 'POST', body: '{}', headers: { origin: PAGE, 'x-time': clock.now, 'x-empty': table } }),
  };
}

const places = { 'this computer': thisComputer };
if (existsSync(wrangler)) places.Cloudflare = cloudflare;
else test('on Cloudflare', { skip: 'wrangler is not installed, see "Put it online" in the README' }, () => {});

for (const [place, start] of Object.entries(places)) {
  const clock = { now: Date.UTC(2026, 0, 5) }, database = join(folder, place.replace(' ', '-'));
  let server;
  // Each test begins with an empty table.
  const on = (what, check) => test(`${place}: ${what}`, async () => {
    server ??= await start(database, clock);
    clock.now += HOUR;
    await server.empty('scores');
    await check();
  });
  after(() => server?.stop());

  const send = (path, options) => fetch(server.url + path, { method: 'POST', ...options, headers: { origin: server.page, 'x-time': clock.now, ...options?.headers } });
  const ask = async (path, question) => {
    const response = await send(path, { body: JSON.stringify(question) });
    return { status: response.status, ...await response.json() };
  };
  // Hands in a run, some time after the one before, as nobody can send too many in a minute.
  const submit = (player, { inputs }, { track = tracks[0], ...extra } = {}) => {
    clock.now += 5 * SECOND;
    return ask('/api/run', { track: track.name, mark: track.mark, player: id(player), name: `P${player}`, inputs: base64(inputs), ...extra });
  };
  const board = async (player, { name } = tracks[0]) => (await ask('/api/boards', player ? { player: id(player) } : {})).boards[name];
  const none = ({ mark }) => ({ mark, total: 0, you: 0, ghost: 0, rows: [] });
  const ghost = ({ name } = tracks[0]) => ask('/api/ghost', { track: name });

  on('the server drives the run again and ranks the time it gets', async () => {
    const run = lap(0.9), [first, ...others] = tracks, empty = Object.fromEntries(tracks.map((track) => [track.name, none(track)]));
    assert.deepEqual(await ask('/api/boards', { player: id(1) }), { status: 200, boards: empty });
    const boards = { ...empty, [first.name]: { mark: first.mark, total: 1, you: 1, ghost: run.timeMs, rows: [{ rank: 1, name: 'Ann', timeMs: run.timeMs }] } };
    assert.deepEqual(await submit(1, run, { name: 'Ann' }), { status: 200, timeMs: run.timeMs, boards });
    assert.deepEqual(await ask('/api/boards', { player: id(1) }), { status: 200, boards });
    assert.ok(others.length > 0);
  });

  on('every track has a board of its own', async () => {
    for (const [i, track] of tracks.entries()) {
      const run = lap(0.9, track);
      for (let player = 0; player <= i; player++) assert.equal((await submit(player + 1, run, { track })).timeMs, run.timeMs);
    }
    for (const [i, track] of tracks.entries()) {
      const { total, rows } = await board(1, track);
      assert.equal(total, i + 1, track.name);
      assert.equal(rows[0].timeMs, lap(0.9, track).timeMs);
    }
  });

  on('only a faster run counts', async () => {
    const slow = lap(0.6), fast = lap(0.9), middle = lap(0.75);
    assert.ok(fast.timeMs < middle.timeMs && middle.timeMs < slow.timeMs);
    for (const [run, best] of [[slow, slow], [fast, fast], [middle, fast]]) {
      const answer = await submit(1, run);
      assert.equal(answer.timeMs, run.timeMs);
      assert.deepEqual(answer.boards[tracks[0].name].rows, [{ rank: 1, name: 'P1', timeMs: best.timeMs }]);
    }
  });

  on('a player goes by the latest name on every board, and nobody else does', async () => {
    const names = async () => Object.values((await ask('/api/boards', {})).boards).map(({ rows }) => rows.map(({ name }) => name).join());
    for (const track of tracks) for (const player of [1, 2]) await submit(player, lap(0.9, track), { track });
    assert.deepEqual(await names(), tracks.map(() => 'P1,P2'));
    await ask('/api/boards', { player: id(1), name: ' Ann ' });
    assert.deepEqual(await names(), tracks.map(() => 'Ann,P2'));
    await submit(2, lap(0.6), { name: 'Zoë' });
    assert.deepEqual(await names(), tracks.map(() => 'Ann,Zoë'), 'even with a slower run');
    for (const name of [undefined, null, 7, ['x']]) await ask('/api/boards', { player: id(1), name });
    for (const player of [undefined, null, 7, id(3), [id(1)]]) await ask('/api/boards', { player, name: 'Nobody' });
    assert.deepEqual(await names(), tracks.map(() => 'Ann,Zoë'));
  });

  on('equal times rank by who was first, even after driving it again', async () => {
    for (const player of [3, 1, 2, 3]) await submit(player, lap(0.9));
    const ranks = [];
    for (const player of [1, 2, 3]) ranks.push((await board(player)).you);
    assert.deepEqual(ranks, [2, 3, 1]);
  });

  on('a board lists everyone in order, says which one is you, and shows nobody\'s id', async () => {
    const runs = Array.from({ length: 12 }, (_, i) => lap(0.5 + i * 0.035));
    for (const [i, run] of runs.entries()) assert.equal((await submit(i + 1, run)).status, 200);
    const answer = await board(1), fastest = runs.map((run) => run.timeMs).sort((a, b) => a - b);
    assert.equal(answer.total, 12);
    assert.deepEqual(answer.rows.map((row) => row.timeMs), fastest);
    assert.deepEqual(answer.rows.map((row) => row.rank), fastest.map((_, i) => i + 1));
    assert.deepEqual(own(answer), { rank: fastest.indexOf(runs[0].timeMs) + 1, name: 'P1', timeMs: runs[0].timeMs });
    assert.doesNotMatch(JSON.stringify(answer), /0{20}/);
    assert.deepEqual(await board(), { ...answer, you: 0 });
  });

  on('the ghost of a track is its quickest run, and only one is ever kept', async () => {
    const slow = lap(0.6), middle = lap(0.75), fast = lap(0.9), nobody = { status: 404, error: 'There is no ghost on this track.' };
    assert.deepEqual(await ghost(), nobody);
    for (const [player, run, first] of [[1, slow, slow], [2, lap(0.5), slow], [3, middle, middle], [1, slow, middle], [2, middle, middle], [2, fast, fast], [3, lap(0.75), fast]]) {
      assert.equal((await submit(player, run)).boards[tracks[0].name].ghost, first.timeMs);
      assert.deepEqual(await ghost(), { status: 200, timeMs: first.timeMs, recording: recorded(first) });
    }
    // Every track has its own, and keeps no other.
    for (const track of tracks.slice(1)) {
      assert.deepEqual([(await board(1, track)).ghost, await ghost(track)], [0, nobody]);
      const run = lap(0.9, track);
      assert.equal((await submit(1, run, { track })).boards[track.name].ghost, run.timeMs);
      assert.deepEqual(await ghost(track), { status: 200, timeMs: run.timeMs, recording: recorded(run, track) });
    }
    assert.equal((await ghost()).timeMs, fast.timeMs);
    for (const name of [undefined, null, 7, '', 'nowhere', '__proto__', 'constructor', [tracks[0].name]]) assert.deepEqual(await ghost({ name }), nobody);
  });

  on('runs that prove nothing are refused and leave no trace', async () => {
    const run = lap(0.9), [first, second] = tracks, inputs = async (list) => (await submit(1, { inputs: list })).status;
    assert.equal(await inputs(run.inputs.slice(0, -1)), 422, 'stops short of the finish');
    assert.equal(await inputs([...run.inputs, 4]), 422, 'goes on after it');
    assert.equal(await inputs([]), 422);
    assert.equal(await inputs(new Uint8Array(36_001).fill(4)), 422, 'over five minutes');
    assert.equal(await inputs(new Uint8Array(40_000)), 413);
    assert.equal((await submit(1, run, { track: second })).status, 422, 'driven on another track');
    for (const wrong of [undefined, null, 7, { a: 1 }, '', '%%%', 'é'])
      assert.ok([400, 422].includes((await submit(1, run, { inputs: wrong })).status), String(wrong));
    for (const player of [undefined, null, 7, 'short', id(1) + '0', id(1).replace('0', 'x'), [id(1)]])
      assert.equal((await submit(1, run, { player })).status, 400);
    for (const mark of [undefined, null, '', second.mark, `${first.mark} `, 'constructor'])
      assert.deepEqual(await submit(1, run, { mark }), { status: 409, error: 'There is a new version. Please reload the page.' });
    for (const name of ['nowhere', '__proto__', 'constructor'])
      assert.equal((await submit(1, run, { track: { name, mark: first.mark } })).status, 409, name);
    for (const body of ['', '{', 'null', '[]', '7', '"x"']) {
      clock.now += 5 * SECOND;
      assert.ok([400, 409].includes((await send('/api/run', { body })).status), body);
    }
    for (const track of tracks) assert.deepEqual([await board(1, track), (await ghost(track)).status], [none(track), 404]);
    assert.equal((await submit(1, run)).status, 200, 'and a good run still works');
  });

  on('names keep any language but nothing invisible, and never run long', async () => {
    for (const [sent, kept] of [
      ['  Zoë \t\n  Ünal ', 'Zoë Ünal'], ['레이서 🏎️', '레이서 🏎️'], ['a\u202Eb\u200B\u0000c', 'a b c'],
      ['<b>&amp;</b>', '<b>&amp;</b>'], ['x'.repeat(99), 'x'.repeat(16)], ['😀'.repeat(20), '😀'.repeat(16)],
      ['z' + '\u0335'.repeat(30) + 'o', 'z\u0335\u0335o'], ['\uD800', 'Racer'], ['\u200B \u3000', 'Racer'], ['', 'Racer'],
      [undefined, 'Racer'], [42, 'Racer'], [{ toString: 1 }, 'Racer'], ["'); DROP TABLE scores;--", "'); DROP TABLE s"],
    ]) assert.equal(own((await submit(1, lap(0.9), { name: sent })).boards[tracks[0].name]).name, kept);
  });

  on('a track whose times are older than ghosts gets one from the next run, however slow', async () => {
    const best = lap(0.9), middle = lap(0.75), slow = lap(0.6), { name } = tracks[0];
    await submit(1, best);
    await submit(2, middle);
    await server.empty('ghosts');
    clock.now += 2 * MINUTE;
    const before = await board(1);
    assert.deepEqual([before.total, before.ghost, (await ghost()).status], [2, 0, 404]);
    // Neither of these beats their own best, so the times on the board stay as they are.
    for (const [player, run, kept] of [[1, lap(0.5), lap(0.5)], [2, slow, slow], [1, lap(0.5), slow], [1, lap(0.7), lap(0.7)]]) {
      assert.deepEqual((await submit(player, run)).boards[name], { ...before, you: player, ghost: kept.timeMs });
      assert.deepEqual(await ghost(), { status: 200, timeMs: kept.timeMs, recording: recorded(kept) });
      clock.now += 2 * MINUTE;      // and it is still there when the tables are read again
      assert.equal((await board(player)).ghost, kept.timeMs);
    }
    const fast = lap(0.95);
    assert.deepEqual((await submit(3, fast)).boards[name].rows.map(({ timeMs }) => timeMs), [fast, best, middle].map(({ timeMs }) => timeMs));
    assert.equal((await ghost()).timeMs, fast.timeMs);
  });

  on('times and ghosts stay for good, through years and restarts', async () => {
    for (const track of tracks) for (const [player, pace] of [[1, 0.75], [2, 0.9]]) await submit(player, lap(pace, track), { track });
    const all = async () => [await ask('/api/boards', { player: id(1) }), await Promise.all(tracks.map(ghost))], before = await all();
    for (const [i, { name }] of tracks.entries()) assert.deepEqual([before[0].boards[name].total, before[1][i].status], [2, 200]);
    clock.now += YEAR;
    assert.deepEqual(await all(), before);
    await server.stop();
    server = await start(database, clock);
    assert.deepEqual(await all(), before);
  });

  on('one address can only ask so much in a minute, and send fewer runs', async () => {
    const { name, mark } = tracks[0], run = { track: name, mark, player: id(1), name: 'A', inputs: base64(lap(0.9).inputs) };
    for (const [path, question, allowed] of [['/api/boards', {}, 100], ['/api/run', run, 20]]) {
      clock.now += MINUTE;
      const answers = [];
      for (let i = 0; i * 10 < allowed + 10; i++) answers.push(...await Promise.all(Array.from({ length: 10 }, async () => (await ask(path, question)).status)));
      assert.equal(answers.filter((status) => status === 200).length, allowed);
      assert.equal(answers.filter((status) => status === 429).length, 10);
      clock.now += MINUTE;
      assert.equal((await ask(path, question)).status, 200, 'a minute later it can again');
    }
  });

  on('there is nothing else to find', async () => {
    for (const path of ['/api', '/api/', '/api/scores', '/api/board', '/api/boards/', '/api/constructor', '/server/server.mjs', '/..%2fserver/server.mjs', '/data/scores.db', '/%', '//'])
      assert.equal((await send(path)).status, 404, path);
    for (const method of ['GET', 'PUT', 'DELETE']) assert.equal((await send('/api/boards', { method })).status, 405, method);
  });

  on('only the game\'s own pages may ask', async () => {
    const at = async (origin) => send('/api/boards', { body: '{}', headers: { origin } });
    if (place === 'Cloudflare') for (const origin of [PAGE, 'https://html.itch.zone']) {
      const { status, headers } = await at(origin);
      assert.equal(status, 200);
      assert.equal(headers.get('access-control-allow-origin'), origin);
      assert.equal(headers.get('vary'), 'origin');
      assert.equal(headers.get('cache-control'), 'no-store');
      assert.equal(headers.get('x-content-type-options'), 'nosniff');
    }
    for (const origin of ['https://example.com', 'null', 'https://isaac-mullen.github.io', 'https://itch.io',
      'https://itch.zone.example.com', 'https://exampleitch.zone', 'http://html.itch.zone', 'http://localhost', 'http://127.0.0.1.example.com']) {
      const { status, headers } = await at(origin);
      assert.equal(status, 403, origin);
      assert.equal(headers.get('access-control-allow-origin'), null);
    }
  });
}

// ------------------------------------------------------------ this computer only

async function serve(t, options) {
  const clock = { now: Date.UTC(2026, 0, 5) }, server = await createGameServer({ now: () => clock.now, database: join(folder, `${t.name}.db`), ...options });
  await new Promise((ready) => server.listen(0, '127.0.0.1', ready));
  t.after(() => new Promise((stopped) => { server.close(stopped); server.closeAllConnections(); }));
  return { clock, url: `http://127.0.0.1:${server.address().port}` };
}

test('the page and its tracks, each with a picture for the menu', async (t) => {
  const { url } = await serve(t);
  assert.deepEqual(await (await fetch(url + '/tracks.json')).json(), { leaderboard: 'api/', tracks, practice });
  for (const { name } of tracks) {
    const picture = await fetch(`${url}/pictures/${name}.png`), bytes = Buffer.from(await picture.arrayBuffer());
    assert.equal(picture.headers.get('content-type'), 'image/png', name);
    assert.deepEqual([bytes.readUInt32BE(16), bytes.readUInt32BE(20)], [240, 120], `the size of ${name}.png`);
  }
  const page = await fetch(url), game = await fetch(url + '/game.wasm');
  assert.match(await page.text(), /<canvas/);
  assert.equal(game.headers.get('content-type'), 'application/wasm');
  assert.ok((await game.arrayBuffer()).byteLength > 100_000);
});

test('another website cannot pretend to be this computer', async (t) => {
  const { url } = await serve(t), { port } = new URL(url);
  const status = (host, path = '/', method = 'GET') => new Promise((done, failed) => {
    request({ port, host: '127.0.0.1', path, method, headers: { host } }, (answer) => { answer.resume(); done(answer.statusCode); }).on('error', failed).end();
  });
  for (const host of [`127.0.0.1:${port}`, `localhost:${port}`, 'localhost:1234', 'localhost']) assert.equal(await status(host), 200, host);
  for (const host of ['example.com', `example.com:${port}`, `localhost.example.com:${port}`, '127.0.0.1.example.com']) {
    assert.equal(await status(host), 403, host);
    assert.equal(await status(host, '/api/boards', 'POST'), 403, host);
  }
});

test('a huge upload is refused, and not kept in memory', async (t) => {
  const { url } = await serve(t), before = process.memoryUsage().arrayBuffers;
  let left = 200, most = 0;
  const body = new ReadableStream({ pull(sink) { most = Math.max(most, process.memoryUsage().arrayBuffers); if (left--) sink.enqueue(new Uint8Array(1_000_000)); else sink.close(); } });
  assert.equal((await fetch(url + '/api/run', { method: 'POST', body, duplex: 'half' })).status, 413);
  assert.ok(most - before < 100e6, `${Math.round((most - before) / 1e6)} MB`);
});

test('a long board gives the first hundred and everyone around you', () => {
  const file = new DatabaseSync(':memory:'), scores = openScores((statement, ...values) => file.prepare(statement).all(...values));
  for (let i = 300; i > 0; i--) scores.save('a', id(i), `P${i}`, 60_000 + i, 0, () => '');
  const ranks = (from, to) => Array.from({ length: to - from + 1 }, (_, i) => from + i);
  for (const [you, ...wanted] of [
    [0, ranks(1, 100)], [1, ranks(1, 100)], [50, ranks(1, 100)], [51, ranks(1, 101)], [100, ranks(1, 150)], [151, ranks(1, 201)],
    [152, ranks(1, 100), ranks(102, 202)], [299, ranks(1, 100), ranks(249, 300)], [300, ranks(1, 100), ranks(250, 300)],
  ]) {
    const { total, rows, ...answer } = scores.board('a', id(you), 0);
    assert.equal(total, 300);
    assert.equal(answer.you, you);
    assert.deepEqual(rows, wanted.flat().map((rank) => ({ rank, name: `P${rank}`, timeMs: 60_000 + rank })), `from place ${you}`);
  }
});

test('what you change in the table by hand shows up a minute later', async (t) => {
  const { url, clock } = await serve(t), [{ name, mark }] = tracks;
  const ask = async (path, question) => (await (await fetch(url + path, { method: 'POST', body: JSON.stringify(question) })).json()).boards[name];
  for (const player of [1, 2]) await ask('/api/run', { track: name, mark, player: id(player), name: `P${player}`, inputs: base64(lap(0.9).inputs) });
  change(join(folder, t.name), "DELETE FROM scores WHERE name = 'P1'");
  assert.equal((await ask('/api/boards', {})).total, 2);
  clock.now += MINUTE;
  assert.deepEqual((await ask('/api/boards', {})).rows.map((row) => row.name), ['P2']);
  // Whoever was deleted can race again.
  assert.equal((await ask('/api/run', { track: name, mark, player: id(1), name: 'P1', inputs: base64(lap(0.6).inputs) })).you, 2);
});

test('one recording is kept for each track, and only a quicker one replaces it', () => {
  const file = new DatabaseSync(':memory:'), scores = openScores((statement, ...values) => file.prepare(statement).all(...values));
  const kept = () => file.prepare('SELECT track, player, time_ms, recording FROM ghosts ORDER BY track').all().map((row) => Object.values(row).join(' '));
  let recorded = 0;
  const save = (track, player, timeMs, now) => scores.save(track, player, 'P', timeMs, now, () => `run ${++recorded}`);
  save('a', 'ann', 70, 1), save('b', 'ann', 90, 1);
  assert.deepEqual(kept(), ['a ann 70 run 1', 'b ann 90 run 2']);
  save('a', 'bob', 80, 2), save('a', 'cat', 70, 2), save('a', 'ann', 71, 2);
  assert.deepEqual([kept(), recorded], [['a ann 70 run 1', 'b ann 90 run 2'], 2], 'no slower run is even recorded, nor one that is as fast');
  save('a', 'bob', 60, 3), save('b', 'ann', 85, 3);
  assert.deepEqual(kept(), ['a bob 60 run 3', 'b ann 85 run 4']);
  // If you delete the time of whoever drove it, the ghost goes with it. The next run brings a new one.
  file.exec("DELETE FROM scores WHERE player = 'bob'");
  assert.deepEqual([scores.board('a', '', MINUTE + 3).ghost, scores.ghost('a', MINUTE + 3), kept()], [0, undefined, ['b ann 85 run 4']]);
  save('a', 'dan', 75, MINUTE + 4), save('a', 'eve', 76, MINUTE + 4), save('a', 'dan', 65, MINUTE + 5);
  assert.deepEqual([kept(), recorded], [['a dan 65 run 6', 'b ann 85 run 4'], 6]);
  assert.deepEqual([scores.board('a', '', 3 * MINUTE).ghost, { ...scores.ghost('a', 3 * MINUTE) }], [65, { timeMs: 65, recording: 'run 6' }]);
});

test('a big table is read less often, as Cloudflare counts the rows', () => {
  const file = new DatabaseSync(':memory:');
  let read = 0;
  const scores = openScores((statement, ...values) => { const rows = file.prepare(statement).all(...values); read += rows.length; return rows; });
  const add = file.prepare('INSERT INTO scores VALUES (?, ?, ?, ?, ?)');
  file.exec('BEGIN');
  for (let i = 0; i < 20_000; i++) add.run(i % 2 ? 'a' : 'b', id(i), 'P', 60_000 + i, i);
  file.exec('COMMIT');
  for (let now = 0; now < 24 * HOUR; now += MINUTE / 2) assert.equal(scores.board('a', id(1), now).total, 10_000);
  assert.ok(read > 1e6 && read < 4e6, `${read} rows in a day`);
});

test('a whole block of addresses counts as one, and a failing storage saves nothing', async () => {
  let broken = false;
  const scores = { board: () => ({}), save: () => { if (broken) throw new Error('full'); } };
  const answer = createLeaderboard({ sim: await openSim(), tracks, scores, now: () => 0 });
  const status = async (address) => (await answer(new Request('http://x/api/boards', { method: 'POST', body: '{}' }), address)).status;
  for (let i = 0; i < 100; i++) assert.equal(await status(`2001:db8:1:2:${i}::1`), 200);
  assert.equal(await status('2001:db8:1:2:ffff:1:2:3'), 429);
  assert.equal(await status('2001:db8:1:3::1'), 200);
  for (let i = 0; i < 100; i++) assert.equal(await status('203.0.113.7'), 200);
  assert.equal(await status('203.0.113.7'), 429);
  assert.equal(await status('203.0.113.8'), 200);
  broken = true;
  const run = { track: tracks[0].name, mark: tracks[0].mark, player: id(1), name: 'A', inputs: base64(lap(0.9).inputs) };
  await assert.rejects(answer(new Request('http://x/api/run', { method: 'POST', body: JSON.stringify(run) }), '203.0.113.9'), /full/);
});
