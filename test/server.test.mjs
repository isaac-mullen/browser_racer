// The leaderboard, asked the same things twice: once as it runs on your own computer and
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
import { createRace } from '../server/race.mjs';
import { openScores } from '../server/scores.mjs';
import { createRaceServer } from '../server/server.mjs';
import { raceAt } from '../web/today.js';
import { drive, newSim } from './autopilot.mjs';

const DAY = 24 * 60 * 60 * 1000;
const PAGE = 'https://isaac-mullen.github.io';      // one of those in wrangler.jsonc
const tracks = readTracks(), practice = readTracks('test/tracks/');
const folder = mkdtempSync(join(tmpdir(), 'race-'));
after(() => rmSync(folder, { recursive: true, force: true }));

const id = (n) => n.toString(16).padStart(32, '0');
const base64 = (inputs) => Buffer.from(inputs).toString('base64');
const own = ({ rows, you }) => rows.find(({ rank }) => rank === you);

// ----------------------------------------------------------------- two servers

async function thisComputer(database, clock) {
  const server = await createRaceServer({ now: () => clock.now, database: database + '.db', tracks });
  await new Promise((ready) => server.listen(0, '127.0.0.1', ready));
  const url = `http://127.0.0.1:${server.address().port}`;
  return { url, page: url, stop: () => new Promise((stopped) => { server.close(stopped); server.closeAllConnections(); }) };
}

const wrangler = fileURLToPath(new URL('../node_modules/wrangler/bin/wrangler.js', import.meta.url));
async function cloudflare(database) {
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
  return { url, page: PAGE, async stop() { child.kill(); await once(child, 'exit'); } };
}

const places = { 'this computer': thisComputer };
if (existsSync(wrangler)) places.Cloudflare = cloudflare;
else test('on Cloudflare', { skip: 'wrangler is not installed, see "Put it online" in the README' }, () => {});

// A lap of the track that is up at some time.
const sims = {}, laps = {};
for (const { name, text } of tracks) sims[name] = await newSim(text);
const lapAt = (time, pace) => {
  const { name } = raceAt(time, tracks).track;
  return laps[`${name} ${pace}`] ??= drive(sims[name], { pace });
};

