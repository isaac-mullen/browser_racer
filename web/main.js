import { createSound } from './audio.js';
import { openBoards } from './board.js';
import createGame from './game.js';
import { openGhosts } from './ghost.js';
import { firstOf, openMenu, styled } from './menu.js';
import { $, flash, formatGap, formatTime, params, setHidden, show, storage } from './page.js';

const TICKS_PER_SECOND = 120, TICK_MS = 1000 / TICKS_PER_SECOND;
const LONGEST_RUN = 300 * TICKS_PER_SECOND;     // the server takes no longer ones
const LEFT = 1, RIGHT = 2, THROTTLE = 4, BRAKE = 8, DRIFT = 16, NITRO = 32;
const KEYS = {
  ArrowLeft: LEFT, ArrowRight: RIGHT, ArrowUp: THROTTLE, ArrowDown: BRAKE,
  KeyA: LEFT, KeyD: RIGHT, KeyW: THROTTLE, KeyS: BRAKE,
  Space: DRIFT, ShiftLeft: NITRO,
};
const COMMANDS = ['KeyR', 'KeyT', 'KeyN', 'KeyM', 'KeyG', 'Enter', 'Escape', 'Backspace'];
const SCROLL = { ArrowUp: -1, ArrowDown: 1, KeyW: -1, KeyS: 1 };        // rows, on the end screen
const BOARD_DELAY = 1200;   // ms after the finish until the leaderboard covers the screen
const PICK_DELAY = 180;     // and after the latest choice in the menu until that track is loaded, which takes a moment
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
  if (event.target instanceof Element && event.target.matches('input:not([type=range], [type=checkbox])')) {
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

// { leaderboard, tracks, practice }: the leaderboard's address, all tracks, and on your own
// computer also those for practice.
async function getTracks() {
  const response = await fetch(new URL('tracks.json', import.meta.url));
  if (!response.ok) throw new Error(`tracks.json: ${response.status}`);
  return response.json();
}

// ------------------------------------------------------------------------ game

async function start() {
  const canvas = $('canvas');
  if (!document.createElement('canvas').getContext('webgl')) throw new Error('It needs WebGL, which this browser has turned off.');
  const [game, about] = await Promise.all([createGame({ canvas }), getTracks()]);
  const resize = (apply) => {
    const ratio = Math.min(devicePixelRatio, 2);
    const pixel = apply(Math.round(innerWidth * ratio), Math.round(innerHeight * ratio)) / ratio;
    // The page draws on the same pixel grid as the game, unless the window is so
    // small that nothing would fit.
    const px = Math.min(pixel, innerWidth / 320, innerHeight / 300);
    document.documentElement.style.setProperty('--px', `${px}px`);
    // The menu has its message between the two panels or above them, whichever leaves more
    // room. These are the sizes it needs, in its own pixels. A phone has only one panel.
    const fit = (width, height) => {
      const size = Math.min(innerWidth / width, innerHeight / height);
      return size >= px || size * ratio < 2 ? Math.min(px, size) : Math.floor(size * ratio) / ratio;
    };
    const between = touch.matches ? 0 : fit(600, 300), above = touch.matches ? fit(240, 322) : fit(472, 322);
    document.documentElement.style.setProperty('--fine', `${Math.max(between, above)}px`);
    $('hud').classList.toggle('narrow', innerWidth / px < 420);
    $('hud').classList.toggle('stacked', above > between);
  };
  resize((width, height) => { game._game_init(width, height); return game._game_resize(width, height); });
  addEventListener('resize', () => resize(game._game_resize));
  const calm = matchMedia('(prefers-reduced-motion: reduce)');
  game._game_calm(calm.matches);
  calm.addEventListener('change', () => game._game_calm(calm.matches));
  // The game library cancels clicks on the canvas, so typing would never lose focus.
  canvas.addEventListener('pointerdown', () => document.activeElement?.blur());

  // ?dev=1 only works on your own computer. It adds the tracks for practice and sliders for
  // the handling, so times made that way do not count.
  const dev = !!about.practice && params.has('dev');
  const tracks = styled(dev ? [...about.tracks, ...about.practice] : about.tracks), menu = openMenu(tracks, pick);
  const boards = dev ? null : openBoards(about.leaderboard, tracks, menu.showTime);
  const ghosts = boards && about.leaderboard ? openGhosts(game, boards) : null;
  const practised = new Map(), bestOn = (track) => boards ? boards.best(track) : practised.get(track);      // { timeMs, splits }
  const { wear, nextTheme } = openWardrobe(game), loadTrack = game.cwrap('game_load', 'string', ['string']);
  if (dev) showTuning(game);

  let track, picked = 0;      // the one chosen in the menu, and when
  let loaded;                 // the one that the game has up, which may be a moment behind
  let racing = false;         // or in the menu
  const pressed = new Uint8Array(LONGEST_RUN);    // what this run was driven with, tick by tick, countdown and all
  let length = 0;
  let nextTick = performance.now(), lastFrame = nextTick, splitUntil = 0, boardFrom = Infinity;
  let launch = 0;             // how good the start was: 0 to 1
  let refilled = false;       // whether a turbo has just given back some nitrous

  function pick(chosen) {
    if (racing || chosen === track) return;
    track = chosen;
    picked = performance.now();
    menu.mark(track);
    sound.play(track.song, tracks.map(({ song }) => song));
    storage.set('track', { name: track.name });
  }
  function load() {
    if (loaded === track) return;
    const error = loadTrack(track.text);
    if (error) throw new Error(`Track ${track.name}: ${error}`);
    loaded = track;
    wear(track);
  }

  // Puts the car on the start line, to race or as the backdrop of the menu.
  function restart(toRace) {
    if (toRace) load();
    racing = toRace;
    game._game_restart();
    game._game_show_map(racing);
    $('hud').classList.toggle('menu', !racing);
    length = launch = 0;
    splitUntil = 0;
    boardFrom = Infinity;
  }
  const race = () => restart(true);
  function leave() {
    restart(false);
    boards?.refresh();
  }

  const always = { KeyT: () => { load(); nextTheme(track); }, KeyM: sound.next, KeyN: () => { if (!$('board').hidden) boards.rename(); } };
  const step = (by) => () => pick(menu.beside(track, by));
  const inMenu = { ...always, ArrowLeft: step(-1), KeyA: step(-1), ArrowRight: step(1), KeyD: step(1), Space: race, Enter: race, KeyR: race, KeyG: () => ghosts?.toggle() };
  const inRace = { ...always, KeyR: race, Backspace: leave, Escape: leave, Enter: () => { if (game._game_finished()) leave(); } };

  function tick(now) {
    const input = inputForTick(), passed = game._game_gates_passed();
    if (!racing) return;
    if (!game._game_finished()) pressed[length++] = input;
    const nitrous = game._game_nitro();
    game._game_tick(input);
    refilled ||= game._game_nitro() > nitrous + 0.01;       // much more than time alone gives back in a tick
    launch = Math.max(launch, game._game_launch());
    if (game._game_gates_passed() === passed) return;
    const finished = game._game_finished(), split = game._game_split_ms(passed), best = bestOn(track);
    const before = finished ? best?.timeMs : best?.splits?.[passed];
    show('split', before ? formatGap(split - before) : finished ? '' : formatTime(split), !before ? '' : split < before ? 'ahead' : 'behind');
    splitUntil = finished ? Infinity : now + 2000;
    if (!finished) return;
    const splits = Array.from({ length: passed + 1 }, (_, i) => game._game_split_ms(i));
    if (boards) boards.finish(track, split, splits, length <= LONGEST_RUN ? pressed.subarray(0, length) : null);
    else if (!best || split < best.timeMs) {
      practised.set(track, { timeMs: split, splits });
      menu.showTime(track, split);
    }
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
        if (key.down) (racing ? inRace : inMenu)[key.code]?.();
      }
      tick(nextTick);
      nextTick += TICK_MS;
    }
    if (!racing && now - picked > PICK_DELAY) load();

    if (now > splitUntil) show('split', '');
    const finished = game._game_finished(), started = game._game_started(), best = bestOn(track);
    show('time', formatTime(finished ? game._game_time_ms() : game._game_ticks() * TICK_MS));
    const turbo = game._game_turbo();
    show('kmh', String(Math.round(game._game_speed() * 3.6)), turbo < 0.1 ? '' : TURBOS[game._game_turbo_level()]);
    const seconds = Math.ceil(game._game_countdown()), justStarted = !!started && game._game_ticks() < 0.9 * TICKS_PER_SECOND;
    const counting = racing && !started;
    show('count', counting ? String(seconds) : justStarted ? 'GO!' : '', counting ? `n${seconds}` : 'go');
    const boosting = !!game._game_boosting();
    showNitrous(game._game_nitro(), boosting);
    if (refilled && !calm.matches) $('supply').animate({ backgroundColor: ['#fff', '#3af', '#fff', '#3af'], easing: 'steps(1)' }, 450);
    refilled = false;
    const driving = !!started && !finished;
    scroll = now >= boardFrom && boards ? boards.scroll : null;
    boards?.show(track, scroll ? 'full' : racing ? '' : 'small');
    ghosts?.update(track, loaded, driving || counting);
    const rivals = Object.entries({ Best: best?.timeMs, Ghost: ghosts?.time() }).filter(([, timeMs]) => timeMs);
    show('best', driving || counting ? rivals.map(([name, timeMs]) => `${name} ${formatTime(timeMs)}`).join('\n') : '');
    const missed = driving && !!game._game_missed_gate();
    show('message', !racing ? (touch.matches ? 'You need a computer with a keyboard' : document.hasFocus() ? 'Press spacebar\nto start' : 'Click here\nto play')
      : finished ? 'Finish!\nPress R to go again'
      : justStarted && launch ? (launch > 0.95 ? 'Perfect start!' : 'Good start!')
      : missed ? 'Missed a checkpoint\nGo back, or press R' : '', (!racing && !touch.matches) || missed ? 'blink' : justStarted ? 'start' : '');
    $('veil').classList.toggle('drawn', loaded !== track);

    game._game_draw(1 - (nextTick - now) / TICK_MS, Math.min((now - lastFrame) / 1000, 0.1));
    lastFrame = now;
    sound.update({
      racing, driving, revs: game._game_revs(), gear: game._game_gear(), throttle: !!game._game_throttle(), skid: game._game_skid(), turbo,
      boosting, count: counting ? seconds : justStarted ? 0 : -1,
    });
  }

  pick(firstOf(tracks));
  load();
  restart(false);
  $('loading').hidden = true;
  $('hud').hidden = false;
  requestAnimationFrame(frame);
}

