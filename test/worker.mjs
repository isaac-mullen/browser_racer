// The leaderboard as it runs on Cloudflare, with a clock that the tests can set.
import leaderboard, { Race } from '../server/worker.mjs';

const realNow = Date.now.bind(Date);
let ahead = 0;
Date.now = () => realNow() + ahead;

export { Race };
export default {
  fetch(request, env) {
    ahead = Number(request.headers.get('x-time')) - realNow();
    return leaderboard.fetch(request, env);
  },
};
