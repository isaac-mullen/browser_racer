// The whole game on your own computer: the page, the tracks and a leaderboard. Only
// this computer can reach it, and no other website that is open in its browser.
//
// Settings, both optional, from the environment:
//   PORT       where to listen: 8080 unless told otherwise
//   DATABASE   the leaderboard's file: data/scores.db unless told otherwise
import { existsSync, mkdirSync, readdirSync } from 'node:fs';
import { readFile } from 'node:fs/promises';
import { createServer } from 'node:http';
import { dirname } from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import { fileURLToPath } from 'node:url';
import { openSim, readTracks, ROOT } from './files.mjs';
import { createRace } from './race.mjs';
import { openScores } from './scores.mjs';

const TYPES = {
  html: 'text/html; charset=utf-8', css: 'text/css; charset=utf-8', js: 'text/javascript; charset=utf-8',
  json: 'application/json', wasm: 'application/wasm', txt: 'text/plain; charset=utf-8', ttf: 'font/ttf', png: 'image/png',
};

function openDatabase(file) {
  mkdirSync(dirname(file), { recursive: true });
  // If something else is using the file, such as you taking a look, wait for it.
  const db = new DatabaseSync(file, { timeout: 3000 });
  // A write-ahead log keeps the file in good order through a crash or power cut.
  db.exec('PRAGMA journal_mode = WAL; PRAGMA synchronous = NORMAL');
  return { sql: (text, ...values) => db.prepare(text).all(...values), close: () => db.close() };
}

// Every file that is ever handed out, listed once at startup. Requests are looked up
// here and never turned into a path.
function listFiles() {
  const files = new Map();
  for (const folder of ['', 'font/'])
    for (const entry of readdirSync(new URL('web/' + folder, ROOT), { withFileTypes: true }))
      if (entry.isFile()) files.set('/' + folder + entry.name, () => readFile(new URL('web/' + folder + entry.name, ROOT)));
  files.set('/', files.get('/index.html'));
  return files;
}

// Browsers say which page is asking, and which address they were given for this server.
const isOwn = ({ host, origin }) => /^(localhost|127\.0\.0\.1|\[::1\])(:\d+)?$/.test(host) && (!origin || origin === `http://${host}`);

// The tests pass in their own clock, database and tracks.
export async function createRaceServer({
  now = Date.now,
  database = process.env.DATABASE || fileURLToPath(new URL('data/scores.db', ROOT)),
  tracks = readTracks(),
} = {}) {
  const { sql, close } = openDatabase(database);
  const answer = createRace({ sim: await openSim(), tracks, scores: openScores(sql), now });

  const files = listFiles();
  const practice = [...tracks, ...existsSync(new URL('test/tracks/', ROOT)) ? readTracks('test/tracks/') : []];
  for (const { name, text } of practice) files.set(`/tracks/${name}.txt`, () => text);
  // The builds for the web have a race.json of their own, see pack.mjs.
  files.set('/race.json', () => JSON.stringify({
    leaderboard: 'api/', tracks: tracks.map(({ name, mark }) => ({ name, mark })), practice: practice.map(({ name }) => name),
  }));

  async function handle(request, response) {
    if (!isOwn(request.headers)) return response.writeHead(403).end();
    const path = request.url.split('?')[0], file = files.get(path);
    if (file) {
      const type = TYPES[path.split('.').pop()] ?? TYPES.html;
      response.writeHead(200, { 'content-type': type, 'cache-control': 'no-cache', 'x-content-type-options': 'nosniff' }).end(await file());
      return;
    }
    const parts = [];
    let size = 0;
    for await (const part of request) if ((size += part.length) < 1e6) parts.push(part);     // anything near that is refused
    const { method, socket } = request, body = parts.length ? Buffer.concat(parts) : undefined;
    const reply = await answer(new Request('http://localhost' + path, { method, body }), socket.remoteAddress ?? '');
    response.writeHead(reply.status, Object.fromEntries(reply.headers)).end(await reply.text());
  }

  const server = createServer((request, response) => {
    handle(request, response).catch((error) => {
      if (error.code !== 'ECONNRESET') console.error(error);
      if (response.headersSent || response.destroyed) return response.destroy();
      response.writeHead(500, { 'content-type': 'application/json' }).end('{"error":"Something went wrong."}');
    });
  });
  server.once('close', close);
  return server;
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const port = Number(process.env.PORT || 8080), server = await createRaceServer();
  server.listen(port, '127.0.0.1', () => console.log(`Racing at http://localhost:${port}`));
  for (const signal of ['SIGTERM', 'SIGINT']) process.once(signal, () => server.close());
}
