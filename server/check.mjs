// Asks a leaderboard on the web whether it is up and runs this very version of the game,
// and gives a new one time to appear. It leaves nothing on the board.
//
// Usage: node server/check.mjs https://daily-race.name.workers.dev
import { readFileSync } from 'node:fs';
import { setTimeout as pause } from 'node:timers/promises';
import { raceAt } from '../web/today.js';
import { readTracks, ROOT } from './files.mjs';

const server = process.argv[2], tracks = readTracks();
const { homepage } = JSON.parse(readFileSync(new URL('package.json', ROOT), 'utf8'));

async function ask(what, question) {
  const response = await fetch(`${server}/api/${what}`, {
    method: 'POST', body: JSON.stringify(question), signal: AbortSignal.timeout(10_000),
    headers: { origin: new URL(homepage).origin, 'user-agent': 'daily-race-check' },
  });
  return { status: response.status, ...await response.json() };
}

async function problem() {
  const board = await ask('board', {});
  if (board.status !== 200) return `it answers ${board.status}: ${board.error}`;
  if (board.race !== raceAt(board.now, tracks).race) return `it still runs another version: ${board.race}`;
  // A run without a single key can only be refused, but only once it has been driven.
  const run = await ask('run', { race: board.race, player: '0'.repeat(32), inputs: '' });
  if (run.status !== 422) return `it does not check runs as it should: ${run.status} ${run.error}`;
  console.log(`The leaderboard is up: ${board.race}, ${board.total} so far`);
}

// The first time, the address is so new that this computer may have heard there is no such
// place. It can believe that for half an hour, and sometimes only knows half of it.
const isLost = (code) => ['ENOTFOUND', 'EAI_AGAIN', 'ENETUNREACH', 'EHOSTUNREACH'].includes(code);
const started = Date.now();
let found = started, said;
for (let wrong; (wrong = await problem().catch(({ cause, message }) => {
  if (!isLost(cause?.code)) return cause?.message || cause?.code || message;
  found = Date.now();
  return 'this computer cannot find the new address yet, which may take up to half an hour';
}));) {
  if (wrong !== said) console.log(`Not yet: ${said = wrong}`);
  if (Date.now() - found > 5 * 60_000 || Date.now() - started > 40 * 60_000) {
    console.error(`${server} is not ready. Nothing is lost: just run ./publish.sh again later.`);
    process.exit(1);
  }
  await pause(5000);
}
