// A background thread that plays a whole song into memory once, so that the game never
// has to wait for it.
import * as arcade from './music.js';
import * as coast from './music-coast.js';
import { RATE } from './synth.js';

// Which track has a song of its own. All others get the arcade beat.
const SONGS = { shoreline: coast };

onmessage = ({ data: track }) => {
  const { renderMusic, START } = SONGS[track] ?? arcade, ears = renderMusic();
  postMessage({ rate: RATE, start: START, ears }, ears.map((ear) => ear.buffer));
};