for (const [place, start] of Object.entries(places)) {
  // Each test has a day of its own, so it finds an empty board.
  const clock = { now: Date.UTC(2026, 0, 5, 12) }, database = join(folder, place.replace(' ', '-'));
  let server;
  const on = (what, check) => test(`${place}: ${what}`, async () => {
    server ??= await start(database, clock);
    clock.now = Math.floor(clock.now / DAY + 1) * DAY + DAY / 2;
    await check();
  });
  after(() => server?.stop());

  const race = () => raceAt(clock.now, tracks).race, lap = (pace) => lapAt(clock.now, pace);
  const send = (path, options) => fetch(server.url + path, { method: 'POST', ...options, headers: { origin: server.page, 'x-time': clock.now, ...options?.headers } });
  const ask = async (path, question) => {
    const response = await send(path, { body: JSON.stringify(question) }), { now, ...answer } = await response.json();
    assert.ok(Math.abs(now - clock.now) < 5000, 'every answer tells the time');
    return { status: response.status, ...answer };
  };
  const board = (player) => ask('/api/board', player ? { player: id(player) } : {});
  const submit = (player, { inputs }, name = `P${player}`, extra) =>
    ask('/api/run', { race: race(), player: id(player), name, inputs: base64(inputs), ...extra });

  on('the server drives the run again and ranks the time it gets', async () => {
    const run = lap(0.9), after = { status: 200, race: race(), total: 1, you: 1, rows: [{ rank: 1, name: 'Ann', timeMs: run.timeMs }] };
    assert.deepEqual(await board(1), { status: 200, race: race(), total: 0, you: 0, rows: [] });
    assert.deepEqual(await submit(1, run, 'Ann'), { ...after, timeMs: run.timeMs });
    assert.deepEqual(await board(1), after);
  });

  on('only a faster run counts, and a slower one still changes the name', async () => {
    const slow = lap(0.6), fast = lap(0.9), middle = lap(0.75);
    assert.ok(fast.timeMs < middle.timeMs && middle.timeMs < slow.timeMs);
    await submit(1, slow);
    assert.equal(own(await submit(1, fast)).timeMs, fast.timeMs);
    const answer = await submit(1, middle, 'New name');
    assert.equal(answer.timeMs, middle.timeMs);
    assert.deepEqual(answer.rows, [{ rank: 1, name: 'New name', timeMs: fast.timeMs }]);
  });

  on('equal times rank by who was first, even after driving it again', async () => {
    for (const player of [3, 1, 2, 3]) {
      await submit(player, lap(0.9));
      clock.now += 1000;
    }
    const ranks = [];
    for (const player of [1, 2, 3]) ranks.push((await board(player)).you);
    assert.deepEqual(ranks, [2, 3, 1]);
  });

  on('the board lists everyone in order, says which one is you, and shows nobody\'s id', async () => {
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

  on('runs that prove nothing are refused and leave no trace', async () => {
    const run = lap(0.9), inputs = async (list) => (await submit(1, { inputs: list })).status;
    assert.equal(await inputs(run.inputs.slice(0, -1)), 422, 'stops short of the finish');
    assert.equal(await inputs([...run.inputs, 4]), 422, 'goes on after it');
    assert.equal(await inputs([]), 422);
    assert.equal(await inputs(new Uint8Array(36_001).fill(4)), 422, 'over five minutes');
    assert.equal(await inputs(new Uint8Array(40_000)), 413);
    for (const wrong of [undefined, null, 7, { a: 1 }, '', '%%%', 'é'])
      assert.ok([400, 422].includes((await submit(1, run, 'A', { inputs: wrong })).status), String(wrong));
    for (const player of [undefined, null, 7, 'short', id(1) + '0', id(1).replace('0', 'x'), [id(1)]])
      assert.equal((await submit(1, run, 'A', { player })).status, 400);
    for (const other of [undefined, `${race()} `, raceAt(clock.now - DAY, tracks).race, raceAt(clock.now + DAY, tracks).race])
      assert.equal((await submit(1, run, 'A', { race: other })).status, 409);
    for (const body of ['', '{', 'null', '[]', '7', '"x"'])
      assert.ok([400, 409].includes((await send('/api/run', { body })).status), body);
    assert.equal((await board(1)).total, 0);
    assert.equal((await submit(1, run)).status, 200, 'and a good run still works');
  });

  on('names keep any language but nothing invisible, and never run long', async () => {
    for (const [sent, kept] of [
      ['  Zoë \t\n  Ünal ', 'Zoë Ünal'], ['레이서 🏎️', '레이서 🏎️'], ['a\u202Eb\u200B\u0000c', 'a b c'],
      ['<b>&amp;</b>', '<b>&amp;</b>'], ['x'.repeat(99), 'x'.repeat(16)], ['😀'.repeat(20), '😀'.repeat(16)],
      ['z' + '\u0335'.repeat(30) + 'o', 'z\u0335\u0335o'], ['\uD800', 'Racer'], ['\u200B \u3000', 'Racer'], ['', 'Racer'],
      [undefined, 'Racer'], [42, 'Racer'], [{ toString: 1 }, 'Racer'], ["'); DROP TABLE scores;--", "'); DROP TABLE s"],
    ]) assert.equal(own(await submit(1, lap(0.9), 'A', { name: sent })).name, kept);
  });

  on('scores survive a restart', async () => {
    await submit(1, lap(0.75), 'Ann');
    await submit(2, lap(0.9), 'Zoë');
    const before = await board(1);
    await server.stop();
    server = await start(database, clock);
    assert.equal(before.total, 2);
    assert.deepEqual(await board(1), before);
  });

  on('at midnight UTC the board empties, and late runs are refused', async () => {
    const run = lap(0.9), late = race();
    clock.now = Math.floor(clock.now / DAY + 1) * DAY - 5000;
    assert.equal((await submit(1, run)).status, 200);
    clock.now += 5000;
    assert.notEqual(race(), late);
    const answer = await submit(1, run, 'A', { race: late });
    assert.equal(answer.status, 409);
    assert.equal(answer.race, race(), 'and the page learns that a new day has begun');
    assert.deepEqual(await board(1), { status: 200, race: race(), total: 0, you: 0, rows: [] });
    assert.equal((await submit(1, lap(0.9))).status, 200);
  });

  on('one address can only ask so much in a minute', async () => {
    const answers = [];
    for (let i = 0; i < 11; i++) answers.push(...await Promise.all(Array.from({ length: 10 }, async () => (await board()).status)));
    assert.equal(answers.filter((status) => status === 200).length, 100);
    assert.equal(answers.filter((status) => status === 429).length, 10);
    clock.now += 60_000;
    assert.equal((await board()).status, 200, 'a minute later it can again');
  });

  on('there is nothing else to find', async () => {
    for (const path of ['/api', '/api/', '/api/scores', '/api/board/', '/api/constructor', '/server/server.mjs', '/..%2fserver/server.mjs', '/data/scores.db', '/%', '//'])
      assert.equal((await send(path)).status, 404, path);
    for (const method of ['GET', 'PUT', 'DELETE']) assert.equal((await send('/api/board', { method })).status, 405, method);
  });

  on('only the game\'s own pages may ask', async () => {
    const at = async (origin) => send('/api/board', { body: '{}', headers: { origin } });
    if (place === 'Cloudflare') for (const origin of [PAGE, 'https://html-classic.itch.zone', 'https://html.itch.zone']) {
      const { status, headers } = await at(origin);
      assert.equal(status, 200);
      assert.equal(headers.get('access-control-allow-origin'), origin);
      assert.equal(headers.get('vary'), 'origin');
      assert.equal(headers.get('cache-control'), 'no-store');
      assert.equal(headers.get('x-content-type-options'), 'nosniff');
    }
    for (const origin of ['https://example.com', 'null', 'http://isaac-mullen.github.io', 'https://isaac-mullen.github.io.example.com',
      'https://itch.zone.example.com', 'https://exampleitch.zone', 'http://html.itch.zone', 'http://localhost', 'http://127.0.0.1.example.com']) {
      const { status, headers } = await at(origin);
      assert.equal(status, 403, origin);
      assert.equal(headers.get('access-control-allow-origin'), null);
    }
  });
}

// ------------------------------------------------------------ this computer only

async function serve(t, options) {
  const clock = { now: Date.UTC(2026, 0, 5, 12) }, server = await createRaceServer({ now: () => clock.now, database: join(folder, `${t.name}.db`), ...options });
  await new Promise((ready) => server.listen(0, '127.0.0.1', ready));
  t.after(() => new Promise((stopped) => { server.close(stopped); server.closeAllConnections(); }));
  return { clock, url: `http://127.0.0.1:${server.address().port}` };
}

test('the page and its tracks', async (t) => {
  const { url } = await serve(t), about = await (await fetch(url + '/race.json')).json();
  assert.deepEqual(about.tracks, tracks.map(({ name, mark }) => ({ name, mark })));
  assert.deepEqual(about.practice, [...tracks, ...practice].map(({ name }) => name));
  for (const { name, text } of [...tracks, ...practice]) assert.equal(await (await fetch(`${url}/tracks/${name}.txt`)).text(), text);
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
    assert.equal(await status(host, '/api/board', 'POST'), 403, host);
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
  for (let i = 300; i > 0; i--) scores.save('2026-01-05 a 1', id(i), `P${i}`, 60_000 + i, 0);
  const ranks = (from, to) => Array.from({ length: to - from + 1 }, (_, i) => from + i);
  for (const [you, ...wanted] of [
    [0, ranks(1, 100)], [1, ranks(1, 100)], [50, ranks(1, 100)], [51, ranks(1, 101)], [100, ranks(1, 150)], [151, ranks(1, 201)],
    [152, ranks(1, 100), ranks(102, 202)], [299, ranks(1, 100), ranks(249, 300)], [300, ranks(1, 100), ranks(250, 300)],
  ]) {
    const { total, rows, ...answer } = scores.board('2026-01-05 a 1', id(you), 0);
    assert.equal(total, 300);
    assert.equal(answer.you, you);
    assert.deepEqual(rows, wanted.flat().map((rank) => ({ rank, name: `P${rank}`, timeMs: 60_000 + rank })), `from place ${you}`);
  }
});

test('a row deleted by hand is gone from the board a minute later', async (t) => {
  const { url, clock } = await serve(t), ask = async (path, question) => (await fetch(url + path, { method: 'POST', body: JSON.stringify(question) })).json();
  await ask('/api/run', { race: raceAt(clock.now, tracks).race, player: id(1), name: 'Rude', inputs: base64(lapAt(clock.now, 0.9).inputs) });
  const file = new DatabaseSync(join(folder, `${t.name}.db`));
  file.exec("DELETE FROM scores WHERE name = 'Rude'");
  file.close();
  assert.equal((await ask('/api/board', {})).total, 1);
  clock.now += 60_000;
  assert.equal((await ask('/api/board', {})).total, 0);
});

test('the tracks take turns, and anything that changes times changes the race', () => {
  const list = [{ name: 'a', mark: '1' }, { name: 'b', mark: '2' }, { name: 'c', mark: '3' }], at = Date.UTC(2026, 0, 5, 12);
  const names = Array.from({ length: 6 }, (_, i) => raceAt(at + i * DAY, list).track.name).join('');
  assert.match(names, /^(abcabc|bcabca|cabcab)$/);
  const today = raceAt(at, list);
  assert.equal(today.day, '2026-01-05');
  assert.equal(today.msLeft, DAY / 2);
  assert.equal(raceAt(at + DAY / 2 - 1, list).race, today.race);
  assert.notEqual(raceAt(at + DAY / 2, list).race, today.race);
  assert.notEqual(raceAt(at, list.map(({ name }) => ({ name, mark: 'x' }))).race, today.race);
});

test('a whole block of addresses counts as one, and a failing storage saves nothing', async () => {
  let broken = false;
  const saved = [], scores = { board: () => ({ total: saved.length }), save: (...row) => { if (broken) throw new Error('full'); saved.push(row); } };
  const answer = createRace({ sim: await openSim(), tracks, scores });
  const status = async (address) => (await answer(new Request('http://x/api/board', { method: 'POST', body: '{}' }), address)).status;
  for (let i = 0; i < 100; i++) assert.equal(await status(`2001:db8:1:2:${i}::1`), 200);
  assert.equal(await status('2001:db8:1:2:ffff:1:2:3'), 429);
  assert.equal(await status('2001:db8:1:3::1'), 200);
  for (let i = 0; i < 100; i++) assert.equal(await status('203.0.113.7'), 200);
  assert.equal(await status('203.0.113.7'), 429);
  assert.equal(await status('203.0.113.8'), 200);
  broken = true;
  const run = { race: raceAt(Date.now(), tracks).race, player: id(1), name: 'A', inputs: base64(lapAt(Date.now(), 0.9).inputs) };
  await assert.rejects(answer(new Request('http://x/api/run', { method: 'POST', body: JSON.stringify(run) }), '203.0.113.9'), /full/);
});
