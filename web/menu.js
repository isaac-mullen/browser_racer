// The first screen, where the player picks a track, and what goes with each of them.
import { $, formatTime, params, storage } from './page.js';

// In the order of the menu. `song` is one that music-worker.js makes, and `theme` is how a
// track looks until the player picks another look for it, see src/theme.cpp. The picture
// is web/pictures/NAME.png, 240 x 120 pixels.
const STYLES = {
  skyline: { song: 'arcade', theme: 'Neon' },
  shoreline: { song: 'coast', theme: 'Midnight' },
  frostline: { song: 'frost', theme: 'Acid' },
};
const PLAIN = STYLES.skyline;       // for tracks without a line of their own, which come last

const MAP = { width: 72, height: 52 };      // of the drawing on a card, in game pixels

// Reads from a track's file where its roads run: lines that begin with a number are points
// on the main road and then, after each line that says "branch", on another way.
function readRoads(text) {
  const roads = [[]];
  for (const line of text.split('\n')) {
    const [x, z] = line.trim().split(/\s+/);
    if (x === 'branch') roads.push([]);
    else if (x && Number.isFinite(+x)) roads.at(-1).push([+x, +z]);
  }
  return roads;
}

const lengthOf = (road) => road.reduce((sum, [x, z], i) => sum + (i && Math.hypot(x - road[i - 1][0], z - road[i - 1][1])), 0);

// The shape of the track in whole pixels, like the map in the game.
function drawMap(roads) {
  const canvas = Object.assign(document.createElement('canvas'), MAP), pen = canvas.getContext('2d');
  const [xs, zs] = [0, 1].map((axis) => roads[0].map((point) => point[axis]));
  const left = Math.min(...xs), top = Math.min(...zs), width = Math.max(...xs) - left, height = Math.max(...zs) - top;
  const scale = Math.min((MAP.width - 6) / width, (MAP.height - 6) / height);
  const spot = ([x, z]) => [(MAP.width - width * scale) / 2 + (x - left) * scale, (MAP.height - height * scale) / 2 + (z - top) * scale];
  const stamp = ([x, y], size, colour) => {
    pen.fillStyle = colour;
    pen.fillRect(Math.round(x - size / 2), Math.round(y - size / 2), size, size);
  };
  const paint = (road, size, colour) => road.map(spot).forEach(([x, y], i, all) => {
    const [fromX, fromY] = all[Math.max(i - 1, 0)], steps = Math.ceil(2 * Math.hypot(x - fromX, y - fromY)) || 1;
    for (let step = 1; step <= steps; step++) stamp([fromX + (x - fromX) * step / steps, fromY + (y - fromY) * step / steps], size, colour);
  });
  for (const road of roads) paint(road, 3, '#213');
  for (const road of roads.slice(1)) paint(road, 1, '#a9a3d6');
  paint(roads[0], 1, '#fff');
  for (const [size, colour] of [[5, '#213'], [3, '#fc2']]) stamp(spot(roads[0].at(-1)), size, colour);
  for (const [size, colour] of [[5, '#213'], [3, '#f34']]) stamp(spot(roads[0][0]), size, colour);
  return canvas;
}

// `tracks` are { name, text }, and come back in the order of the menu and with their styles.
export function styled(tracks) {
  const known = Object.keys(STYLES).flatMap((name) => tracks.filter((track) => track.name === name));
  return [...known, ...tracks.filter((track) => !known.includes(track))].map((track) => ({ ...PLAIN, ...STYLES[track.name], ...track }));
}

// The track to begin with: the one in the address, as in ?track=frostline, or else the
// one from last time.
export const firstOf = (tracks) => [params.get('track'), storage.get('track').name]
  .map((name) => tracks.find((track) => track.name === name)).find(Boolean) ?? tracks[0];

// Shows a card for each track, and tells `onPick` when one is clicked.
export function openMenu(tracks, onPick) {
  const cards = new Map(), row = $('cards');
  for (const track of tracks) {
    const card = document.createElement('button'), roads = readRoads(track.text);
    const add = (tag, className, text = '') => card.appendChild(Object.assign(document.createElement(tag), { className, textContent: text }));
    const picture = Object.assign(add('img', 'picture'), { alt: '' });
    picture.addEventListener('error', () => picture.remove());
    picture.src = new URL(`pictures/${track.name}.png`, import.meta.url);
    card.append(drawMap(roads));
    add('span', 'time');
    add('span', 'name', track.name);
    add('span', 'length', `${(lengthOf(roads[0]) / 1000).toFixed(1)} km`);
    card.type = 'button';
    card.tabIndex = -1;
    card.addEventListener('click', () => onPick(track));
    cards.set(track, card);
  }
  row.replaceChildren(...cards.values());

  // If there are more cards than fit, the chosen one goes to the middle.
  let chosen;
  const centre = () => { if (chosen) row.scrollTo({ left: chosen.offsetLeft - (row.clientWidth - chosen.offsetWidth) / 2 }); };
  new ResizeObserver(centre).observe(row);

  return {
    mark(track) {
      chosen?.classList.remove('chosen');
      chosen = cards.get(track);
      chosen.classList.add('chosen');
      centre();
    },
    // The track that is so many cards further on.
    beside: (track, by) => tracks.at((tracks.indexOf(track) + by) % tracks.length),
    showTime(track, timeMs) { cards.get(track).querySelector('.time').textContent = timeMs ? formatTime(timeMs) : ''; },
  };
}
