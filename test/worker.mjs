// The leaderboard as it runs on Cloudflare, with a clock that the tests can set and a way
// to empty a table.
import leaderboard, { Leaderboard as Real } from '../server/worker.mjs';

const realNow = Date.now.bind(Date);
let ahead = 0;
Date.now = () => realNow() + ahead;

export class Leaderboard extends Real {
  fetch(request) {
    const table = request.headers.get('x-empty');
    if (table) this.ctx.storage.sql.exec(`DELETE FROM ${table}`);
    return super.fetch(request);
  }
}
export default {
  fetch(request, env) {
    ahead = Number(request.headers.get('x-time')) - realNow();
    return leaderboard.fetch(request, env);
  },
};
