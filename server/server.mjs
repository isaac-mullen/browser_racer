// Serves the game, says which track is up today and keeps the leaderboard.
//
// Settings, all optional, from the environment:
//   PORT, HOST   where to listen: 127.0.0.1:8080 unless told otherwise
//   DATABASE     the leaderboard's file: data/scores.db unless told otherwise
//   NODE_ENV     "production" keeps every track except today's out of reach
import { createHash } from 'node:crypto';
import { existsSync, readdirSync, readFileSync } from 'node:fs';
import { readFile, stat } from 'node:fs/promises';
import { createServer } from 'node:http';
import { fileURLToPath } from 'node:url';
import { promisify } from 'node:util';
import { gzip } from 'node:zlib';
import { openScores } from './scores.mjs';

const ROOT = new URL('../', import.meta.url);
const DAY_MS = 24 * 60 * 60 * 1000;
const MAX_BODY = 40_000;            // bytes: the longest allowed run takes 29,000
const RUNS_PER_MINUTE = 100;        // from one address, which may be a whole school
const TYPES = {
  html: 'text/html; charset=utf-8', css: 'text/css; charset=utf-8',
  js: 'text/javascript; charset=utf-8', wasm: 'application/wasm', txt: 'text/plain; charset=utf-8', ttf: 'font/ttf',
};
const HEADERS = {
  'cache-control': 'no-cache',      // keep a copy, but ask whether it is still the latest
  vary: 'accept-encoding',
  'x-content-type-options': 'nosniff',
  // Nothing but our own files may run, whatever a player manages to put in a name.
  'content-security-policy': "default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; img-src 'self' data:; "
    + "base-uri 'none'; form-action 'none'",
};

const fingerprint = (...parts) => {
  const hash = createHash('sha256');
  for (const part of parts) hash.update(part);
  return hash.digest('hex').slice(0, 12);
};
const typeOf = (name) => TYPES[name.split('.').pop()] ?? 'application/octet-stream';
const pack = async (name, body) =>
  ({ type: typeOf(name), body, zipped: await promisify(gzip)(body), etag: `"${fingerprint(body)}"` });

// A request that cannot be granted, with the reason to send back.
class Refusal extends Error {
  constructor(status, reason) { super(reason); this.status = status; }
}

// Every file the server will ever hand out, listed once at startup. Requests are
// looked up here and never turned into a path.
function listFiles() {
  const files = new Map();
  const add = (path, folder) => {
    for (const entry of readdirSync(new URL(folder, ROOT), { withFileTypes: true }))
      if (entry.isFile()) files.set(path + entry.name, { name: entry.name, url: new URL(folder + entry.name, ROOT) });
  };
  add('/', 'web/');
  add('/font/', 'web/font/');
  files.set('/', files.get('/index.html'));
  return files;
}

// Kept in memory, and read again when the file has changed.
async function load(file) {
  const { mtimeMs } = await stat(file.url);
  if (file.mtimeMs !== mtimeMs) Object.assign(file, await pack(file.name, await readFile(file.url)), { mtimeMs });
  return file;
}

async function readJson(request) {
  const parts = [];
  let size = 0;
  for await (const part of request.iterator({ destroyOnReturn: false })) {
    size += part.length;
    if (size > MAX_BODY) throw new Refusal(413, 'That is too much data.');
    parts.push(part);
  }
  try {
    return JSON.parse(Buffer.concat(parts)) ?? {};
  } catch {
    throw new Refusal(400, 'That is not JSON.');
  }
}

// Any language and emoji are fine. Invisible characters are not.
const cleanName = (name) =>
  [...String(name ?? '').normalize('NFKC').replace(/[\p{C}\p{Z}]+/gu, ' ').trim()].slice(0, 16).join('').trim() || 'Racer';

