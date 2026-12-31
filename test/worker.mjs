// The leaderboard as it runs on Cloudflare, with a clock that the tests can set and a way
// to empty the table.
import leaderboard, { Leaderboard as Real } from '../server/worker.mjs';

const realNow = Date.now.bind(Date);
let ahead = 0;
Date.now = () => realNow() + ahead;

export class Leaderboard extends Real {
  fetch(request) {
    if (request.headers.has('x-empty')) this.ctx.storage.sql.exec('DELETE FROM scores');
    return super.fetch(request);
  }
}
export default {
  fetch(request, env) {
    ahead = Number(request.headers.get('x-time')) - realNow();
    return leaderboard.fetch(request, env);
  },
};
