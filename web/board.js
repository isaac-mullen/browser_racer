// Today's race: your best run, the leaderboard, your name and the countdown to
// the next race.
import { $, formatGap, formatTime, setHidden, show, storage } from './page.js';
import { raceAt } from './today.js';

const FEW = 5;      // places on the start screen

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
  let known = { total: 0, you: 0, rows: [] };     // what the leaderboard said last, see server/scores.mjs
  let size = '';                  // of the board: 'small' on the start screen, 'full' after a race, or hidden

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
      over = raceAt(answer.now, tracks).race !== race;
      return show('standing', over ? 'This race is over' : 'There is a new version. Please reload the page.', 'bad');
    }
    if (run && [200, 422].includes(answer.status)) {
      run.sent = true;
      storage.set('best', best);
    }
    if (answer.status !== 200) return show('standing', answer.error, 'bad');
    const { total, you } = known = answer;
    draw();
    show('standing', !total ? 'No times yet. Be first!'
      : you ? `You are ${you} of ${total}` : `${total} ${total === 1 ? 'racer' : 'racers'} so far`);
  }

  function draw() {
    const { total, you, rows } = known, full = size === 'full', drawn = [];
    const mine = rows.find(({ rank }) => rank === you)?.timeMs;
    const line = (...texts) => {
      const row = document.createElement('tr');
      for (const text of texts) row.insertCell().textContent = text;
      drawn.push(row);
      return row;
    };
    // The places that are left out, if there are any before this one.
    let last = 0;
    const skipTo = (rank) => { if (rank > last + 1) line('', `··· ${rank - last - 1} more ···`, '', '').className = 'more'; };
    for (const { rank, name, timeMs } of rows) {
      if (!full && rank > FEW && rank !== you) continue;
      skipTo(rank);
      // The third text is how far that is from your own time. Only the end screen has room for it.
      const row = line(rank, name, !you ? '' : rank === you ? 'You' : formatGap(timeMs - mine), formatTime(timeMs));
      if (rank === you) row.className = 'you';
      last = rank;
    }
    if (full) skipTo(total + 1);
    $('rows').replaceChildren(...drawn);
    centre();
  }

  // The list scrolls by whole rows. It begins with your own place in the middle, and those
  // just ahead and behind around it.
  const list = $('list'), lines = $('rows').rows;
  const height = () => lines[0]?.getBoundingClientRect().height || 1;
  const scrollTo = (line) => { list.scrollTop = Math.round(line) * height(); };
  function centre() {
    setHidden('scroll', list.scrollHeight <= list.clientHeight);
    scrollTo([...lines].findIndex((line) => line.className === 'you') - (list.clientHeight / height() - 1) / 2);
  }
  new ResizeObserver(centre).observe(list);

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
    show('again', over ? 'Join it' : 'Race again');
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
    show(wanted) {
      if (size === wanted) return;
      size = wanted;
      setHidden('board', !size);
      $('board').className = size;
      draw();
    },
    scroll: (by) => scrollTo(list.scrollTop / height() + by),
    rename() { field.focus(); field.select(); },
    // `inputs` holds what was pressed in each tick, up to and including the last, unless
    // the run was too long to count.
    finish(timeMs, splits, inputs) {
      const gap = best ? formatGap(timeMs - best.timeMs) : '';
      show('lap', formatTime(timeMs));
      if (!inputs) show('verdict', 'Runs over 5 minutes do not count', 'bad');
      else if (best && timeMs >= best.timeMs) show('verdict', `${gap} to your best ${formatTime(best.timeMs)}`);
      else {
        show('verdict', best ? `New best! ${gap}` : 'Your first time today', 'good');
        best = { race, timeMs, splits, inputs: btoa(String.fromCharCode(...inputs)), sent: false };
        storage.set('best', best);
        show('standing', 'Sending your time...');
      }
      syncSoon();
    },
  };
}
