// A background thread that plays a whole song into memory once, so that the game never
// has to wait for it. Which track has which song is in menu.js.
import * as arcade from './music.js';
import * as coast from './music-coast.js';
import * as frost from './music-frost.js';
import { RATE } from './synth.js';

const SONGS = { arcade, coast, frost };

onmessage = ({ data: song }) => {
  const { renderMusic, START } = SONGS[song], ears = renderMusic();
  postMessage({ rate: RATE, start: START, ears }, ears.map((ear) => ear.buffer));
};
