// What the songs are made from: notes, waves, filters and drums.

export const RATE = 32000;                  // samples a second

// ----------------------------------------------------------------------- notes

const NAMES = { C: 0, 'C#': 1, D: 2, 'D#': 3, E: 4, F: 5, 'F#': 6, G: 7, 'G#': 8, A: 9, 'A#': 10, B: 11 };
export const noteOf = (name) => NAMES[name.slice(0, -1)] + 12 * (Number(name.at(-1)) + 1);
export const hz = (note) => 440 * 2 ** ((note - 69) / 12);

// Tunes are pairs of a note and its length in steps, sixteenths of a bar. A dash is a
// rest. `read` turns the note's name into whatever the tune is made of.
export const tune = (text, read = noteOf) => {
  const words = text.trim().split(/\s+/), notes = [];
  for (let i = 0, at = 0; i < words.length; at += Number(words[i + 1]), i += 2)
    if (words[i] !== '-') notes.push({ at, note: read(words[i]), steps: Number(words[i + 1]) });
  return notes;
};

// ----------------------------------------------------------------------- waves

let seed = 1;
export function noise() {      // -1 to 1, the same every time
  seed ^= seed << 13; seed ^= seed >>> 17; seed ^= seed << 5;
  return seed / 2147483648;
}

// How far a wave is into its turn, once it has made x of them.
export const fraction = (x) => x - Math.floor(x);

// One turn of a sawtooth wave. Rounding off its jump keeps it from sounding harsh.
export function saw(phase, slope) {
  const value = 2 * phase - 1;
  if (phase < slope) return value + (phase / slope - 1) ** 2;
  if (phase > 1 - slope) return value - ((phase - 1) / slope + 1) ** 2;
  return value;
}

// A square wave, or a narrower pulse: it is high for `duty` of the time.
export const square = (phase, slope, duty = 0.5) => saw(phase, slope) - saw(fraction(phase + duty), slope);
export const triangle = (phase) => 1 - 4 * Math.abs(fraction(phase + 0.25) - 0.5);

// A filter whose cutoff, in Hz, can move as the note goes on. `kind` is what it
// lets through: 0 the lows, 1 a band, 2 the highs. In a loop it has already heard the
// end when it begins.
export function filter(out, count, cutoff, resonance = 0.7, kind = 0, loop = false) {
  const damping = 1 / resonance;
  let a = 0, b = 0, a1 = 0, a2 = 0, a3 = 0;
  for (let i = loop ? -8192 : 0; i < count; i++) {
    if (i % 32 === 0) {
      const g = Math.tan(Math.PI * Math.min(typeof cutoff === 'number' ? cutoff : cutoff(i / RATE), RATE * 0.45) / RATE);
      a1 = 1 / (1 + g * (g + damping)); a2 = g * a1; a3 = g * a2;
    }
    const input = out[i < 0 ? i + count : i], v3 = input - b, band = a1 * a + a2 * v3, low = b + a2 * a + a3 * v3;
    a = 2 * band - a; b = 2 * low - b;
    if (i >= 0) out[i] = kind === 0 ? low : kind === 1 ? band : input - damping * band - low;
  }
}

// The filter of the first synthesizers: four soft steps in a row, whose end is fed back to the
// beginning. That makes it whistle around the cutoff, up to a howl at a resonance of 4, and
// it gets warm rather than harsh when it is driven hard.
export function ladder(out, count, cutoff, resonance = 1, loop = false) {
  let a = 0, b = 0, c = 0, d = 0, step = 0, share = 0, whole = 0;
  for (let i = loop ? -8192 : 0; i < count; i++) {
    if (i % 32 === 0) {
      const g = Math.tan(Math.PI * Math.min(typeof cutoff === 'number' ? cutoff : cutoff(i / RATE), RATE * 0.45) / RATE);
      step = g / (1 + g); share = 1 / (1 + g); whole = 1 / (1 + resonance * step ** 4);
    }
    const back = share * (((a * step + b) * step + c) * step + d);
    const input = Math.tanh(((1 + 0.6 * resonance) * out[i < 0 ? i + count : i] - resonance * back) * whole);
    let v = (input - a) * step, y = v + a; a = y + v;
    v = (y - b) * step; y = v + b; b = y + v;
    v = (y - c) * step; y = v + c; c = y + v;
    v = (y - d) * step; y = v + d; d = y + v;
    if (i >= 0) out[i] = y;
  }
}

// ----------------------------------------------------------------------- drums

export function make(seconds, value) {
  const out = new Float32Array(Math.round(seconds * RATE));
  for (let i = 0; i < out.length; i++) out[i] = value(i / RATE) * Math.min(1, (out.length - i) / 200);
  return out;
}

// A tone that drops fast. `sum` is how far the wave has come after t seconds.
export const drop = (low, high, time) => (t) => Math.sin(2 * Math.PI * (low * t + high * time * (1 - Math.exp(-t / time))));

export function hiss(seconds, low, high, decay) {
  const out = make(seconds, (t) => noise() * Math.exp(-t / decay));
  filter(out, out.length, high);
  filter(out, out.length, low, 0.7, 2);
  return out;
}
