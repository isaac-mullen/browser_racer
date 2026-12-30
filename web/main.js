import { createSound } from './audio.js';
import { openBoard } from './board.js';
import createGame from './game.js';
import { $, flash, formatGap, formatTime, params, setHidden, show, storage } from './page.js';
import { raceAt } from './today.js';

const TICKS_PER_SECOND = 120, TICK_MS = 1000 / TICKS_PER_SECOND;
const LONGEST_RUN = 300 * TICKS_PER_SECOND;     // the server takes no longer ones
const LEFT = 1, RIGHT = 2, THROTTLE = 4, BRAKE = 8, DRIFT = 16, NITRO = 32;
const KEYS = {
  ArrowLeft: LEFT, ArrowRight: RIGHT, ArrowUp: THROTTLE, ArrowDown: BRAKE,
  KeyA: LEFT, KeyD: RIGHT, KeyW: THROTTLE, KeyS: BRAKE,
  Space: DRIFT, ShiftLeft: NITRO,
};
const COMMANDS = ['KeyR', 'KeyT', 'KeyN', 'KeyM'];
const SCROLL = { ArrowUp: -1, ArrowDown: 1, KeyW: -1, KeyS: 1 };        // rows, on the end screen
const BOARD_DELAY = 1200;   // ms after the finish until the leaderboard covers the screen
const LIGHTS = 14;          // on the nitrous bar, 8 game pixels wide as drawn in style.css
const TURBOS = ['', 'yellow', 'blue', 'purple'];        // what the levels of a mini turbo look like
const touch = matchMedia('(hover: none) and (pointer: coarse)');        // a phone or a tablet
const sound = createSound();

// ------------------------------------------------------------------------ keys

// Key presses wait here with the moment they happened, and each tick takes the
// ones that belong to it. That way a quick tap counts for as long as it was
// really held, whatever the frame rate.
const waiting = [];
const held = [];        // key codes, oldest first
let tapped = 0;         // pressed since the last tick, even if already let go
let scroll = null;      // moves the leaderboard by some rows, while it covers the screen
let scrollKey = '';     // the latest key pressed since then: one still held from the race does not scroll

function onKey(event) {
  // This runs before the game library's own listener, which would otherwise
  // swallow Backspace and Tab for the whole page.
  event.stopImmediatePropagation();
  sound.wake();
  const down = event.type === 'keydown';
  if (event.target instanceof Element && event.target.matches('input:not([type=range])')) {
    if ((event.key === 'Enter' || event.key === 'Escape') && !event.isComposing) event.target.blur();
    if (down) return;       // a key let go still counts: it may have been held since before
  }
  if (event.ctrlKey || event.metaKey || event.altKey) return;
  if (!KEYS[event.code] && !COMMANDS.includes(event.code)) return;
  event.preventDefault();
  if (down && !event.repeat) scrollKey = scroll ? event.code : '';
  if (down && scroll && event.code === scrollKey && SCROLL[event.code]) scroll(SCROLL[event.code]);
  if (!event.repeat) waiting.push({ code: event.code, down, at: event.timeStamp });
}
addEventListener('keydown', onKey, true);
addEventListener('keyup', onKey, true);
addEventListener('blur', () => { waiting.length = held.length = 0; });
// Inside another page, as on itch.io, keys only come here once the game has the focus.
addEventListener('pointerdown', () => focus());
focus();

function applyKey({ code, down }) {
  const index = held.indexOf(code);
  if (index >= 0) held.splice(index, 1);
  if (down) {
    held.push(code);
    tapped |= KEYS[code];
  }
}

function inputForTick() {
  let input = tapped;
  for (const code of held) input |= KEYS[code];
  tapped = 0;
  // With both directions down, the latest press wins. Fingers overlap when
  // changing direction, and the car should answer straight away.
  if ((input & LEFT) && (input & RIGHT)) {
    const latest = held.findLast((code) => KEYS[code] & (LEFT | RIGHT));
    if (latest) input &= ~(LEFT | RIGHT) | KEYS[latest];
  }
  return input;
}

