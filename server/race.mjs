// The leaderboard's rules, the same on your own computer and on Cloudflare: what may
// be asked, and what a run is worth.
import { raceAt } from '../web/today.js';

const MAX_BODY = 52_000;            // bytes: the longest allowed run takes 48,200
const REQUESTS_PER_MINUTE = 100;    // from one address, which may be a whole school

// A request that cannot be granted, with the reason to send back.
class Refusal extends Error {
  constructor(status, reason) { super(reason); this.status = status; }
}

async function readJson(request) {
  const parts = [];
  let size = 0;
  for await (const part of request.body ?? []) {
    size += part.length;
    if (size > MAX_BODY) throw new Refusal(413, 'That is too much data.');
    parts.push(part);
  }
  try {
    return JSON.parse(await new Blob(parts).text()) ?? {};
  } catch {
    throw new Refusal(400, 'That is not JSON.');
  }
}

// Any language and emoji are fine. Invisible characters are not, nor are towers of accents.
const cleanName = (name) => [...String(name).slice(0, 100).normalize('NFKC')
  .replace(/[\p{C}\p{Z}]+/gu, ' ').replace(/(\p{M}{2})\p{M}+/gu, '$1').trim()].slice(0, 16).join('').trim() || 'Racer';

// Returns a function that answers one web request from a certain address.
//   sim      the compiled physics
//   tracks   the ones that take turns: { name, text, mark }
//   scores   the storage, see scores.mjs
export function createRace({ sim, tracks, scores, now = Date.now }) {
  const loadTrack = sim.cwrap('sim_load', 'string', ['string']);
  let loaded;

  // The browser sends what the player pressed, not a time. Driving it again here
  // gives the time, so nobody can simply claim one.
  function drive(track, inputs) {
    if (loaded !== track) loadTrack(track.text);
    loaded = track;
    if (inputs.length > sim._sim_max_ticks()) return -1;
    sim.HEAPU8.set(inputs, sim._sim_inputs());
    return sim._sim_replay(inputs.length);
  }

  // Stops one runaway script from hogging the leaderboard. Addresses are forgotten after
  // a minute and never written down. Someone with an IPv6 address has a whole block of
  // them, which starts with the same four groups.
  const recent = new Map();
  let minute;
  function count(address) {
    const present = Math.floor(now() / 60_000), block = address.split('::')[0].split(':').slice(0, 4).join(':');
    if (minute !== present) recent.clear();
    minute = present;
    recent.set(block, (recent.get(block) ?? 0) + 1);
    if (recent.get(block) > REQUESTS_PER_MINUTE) throw new Refusal(429, 'Too much at once. Try again in a minute.');
  }

  const calls = {
    board(race, { player }) { return scores.board(race, player, now()); },
    run(race, { player, name, inputs, race: driven }, track) {
      if (driven !== race) throw new Refusal(409, 'A new race has started.');
      if (typeof player !== 'string' || !/^[0-9a-f]{32}$/.test(player)) throw new Refusal(400, 'The player id is missing.');
      let pressed;
      try {
        pressed = Uint8Array.from(atob(typeof inputs === 'string' ? inputs : ''), (byte) => byte.charCodeAt(0));
      } catch {
        throw new Refusal(400, 'The run cannot be read.');
      }
      const timeMs = drive(track, pressed);
      if (timeMs < 0) throw new Refusal(422, 'That run does not end at the finish.');
      scores.save(race, player, cleanName(typeof name === 'string' ? name : ''), timeMs, now());
      return { timeMs, ...scores.board(race, player, now()) };
    },
  };

  return async function answer(request, address) {
    let status = 200, body;
    try {
      const call = calls[/^\/api\/(board|run)$/.exec(new URL(request.url).pathname)?.[1]];
      if (!call) throw new Refusal(404, 'There is nothing here.');
      if (request.method !== 'POST') throw new Refusal(405, 'This has to be a POST.');
      count(address);
      const asked = await readJson(request), { race, track } = raceAt(now(), tracks);
      body = call(race, asked, track);
    } catch (error) {
      if (!(error instanceof Refusal)) throw error;
      status = error.status;
      body = { error: error.message };
    }
    // The page works out from this whether a new day has begun or the game has changed.
    const time = now();
    return Response.json({ now: time, race: raceAt(time, tracks).race, ...body }, { status, headers: { 'cache-control': 'no-store' } });
  };
}
