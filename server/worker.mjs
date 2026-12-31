// The leaderboard on Cloudflare. A front door lets in the pages that wrangler.jsonc
// lists. Behind it, one Durable Object with its own SQLite database ranks every run,
// so that all visitors see the same boards.
import { DurableObject } from 'cloudflare:workers';
import createSim from '../build/sim.mjs';
import physics from '../build/sim.wasm';
import tracks from '../build/tracks.json';
import { createLeaderboard } from './leaderboard.mjs';
import { openScores } from './scores.mjs';

export class Leaderboard extends DurableObject {
  constructor(state, env) {
    super(state, env);
    state.blockConcurrencyWhile(async () => {
      const sim = await createSim({ instantiateWasm(imports, done) { WebAssembly.instantiate(physics, imports).then(done); } });
      const scores = openScores((text, ...values) => state.storage.sql.exec(text, ...values).toArray());
      this.answer = createLeaderboard({ sim, tracks, scores });
    });
  }
  // Cloudflare itself fills in this header, so a visitor cannot make one up.
  fetch(request) { return this.answer(request, request.headers.get('cf-connecting-ip') ?? ''); }
}

// "https://*.itch.zone" stands for every address that ends in ".itch.zone".
function matches(origin, page) {
  const [start, end] = page.split('*');
  return end === undefined ? origin === page : origin.startsWith(start) && origin.endsWith(end);
}

export default {
  async fetch(request, { PAGES, LEADERBOARD }) {
    const origin = request.headers.get('origin') ?? '';
    if (!PAGES.some((page) => matches(origin, page))) return new Response('This leaderboard belongs to a game.', { status: 403 });
    let answer;
    try {
      answer = await LEADERBOARD.getByName('leaderboard').fetch(request);
    } catch (error) {
      console.error(error);
      answer = Response.json({ error: 'The leaderboard is down. Your time will be sent later.' }, { status: 503 });
    }
    const headers = new Headers(answer.headers);
    headers.set('access-control-allow-origin', origin);
    headers.set('vary', 'origin');
    headers.set('x-content-type-options', 'nosniff');
    return new Response(answer.body, { status: answer.status, headers });
  },
};