// ------------------------------------------------------------------------ page

let gauge;
function showNitrous(share, burning) {
  const lights = Math.ceil(share * LIGHTS), now = `${lights}${burning}`;      // the last light stays until the tank is empty
  if (gauge === now) return;
  gauge = now;
  $('nitrous').className = burning ? 'burning' : lights ? '' : 'empty';
  $('supply').style.width = `calc(${lights * 8} * var(--px))`;
}

async function get(path) {
  const response = await fetch(new URL(path, import.meta.url));
  if (!response.ok) throw new Error(`${path}: ${response.status}`);
  return response;
}

// ------------------------------------------------------------------------ game

// What to drive. Only the server on your own computer lists tracks for practice, which
// ?track= and ?dev=1 then open. Times made there do not count.
async function findRace() {
  const about = await (await get('race.json')).json();
  const dev = !!about.practice && params.has('dev'), practice = !!about.practice && (dev || params.has('track'));
  const board = practice ? null : await openBoard(about);
  const { day, track: { name } } = board ?? raceAt(Date.now(), about.tracks);
  const track = practice && params.get('track') || name;
  const trackText = await (await get(`tracks/${encodeURIComponent(track)}.txt`)).text();
  sound.prepare(track);
  return { dev, practice, board, day, track, trackText, tracks: about.practice };
}

