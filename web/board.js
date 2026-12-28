// Today's race: your best run, the leaderboard, your name and the countdown to
// the next track.
import { $, formatTime, setHidden, show, storage } from './page.js';

// `today` is what /api/today said when the page loaded.
export function openBoard(today) {
  // The page's own clock may be wrong, but it does count time correctly.
  const endsAt = Date.now() + today.msLeft;

  const player = storage.get('player');
  if (!player.id) {
    // The id is what proves that a score is yours, so it is never shown to anyone.
    player.id = Array.from(crypto.getRandomValues(new Uint8Array(16)), (byte) => byte.toString(16).padStart(2, '0')).join('');
    player.name = 'Racer ' + parseInt(player.id.slice(0, 8), 16) % 10000;
    storage.set('player', player);
  }

  // { race, timeMs, splits, inputs, sent }
  let best = storage.get('best');
  if (best.race !== today.race) best = null;
  let over = false;

  // Sends the best run if the server does not have it yet, and otherwise asks how
  // the board looks now. A run that could not be sent simply goes along next time.
  async function sync() {
    const run = best?.sent === false ? best : null;
    try {
      const response = run
        ? await fetch('/api/scores', {
          method: 'POST', keepalive: true,      // arrives even if the page is closed right now
          body: JSON.stringify({ race: today.race, player: player.id, name: player.name, inputs: run.inputs }),
        })
        : await fetch('/api/leaderboard', { headers: { 'x-player': player.id } });
      const answer = await response.json();
      if (response.status === 409 || (response.ok && answer.race !== today.race)) {
        over = true;
        return;
      }
      if (run && (response.ok || response.status === 422)) {
        run.sent = true;
        storage.set('best', best);
      }
      if (!response.ok) throw new Error(answer.error);
      draw(answer);
    } catch (error) {
      const offline = error instanceof TypeError || error instanceof SyntaxError;
      show('standing', !offline ? error.message : run ? 'No connection. Your time will be sent later.' : 'No connection.', 'bad');
    }
  }
  // One at a time, so that answers cannot overtake each other.
  let queue = Promise.resolve();
  const syncSoon = () => { queue = queue.then(sync); };

  function draw({ total, top, you }) {
    const rows = top.map(({ name, timeMs }, i) => ({ rank: i + 1, name, timeMs }));
    if (you && you.rank > rows.length) rows.push(you);
    $('rows').replaceChildren(...rows.map(({ rank, name, timeMs }) => {
      const row = document.createElement('tr');
      for (const text of [rank, name, formatTime(timeMs)]) row.insertCell().textContent = text;
      if (rank === you?.rank) row.className = 'you';
      return row;
    }));
    show('standing', !total ? 'No times yet. Set the first!'
      : you ? `You are ${you.rank} of ${total}` : `${total} ${total === 1 ? 'racer' : 'racers'} so far`);
  }

  const field = $('name');
  field.value = player.name;
  field.addEventListener('keydown', (event) => { if (event.key === 'Enter' || event.key === 'Escape') field.blur(); });
  field.addEventListener('change', () => {
    player.name = field.value = field.value.trim() || player.name;
    storage.set('player', player);
    if (!best) return;
    // The name travels with a run, so the best one goes again.
    best.sent = false;
    syncSoon();
  });

  function countDown() {
    const left = Math.ceil((endsAt - Date.now()) / 1000);
    if (left <= 0) over = true;
    const pad = (number) => String(number).padStart(2, '0');
    show('next', over ? 'New track is up!'
      : `Next track in ${Math.floor(left / 3600)}:${pad(Math.floor(left / 60) % 60)}:${pad(left % 60)}`);
  }
  countDown();
  setInterval(countDown, 1000);

  document.addEventListener('visibilitychange', () => { if (!document.hidden) syncSoon(); });
  show('race', today.track);
  syncSoon();

  return {
    get best() { return best; },
    // Another race has started, so runs on this track no longer count.
    get over() { return over; },
    show(visible) { setHidden('board', !visible); },
    rename() { field.focus(); field.select(); },
    // `inputs` holds what was pressed in each tick, up to and including the last.
    finish(timeMs, splits, inputs) {
      if (!best || timeMs < best.timeMs) {
        best = { race: today.race, timeMs, splits, inputs: btoa(String.fromCharCode(...inputs)), sent: false };
        storage.set('best', best);
      }
      syncSoon();
    },
  };
}