// ---------------------------------------------------------------------- theme

// How the world looks. Every track has a look of its own until the player picks another,
// and ?theme=ember shows them all in a certain one.
function openWardrobe(game) {
  const nameOf = game.cwrap('game_theme_name', 'string', ['number']);
  const names = Array.from({ length: game._game_theme_count() }, (_, i) => nameOf(i));
  const find = (name) => names.findIndex((known) => known.toLowerCase() === String(name).toLowerCase());
  let theme = 0;

  return {
    wear(track) {
      theme = [params.get('theme'), storage.get('themes')[track.name], track.theme].map(find).find((i) => i >= 0) ?? 0;
      game._game_theme(theme);
    },
    nextTheme(track) {
      theme = (theme + 1) % names.length;
      game._game_theme(theme);
      storage.set('themes', { ...storage.get('themes'), [track.name]: names[theme] });
      flash(names[theme]);
    },
  };
}

// --------------------------------------------------------------------- ?dev=1

// Live sliders for every handling value, remembered between visits.
function showTuning(game) {
  const form = $('dev'), rows = [];
  const before = storage.get('tuning'), saved = {};
  const nameOf = game.cwrap('game_tune_name', 'string', ['number']);
  const hint = Object.assign(document.createElement('p'), { textContent: 'Practice: times do not count, and changes to the handling apply as you drive' });
  const list = document.createElement('div'), buttons = document.createElement('footer');
  form.append(hint, list, buttons);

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