async function start() {
  const canvas = $('canvas');
  if (!document.createElement('canvas').getContext('webgl')) throw new Error('It needs WebGL, which this browser has turned off.');
  const [game, { dev, practice, board, day, track, trackText, tracks }] = await Promise.all([createGame({ canvas }), findRace()]);
  const resize = (apply) => {
    const ratio = Math.min(devicePixelRatio, 2);
    const pixel = apply(Math.round(innerWidth * ratio), Math.round(innerHeight * ratio)) / ratio;
    // The page draws on the same pixel grid as the game, unless the window is so
    // small that nothing would fit.
    const px = Math.min(pixel, innerWidth / 320, innerHeight / 300);
    document.documentElement.style.setProperty('--px', `${px}px`);
    // The start screen has its message between the two panels or above them, whichever
    // leaves more room. A phone has only one panel.
    const fit = (size) => size >= px || size * ratio < 2 ? Math.min(px, size) : Math.floor(size * ratio) / ratio;
    const phone = touch.matches, between = fit((innerWidth - (phone ? 184 : 128) * px) / 464);
    const above = fit(Math.min(innerWidth / (phone ? 240 : 472), (innerHeight - 156 * px) / 189));
    document.documentElement.style.setProperty('--fine', `${Math.max(between, above)}px`);
    $('hud').className = `${innerWidth / px < 630 ? 'narrow' : ''} ${above > between ? 'stacked' : ''}`;
  };
  resize((width, height) => { game._game_init(width, height); return game._game_resize(width, height); });
  addEventListener('resize', () => resize(game._game_resize));
  const calm = matchMedia('(prefers-reduced-motion: reduce)');
  game._game_calm(calm.matches);
  calm.addEventListener('change', () => game._game_calm(calm.matches));
  // The game library cancels clicks on the canvas, so typing would never lose focus.
  canvas.addEventListener('pointerdown', () => document.activeElement?.blur());

  const error = game.cwrap('game_load', 'string', ['string'])(trackText);
  if (error) throw new Error(`Track ${track}: ${error}`);
  if (dev) showTuning(game, tracks, track);
  const nextTheme = dressUp(game, day);
  $('loading').hidden = true;
  $('hud').hidden = false;

  let best = board?.best;     // { timeMs, splits }
  const pressed = new Uint8Array(LONGEST_RUN);    // what this run was driven with, tick by tick, countdown and all
  let length = 0;
  let ready = false;          // nothing happens until the player first asks for it
  let nextTick = performance.now(), lastFrame = nextTick, splitUntil = 0, boardFrom = Infinity;
  let launch = 0;             // how good the start was: 0 to 1
  let refilled = false;       // whether a turbo has just given back some nitrous

  const splits = () => Array.from({ length: game._game_gates_passed() }, (_, i) => game._game_split_ms(i));

  function restart() {
    if (board?.over) return location.reload();
    game._game_restart();
    ready = true;
    length = launch = 0;
    show('split', '');
    splitUntil = 0;
    boardFrom = Infinity;
  }

  const commands = {
    KeyR: restart, KeyT: nextTheme, KeyM: sound.next, KeyN: () => { if (!$('board').hidden) board.rename(); },
  };

  function tick(now) {
    const passed = game._game_gates_passed(), input = inputForTick();
    ready ||= !!(input & DRIFT);        // not the throttle, which has to wait for its moment in the countdown
    if (!ready) return;
    if (!game._game_finished()) pressed[length++] = input;
    const nitrous = game._game_nitro();
    game._game_tick(input);
    refilled ||= game._game_nitro() > nitrous + 0.01;       // much more than time alone gives back in a tick
    launch = Math.max(launch, game._game_launch());
    if (game._game_gates_passed() === passed) return;
    const finished = game._game_finished(), split = game._game_split_ms(passed);
    if (best) {
      const gap = split - best.splits[passed];
      show('split', formatGap(gap), gap < 0 ? 'ahead' : 'behind');
    } else {
      show('split', finished ? '' : formatTime(split));
    }
    splitUntil = finished ? Infinity : now + 2000;
    if (!finished) return;
    const timeMs = game._game_time_ms();
    if (!best || timeMs < best.timeMs) best = { timeMs, splits: splits() };
    board?.finish(timeMs, splits(), length <= LONGEST_RUN ? pressed.subarray(0, length) : null);
    boardFrom = now + BOARD_DELAY;
  }

  function frame(now) {
    requestAnimationFrame(frame);
    // After a long gap, such as a hidden tab, carry on from here instead of
    // racing through the missed time.
    if (now - nextTick > 250) nextTick = now;

    while (nextTick <= now) {
      while (waiting.length && waiting[0].at <= nextTick) {
        const key = waiting.shift();
        if (KEYS[key.code]) applyKey(key);
        else if (key.down) commands[key.code]();
      }
      tick(nextTick);
      nextTick += TICK_MS;
    }

    if (now > splitUntil) show('split', '');
    const finished = game._game_finished(), started = game._game_started();
    show('time', formatTime(finished ? game._game_time_ms() : game._game_ticks() * TICK_MS));
    const turbo = game._game_turbo();
    show('kmh', String(Math.round(game._game_speed() * 3.6)), turbo < 0.1 ? '' : TURBOS[game._game_turbo_level()]);
    const seconds = Math.ceil(game._game_countdown()), justStarted = !!started && game._game_ticks() < 0.9 * TICKS_PER_SECOND;
    const counting = ready && !started;
    show('count', counting ? String(seconds) : justStarted ? 'GO!' : '', counting ? `n${seconds}` : 'go');
    const boosting = !!game._game_boosting();
    showNitrous(game._game_nitro(), boosting);
    if (refilled && !calm.matches) $('supply').animate({ backgroundColor: ['#fff', '#3af', '#fff', '#3af'], easing: 'steps(1)' }, 450);
    refilled = false;
    const driving = !!started && !finished;
    scroll = now >= boardFrom && board ? board.scroll : null;
    board?.show(scroll ? 'full' : ready ? '' : 'small');
    show('best', (practice ? `Practice: ${track}\n` : '') + (best && (practice || driving || counting) ? `Best ${formatTime(best.timeMs)}` : ''));
    const missed = driving && !!game._game_missed_gate();
    show('message', !driving && board?.over ? 'A new race is up!\nPress R to join it'
      : finished ? 'Finish!\nPress R to go again'
      : !ready ? (touch.matches ? 'You need a keyboard:\nplease use a computer' : document.hasFocus() ? 'Press spacebar\nto start' : 'Click here\nto play')
      : justStarted && launch ? (launch > 0.95 ? 'Perfect start!' : 'Good start!')
      : missed ? 'Missed a checkpoint\nGo back, or press R' : '', (!ready && !touch.matches) || missed ? 'blink' : justStarted ? 'start' : '');
    setHidden('keys', ready || dev || touch.matches);

    game._game_draw(1 - (nextTick - now) / TICK_MS, Math.min((now - lastFrame) / 1000, 0.1));
    lastFrame = now;
    sound.update({
      revs: game._game_revs(), gear: game._game_gear(), throttle: !!game._game_throttle(), skid: game._game_skid(), turbo,
      boosting, driving, count: counting ? seconds : justStarted ? 0 : -1,
    });
  }
  requestAnimationFrame(frame);
}