// The tests pass in their own clock, database and mode.
export async function createRaceServer({
  now = Date.now,
  database = process.env.DATABASE || fileURLToPath(new URL('data/scores.db', ROOT)),
  production = process.env.NODE_ENV === 'production',
} = {}) {
  if (!existsSync(new URL('build/sim.mjs', ROOT)) || !existsSync(new URL('web/game.js', ROOT)))
    throw new Error('The game has not been built yet. Run ./build.sh first.');
  const { default: createSim } = await import('../build/sim.mjs');
  const sim = await createSim();
  const loadTrack = sim.cwrap('sim_load', 'string', ['string']);
  const files = listFiles();

  // Tracks and physics stay as they were at startup, so that they always match.
  const physics = readFileSync(new URL('build/sim.wasm', ROOT));
  const tracks = await Promise.all(readdirSync(new URL('tracks/', ROOT)).filter((file) => file.endsWith('.txt')).sort()
    .map(async (file) => {
      const body = readFileSync(new URL('tracks/' + file, ROOT)), error = loadTrack(String(body));
      if (error) throw new Error(`tracks/${file}: ${error}`);
      return { name: file.slice(0, -'.txt'.length), text: String(body), mark: fingerprint(physics, body), ...await pack(file, body) };
    }));

  const scores = openScores(database);
  let cleanedFor;

  // The day changes at 00:00 UTC. Until there is a queue of approved tracks, the
  // date steps through the ones we have. A race is named after everything that
  // decides a time, so a new day, an edited track and changed physics each start
  // an empty board.
  function today() {
    const number = Math.floor(now() / DAY_MS), track = tracks[number % tracks.length];
    const day = new Date(number * DAY_MS).toISOString().slice(0, 10);
    if (day !== cleanedFor) scores.forgetBefore(cleanedFor = day);
    return { day, track, race: `${day} ${track.name} ${track.mark}`, msLeft: (number + 1) * DAY_MS - now() };
  }

  // The browser sends what the player pressed, not a time. Driving it again here
  // gives the time, so nobody can simply claim one.
  let loaded;
  function drive(track, inputs) {
    if (loaded !== track) loadTrack(track.text);
    loaded = track;
    if (inputs.length > sim._sim_max_ticks()) return -1;
    sim.HEAPU8.set(inputs, sim._sim_inputs());
    return sim._sim_replay(inputs.length);
  }

  // Stops one runaway script from hogging the server. It is no wall: behind a proxy
  // the visitor's address comes from a header, and a header can be made up.
  const recent = new Map();
  setInterval(() => recent.clear(), 60_000).unref();
  function countRun(request) {
    const address = (request.headers['x-forwarded-for']?.split(',')[0].trim() || request.socket.remoteAddress || '').slice(0, 45);
    recent.set(address, (recent.get(address) ?? 0) + 1);
    if (recent.get(address) > RUNS_PER_MINUTE) throw new Refusal(429, 'Too many runs at once. Try again in a minute.');
  }

  const api = {
    'GET /api/today'() {
      const { day, track, race, msLeft } = today();
      return { day, track: track.name, race, msLeft, tracks: production ? undefined : tracks.map(({ name }) => name) };
    },
    'GET /api/leaderboard'(request) {
      const { race } = today();
      return { race, ...scores.board(race, request.headers['x-player'] ?? '') };
    },
    async 'POST /api/scores'(request) {
      countRun(request);
      const { race, player, name, inputs } = await readJson(request);
      const { race: current, track } = today();
      if (race !== current) throw new Refusal(409, 'A new race has started.');
      if (typeof player !== 'string' || !/^[0-9a-f]{32}$/.test(player)) throw new Refusal(400, 'The player id is missing.');
      const timeMs = drive(track, Buffer.from(String(inputs), 'base64'));
      if (timeMs < 0) throw new Refusal(422, 'That run does not end at the finish.');
      scores.save(race, player, cleanName(name), timeMs, now());
      return { race, timeMs, ...scores.board(race, player) };
    },
  };

  async function handle(request, response) {
    const path = request.url.split('?')[0], method = request.method === 'HEAD' ? 'GET' : request.method;
    const call = api[`${method} ${path}`];
    if (call) {
      const body = JSON.stringify(await call(request));
      response.writeHead(200, { 'content-type': 'application/json', 'cache-control': 'no-store' }).end(body);
      return;
    }
    const track = tracks.find(({ name }) => path === `/tracks/${name}.txt`);
    const file = files.get(path) ?? (production && track !== today().track ? undefined : track);
    if (!file) throw new Refusal(404, 'There is nothing here.');
    if (method !== 'GET') throw new Refusal(405, 'This can only be read.');

    const { type, body, zipped, etag } = file.url ? await load(file) : file;
    const headers = { ...HEADERS, 'content-type': type, etag };
    if (request.headers['if-none-match']?.includes(etag)) return void response.writeHead(304, headers).end();
    if (/\bgzip\b/.test(request.headers['accept-encoding']))
      response.writeHead(200, { ...headers, 'content-encoding': 'gzip' }).end(zipped);
    else response.writeHead(200, headers).end(body);
  }

  const server = createServer((request, response) => {
    handle(request, response).catch((error) => {
      const refused = error instanceof Refusal;
      if (!refused && error.code !== 'ECONNRESET') console.error(error);
      if (response.headersSent || response.destroyed) return response.destroy();
      // Closing the connection saves reading whatever else was being sent.
      response.writeHead(refused ? error.status : 500, { 'content-type': 'application/json', connection: 'close' })
        .end(JSON.stringify({ error: refused ? error.message : 'Something went wrong.' }));
    });
  });
  server.requestTimeout = 15_000;
  server.keepAliveTimeout = 75_000;     // longer than proxies usually keep an idle connection
  server.once('close', scores.close);
  return server;
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const { PORT = 8080, HOST = '127.0.0.1' } = process.env;
  const server = await createRaceServer();
  server.listen(Number(PORT), HOST, () => console.log(`Racing at http://localhost:${PORT}`));
  // Hosts stop a program with SIGTERM. Finish what is being answered, then let go.
  for (const signal of ['SIGTERM', 'SIGINT']) process.once(signal, () => server.close());
}
