// Small helpers for everything that touches the page.
export const $ = (id) => document.getElementById(id);
export const params = new URLSearchParams(location.search);

// Some browsers are set to refuse storage. The game then simply forgets. The same
// storage may serve other games too, hence the prefix.
const own = (key) => 'browser-racer.' + key;
export const storage = {
  get(key) { try { return JSON.parse(localStorage.getItem(own(key))) ?? {}; } catch { return {}; } },
  set(key, value) { try { localStorage.setItem(own(key), JSON.stringify(value)); } catch { /* refused */ } },
};

export const formatTime = (ms) => {
  const minutes = Math.floor(ms / 60000), seconds = (ms % 60000 / 1000).toFixed(3);
  return minutes ? `${minutes}:${seconds.padStart(6, '0')}` : seconds;
};
export const formatGap = (ms) => (ms < 0 ? '-' : '+') + (Math.abs(ms) / 1000).toFixed(3);

// Only touches the page when something changed, which keeps frames cheap.
const shown = new Map();
export function show(id, text, className = '') {
  const key = className + '|' + text;
  if (shown.get(id) === key) return;
  shown.set(id, key);
  $(id).textContent = text;
  $(id).className = className;
}

export function setHidden(id, hidden) {
  if ($(id).hidden !== hidden) $(id).hidden = hidden;
}

// A word at the bottom of the screen that goes away by itself.
let timer;
export function flash(text) {
  show('flash', text);
  clearTimeout(timer);
  timer = setTimeout(() => show('flash', ''), 1500);
}