// ---------------------------------------------------------------------- theme

// The date picks how the world looks. Another choice lasts until the day ends,
// and ?theme=ember shows a certain one. Returns a function that moves to the next.
function dressUp(game, day) {
  const nameOf = game.cwrap('game_theme_name', 'string', ['number']);
  const names = Array.from({ length: game._game_theme_count() }, (_, i) => nameOf(i));
  const find = (name) => names.findIndex((known) => known.toLowerCase() === String(name).toLowerCase());
  const chosen = storage.get('theme');
  let theme = find(params.get('theme'));
  if (theme < 0 && chosen.day === day) theme = find(chosen.name);
  if (theme < 0) {
    // One step a day and one more each round, so a track comes back looking different.
    const days = Date.parse(day) / 864e5;
    theme = (days + Math.floor(days / names.length)) % names.length;
  }
  game._game_theme(theme);

  return () => {
    theme = (theme + 1) % names.length;
    game._game_theme(theme);
    storage.set('theme', { day, name: names[theme] });
    flash(names[theme]);
  };
}

// --------------------------------------------------------------------- ?dev=1

// A choice of tracks, and live sliders for every handling value, remembered
// between visits.
function showTuning(game, tracks, track) {
  const form = $('dev'), rows = [];
  const before = storage.get('tuning'), saved = {};
  const nameOf = game.cwrap('game_tune_name', 'string', ['number']);

  const menu = document.createElement('select'), choice = document.createElement('label');
  menu.append(...tracks.map((name) => new Option(name, name, false, name === track)));
  menu.addEventListener('change', () => { params.set('track', menu.value); location.search = params; });
  choice.append('track', menu);
  const hint = Object.assign(document.createElement('p'), { textContent: 'Handling: changes apply as you drive' });
  const list = document.createElement('div'), buttons = document.createElement('footer');
  form.append(choice, hint, list, buttons);

  for (let i = 0; i < game._game_tune_count(); i++) {
    const name = nameOf(i), usual = game._game_tuned(i);
    const row = document.createElement('label'), value = document.createElement('output');
    const slider = Object.assign(document.createElement('input'), {
      type: 'range', min: game._game_tune_min(i), max: game._game_tune_max(i), step: 'any',
    });
    const set = (number) => {
      number = Number(number.toPrecision(3));
      game._game_tune(i, number);
      slider.value = number;
      value.textContent = number;
      row.classList.toggle('changed', number !== usual);
      if (number === usual) delete saved[name];
      else saved[name] = number;
      storage.set('tuning', saved);
    };
    slider.addEventListener('input', () => set(slider.valueAsNumber));
    row.append(name, slider, value);
    list.append(row);
    rows.push(() => set(usual));
    set(before[name] ?? usual);
  }

  const button = (label, action) => {
    const element = Object.assign(document.createElement('button'), { type: 'button', textContent: label });
    element.addEventListener('click', () => { action(element); element.blur(); });
    buttons.append(element);
  };
  button('Reset', () => rows.forEach((reset) => reset()));
  button('Copy changes', async (element) => {
    await navigator.clipboard.writeText(JSON.stringify(saved, null, 2));
    element.textContent = 'Copied';
    setTimeout(() => { element.textContent = 'Copy changes'; }, 1000);
  });
  form.hidden = false;
}

start().catch((error) => {
  console.error(error);
  $('loading').hidden = true;
  $('problem').textContent = 'The game could not start. ' + error.message;
  $('problem').hidden = false;
});
