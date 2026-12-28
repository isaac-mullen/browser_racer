// A background thread that plays the whole soundtrack into memory once, so that
// the game never has to wait for it.
import { RATE, renderMusic } from './music.js';

const ears = renderMusic();
postMessage({ rate: RATE, ears }, ears.map((ear) => ear.buffer));
