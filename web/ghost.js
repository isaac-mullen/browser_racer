// Racing against the ghost of a track, its quickest run, if the box in the menu is ticked.
// The leaderboard says which tracks have one, and the game shows it.
import { $, formatTime, show, storage } from './page.js';

const PATIENCE = 10_000;    // ms until it asks again for a run that did not come

export function openGhosts(game, boards) {
  const box = $('ghost'), runs = new Map();     // what was asked for last on each track: { track, best, timeMs, bytes }
  let wanted = storage.get('ghost').on === true;        // on all tracks
  let given = null;         // the run that the game shows
  let shown;

  box.addEventListener('change', () => {
    wanted = box.checked;
    storage.set('ghost', { on: wanted });
  });

  async function fetchRun(track, best) {
    const run = { track, best };
    runs.set(track, run);
    const { timeMs, recording } = await boards.ghostRun(track).catch(() => ({}));       // no connection
    if (recording) Object.assign(run, { timeMs, bytes: Uint8Array.from(atob(recording), (byte) => byte.charCodeAt(0)) });
    else setTimeout(() => { if (runs.get(track) === run) runs.delete(track); }, PATIENCE);
  }

  function give(run) {
    const bytes = run?.bytes ?? [], room = game._game_ghost_room(bytes.length);
    game.HEAPU8.set(bytes, room);
    given = game._game_ghost() ? run : null;
    if (run && !given) run.bytes = null;        // from another version, and of no use to this one
  }

  $('rival').hidden = false;
  return {
    toggle: () => box.click(),
    // Once a frame. `track` is the one chosen in the menu, and `loaded` the one that the game
    // has up, which may be a moment behind.
    update(track, loaded, driving) {
      const there = boards.ghostTime(track), now = `${there}${wanted}`;
      if (shown !== now) {
        shown = now;
        box.disabled = !there;
        box.checked = !!there && wanted;
        show('ghost-note', there ? `Race ghost ${formatTime(there)}` : there === 0 ? 'No ghost yet' : 'Race ghost');
      }
      // It never changes in the middle of a run. But it may come late, as the game knows
      // where it is by then.
      if (driving && given?.track === loaded) return;
      const best = wanted && boards.ghostTime(loaded), run = runs.get(loaded);
      if (best && run?.best !== best) fetchRun(loaded, best);
      const ready = best && run?.best === best && run.bytes ? run : null;
      if (given !== ready) give(ready);
    },
    time: () => given?.timeMs,
  };
}
