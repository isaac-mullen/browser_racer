// The leaderboards, one for each track: everyone's times, your best runs and your name.
import { $, formatGap, formatTime, setHidden, show, storage } from './page.js';

const FEW = 5;      // places in the menu

// Reads what is kept from an earlier visit. On itch.io every game shares one storage, so
// anything might be in there.
function readPlayer() {
  const { id, name } = storage.get('player');
  if (typeof id === 'string' && /^[0-9a-f]{32}$/.test(id) && typeof name === 'string') return { id, name };
  // The id is what proves that a score is yours, so it is never shown to anyone.
  const bytes = Array.from(crypto.getRandomValues(new Uint8Array(16)), (byte) => byte.toString(16).padStart(2, '0'));
  return { id: bytes.join(''), name: `Racer ${Math.floor(Math.random() * 10000)}` };
}

// Your best run on a track. The mark stands for the track and the physics together: a run
// from another version could not be checked any more, and its checkpoints may have moved.
function readBest({ name, mark }) {
  const best = storage.get('best ' + name), { timeMs, splits = [], inputs = '' } = best;
  return best.mark === mark && Number.isInteger(timeMs) && Array.isArray(splits) && typeof inputs === 'string' ? best : null;
}

// `leaderboard` is the server's address, if there is one, and `tracks` are { name, mark }.
// `onBest` hears of every change to your best time on a track.
export function openBoards(leaderboard, tracks, onBest) {
  const player = readPlayer();
  storage.set('player', player);

  // { mark, timeMs, splits, inputs } or null for each track. The splits are missing if only
  // the leaderboard still knew the time, and the inputs are there until it has the run.
  const bests = new Map(tracks.map((track) => [track, readBest(track)]));
  // Runs that are not your best, but may be the quickest that the leaderboard gets to see, and
  // so the ghost: { timeMs, inputs }. They are only worth a try and forgotten with the page.
  const spare = new Map();
  let known;                  // what the leaderboard said last, by the tracks' names, see server/scores.mjs
  let trouble = '';           // or why it did not
  let track, size = '';       // what is on show: 'small' in the menu, 'full' after a race, or nothing

  function keep(track, best) {
    bests.set(track, best);
    storage.set('best ' + track.name, best);
    onBest(track, best?.timeMs);
  }

  // This goes as plain text. For anything else, a browser first asks another website for
  // permission, which would double the number of requests.
  async function ask(what, question, options) {
    const { id, name } = storage.get('player');
    if (id === player.id && typeof name === 'string') player.name = name;       // it may have changed in another tab
    const response = await fetch(leaderboard + what, { method: 'POST', body: JSON.stringify({ player: player.id, name: player.name, ...question }), ...options });
    return { status: response.status, ...await response.json() };
  }

  // Sends every run that the leaderboard should have and does not yet, one after the other, and
  // otherwise asks how the boards look now. What could not be sent simply goes next time.
  async function sync() {
    const unsent = [bests, spare].flatMap((runs) => tracks.map((track) => [track, runs.get(track)])).filter(([, run]) => run?.inputs);
    trouble = '';
    try {
      if (!unsent.length) take(await ask('boards'));
      for (const [track, run] of unsent) {
        const { name, mark } = track;
        const answer = await ask('run', { track: name, mark, inputs: run.inputs }, { keepalive: true });    // arrives even if the page is closed right now
        if (spare.get(track) === run) spare.delete(track);
        if (bests.get(track) === run) {         // and not a better one by now
          if (answer.status === 200) keep(track, { mark, timeMs: run.timeMs, splits: run.splits });
          if (answer.status === 400 || answer.status === 422) keep(track, null);        // it proves nothing, and never will
        }
        take(answer);
      }
    } catch {
      trouble = [...bests.values()].some((best) => best?.inputs) ? 'No connection. Your time will be sent later.' : 'No connection.';
    }
    draw();
  }
  // One at a time, so that answers cannot overtake each other.
  let queue = Promise.resolve();
  const syncSoon = () => { if (leaderboard) queue = queue.then(sync); };

  function take({ status, error, boards }) {
    if (status !== 200) return void (trouble = error);
    known = boards;
    for (const track of tracks) {
      const { rows = [], you } = boards[track.name] ?? {}, best = bests.get(track);
      // What the leaderboard has is what counts, so a time that was deleted there is gone here too.
      const timeMs = rows.find(({ rank }) => rank === you)?.timeMs;
      if (!best?.inputs && best?.timeMs !== timeMs) keep(track, timeMs ? { mark: track.mark, timeMs } : null);
    }
  }

  function draw() {
    if (!size) return;
    const { mark, total = 0, you = 0, rows = [] } = known?.[track.name] ?? {}, full = size === 'full', drawn = [];
    const mine = rows.find(({ rank }) => rank === you)?.timeMs;
    const line = (...texts) => {
      const row = document.createElement('tr');
      for (const text of texts) row.insertCell().textContent = text;
      drawn.push(row);
      return row;
    };
    // The places that are left out, if there are any before this one.
    let last = 0;
    const skipTo = (rank) => {
      if (rank === last + 1) return;
      const row = line(`··· ${rank - last - 1} more ···`);
      row.className = 'more';
      row.cells[0].colSpan = 4;
    };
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
    show('track', track.name);
    const wrong = trouble || (known && mark !== track.mark ? 'There is a new version. Please reload the page.' : '');
    show('standing', !leaderboard ? 'Your best time stays on this computer'
      : wrong || (bests.get(track)?.inputs ? 'Sending your time...'
        : !known ? '' : !total ? 'No times yet. Be first!'
          : you ? `You are ${you} of ${total}` : `${total} ${total === 1 ? 'racer' : 'racers'} so far`), wrong ? 'bad' : '');
    if (document.activeElement !== field) field.value = player.name;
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
  field.addEventListener('change', () => {
    player.name = field.value = field.value.trim() || player.name;
    storage.set('player', player);
    syncSoon();         // the name goes with every question, and changes on all boards
  });

  document.addEventListener('visibilitychange', () => { if (!document.hidden) syncSoon(); });
  for (const [track, best] of bests) onBest(track, best?.timeMs);
  syncSoon();

  // The time of the ghost on a track: 0 if there is none, and nothing until the leaderboard
  // has answered.
  function ghostTime(track) {
    const { mark, ghost } = known?.[track.name] ?? {};
    return mark && (mark === track.mark ? ghost : 0);
  }

  return {
    best: (track) => bests.get(track),
    ghostTime,
    ghostRun: (track) => ask('ghost', { track: track.name }),       // { timeMs, recording }
    refresh: syncSoon,
    show(wanted, wantedSize) {
      if (track === wanted && size === wantedSize) return;
      track = wanted;
      size = wantedSize;
      setHidden('board', !size);
      $('board').className = size;
      draw();
    },
    scroll: (by) => scrollTo(list.scrollTop / height() + by),
    rename() { field.focus(); field.select(); },
    // `inputs` holds what was pressed in each tick, up to and including the last, unless
    // the run was too long to count.
    finish(track, timeMs, splits, inputs) {
      const best = bests.get(track), gap = best ? formatGap(timeMs - best.timeMs) : '';
      const run = inputs && { timeMs, inputs: btoa(String.fromCharCode(...inputs)) };
      show('lap', formatTime(timeMs));
      if (!run) show('verdict', 'Runs over 5 minutes do not count', 'bad');
      else if (best && timeMs >= best.timeMs) {
        show('verdict', `${gap} to your best ${formatTime(best.timeMs)}`);
        // Your best may be older than ghosts, and then the leaderboard has no run of it.
        const quickest = Math.min(ghostTime(track) || Infinity, spare.get(track)?.timeMs ?? Infinity, best.inputs ? best.timeMs : Infinity);
        if (timeMs < quickest) spare.set(track, run);
      } else {
        show('verdict', best ? `New best! ${gap}` : 'Your first time on this track', 'good');
        spare.delete(track);
        keep(track, { mark: track.mark, splits, ...run });
      }
      syncSoon();
    },
  };
}
