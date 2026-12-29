// Today's race: your best run, the leaderboard, your name and the countdown to
// the next race.
import { $, formatTime, setHidden, show, storage } from './page.js';
import { raceAt } from './today.js';

// Reads what is kept from an earlier visit. On itch.io every game shares one storage, so
// anything might be in there.
function readPlayer() {
  const { id, name } = storage.get('player');
  if (typeof id === 'string' && /^[0-9a-f]{32}$/.test(id) && typeof name === 'string') return { id, name };
  // The id is what proves that a score is yours, so it is never shown to anyone.
  const bytes = Array.from(crypto.getRandomValues(new Uint8Array(16)), (byte) => byte.toString(16).padStart(2, '0'));
  return { id: bytes.join(''), name: `Racer ${Math.floor(Math.random() * 10000)}` };
}
function readBest(race) {
  const best = storage.get('best'), { timeMs, splits, inputs } = best;
  return best.race === race && Number.isInteger(timeMs) && Array.isArray(splits) && typeof inputs === 'string' ? best : null;
}

// `leaderboard` is the server's address, if there is one, and `tracks` are the ones
// that take turns. Both come from race.json.
export async function openBoard({ leaderboard, tracks }) {
  const player = readPlayer();
  storage.set('player', player);

  // This goes as plain text. For anything else, a browser first asks another website for
  // permission, which would double the number of requests.
  async function ask(what, question, options) {
    const response = await fetch(leaderboard + what, { method: 'POST', body: JSON.stringify(question), ...options });
    return { status: response.status, ...await response.json() };
  }

  // The leaderboard knows the time for certain, but the race does not wait long for it.
  const first = leaderboard && await ask('board', { player: player.id }, { signal: AbortSignal.timeout(3000) }).catch(() => null);
  const answered = Number.isInteger(first?.now);
  const { day, track, race, msLeft } = raceAt(answered ? first.now : Date.now(), tracks);
  // This computer's own clock may be wrong, but it does count correctly.
  const endsAt = Date.now() + msLeft;

  let best = readBest(race);      // { race, timeMs, splits, inputs, sent }
  let over = false;

  // Sends the best run if the server does not have it yet, and otherwise asks how
  // the board looks now. A run that could not be sent simply goes along next time.
  async function sync() {
    if (!leaderboard) return show('standing', 'Your best time stays on this computer');
    const run = best?.sent === false ? best : null;
    try {
      take(run
        ? await ask('run', { race, player: player.id, name: player.name, inputs: run.inputs }, { keepalive: true })    // arrives even if the page is closed right now
        : await ask('board', { player: player.id }), run);
    } catch {
      show('standing', run ? 'No connection. Your time will be sent later.' : 'No connection.', 'bad');
    }
  }
  // One at a time, so that answers cannot overtake each other.
  let queue = Promise.resolve();
  const syncSoon = () => { queue = queue.then(sync); };

  function take(answer, run) {
    if (answer.race !== race) {
      // Either a new day has begun, or the leaderboard already has a newer version of the game.
      if (raceAt(answer.now, tracks).race === race) show('standing', 'There is a new version. Please reload the page.', 'bad');
      else over = true;
      return;
    }
    if (run && [200, 422].includes(answer.status)) {
      run.sent = true;
      storage.set('best', best);
    }
    if (answer.status === 200) draw(answer);
    else show('standing', answer.error, 'bad');
  }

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
    show('next', over ? 'A new race is up!'
      : `Next race in ${Math.floor(left / 3600)}:${pad(Math.floor(left / 60) % 60)}:${pad(left % 60)}`);
  }
  countDown();
  setInterval(countDown, 1000);

  document.addEventListener('visibilitychange', () => { if (!document.hidden) syncSoon(); });
  show('race', track.name);
  if (answered && best?.sent !== false) take(first);
  else syncSoon();

  return {
    day, track,
    get best() { return best; },
    // Another race has started, so runs in this one no longer count.
    get over() { return over; },
    show(visible) { setHidden('board', !visible); },
    rename() { field.focus(); field.select(); },
    // `inputs` holds what was pressed in each tick, up to and including the last.
    finish(timeMs, splits, inputs) {
      if (!best || timeMs < best.timeMs) {
        best = { race, timeMs, splits, inputs: btoa(String.fromCharCode(...inputs)), sent: false };
        storage.set('best', best);
      }
      syncSoon();
    },
  };
}
