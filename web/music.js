// The soundtrack: a fast chiptune that loops without a seam. It is played from the
// notes below the way an old console would, with two pulse waves, a triangle wave
// for the bass and noise for the drums, so there is no music file to download.

export const RATE = 32000;                  // samples a second
export const BAR = 1.6;                     // seconds, which makes 150 beats a minute
const BARS = 48, STEPS = 16;                // sixteenth notes in a bar

// ----------------------------------------------------------------------- notes

const NAMES = { C: 0, 'C#': 1, D: 2, 'D#': 3, E: 4, F: 5, 'F#': 6, G: 7, 'G#': 8, A: 9, 'A#': 10, B: 11 };
const noteOf = (name) => NAMES[name.slice(0, -1)] + 12 * (Number(name.at(-1)) + 1);
const hz = (note) => 440 * 2 ** ((note - 69) / 12);

// Bass note first, then what the quick broken chords run through.
const CHORDS = {
  Am: ['A2', 'A4', 'C5', 'E5'], F: ['F2', 'A4', 'C5', 'F5'], G: ['G2', 'G4', 'B4', 'D5'],
  C: ['C3', 'G4', 'C5', 'E5'], Dm: ['D3', 'A4', 'D5', 'F5'], E: ['E2', 'G#4', 'B4', 'E5'],
};
for (const name in CHORDS) CHORDS[name] = CHORDS[name].map(noteOf);

// Tunes are pairs of a note and its length in steps. A dash is a rest.
const tune = (text) => {
  const words = text.trim().split(/\s+/), notes = [];
  for (let i = 0, at = 0; i < words.length; at += Number(words[i + 1]), i += 2)
    if (words[i] !== '-') notes.push({ at, note: noteOf(words[i]), steps: Number(words[i + 1]) });
  return notes;
};
const VERSE_TUNE = tune(`
  A4 3 C5 3 E5 2 D5 2 C5 2 D5 4     E5 6 C5 2 A4 4 - 4     A4 3 C5 3 F5 2 E5 2 D5 2 C5 4     D5 6 B4 2 G4 4 - 4
  A4 3 C5 3 E5 2 G5 2 E5 2 D5 4     E5 6 D5 2 C5 4 D5 4    C5 3 A4 3 F5 2 E5 2 D5 2 C5 4     B4 4 E5 4 G#5 4 B5 4`);
const CHORUS_TUNE = tune(`
  A5 6 G5 2 F5 4 C5 4     B5 6 A5 2 G5 4 D5 4     C6 4 B5 2 A5 4 E5 2 A5 4     G5 8 E5 4 G5 4
  A5 6 G5 2 F5 4 A5 4     B5 4 D6 4 B5 4 G5 4     A5 3 E5 3 A5 2 C6 4 A5 4     B5 6 G#5 2 E5 8`);
const BRIDGE_TUNE = tune(`
  D5 3 F5 3 A5 10     - 8 G5 4 F5 4     E5 3 C5 3 A4 10     - 8 B4 4 C5 4
  C5 3 F5 3 A5 10     - 8 G5 4 F5 4     E5 8 G#5 8          B5 12 - 4`);

// Eight bars each.
const VERSE = 'Am Am F G Am Am F E', CHORUS = 'F G Am C F G Am E';
const SECTIONS = [
  { chords: VERSE, drums: 'enter' },
  { chords: VERSE, drums: 'verse', lead: VERSE_TUNE },
  { chords: CHORUS, drums: 'chorus', lead: CHORUS_TUNE },
  { chords: VERSE, drums: 'verse', lead: VERSE_TUNE, harmony: true },
  { chords: 'Dm Dm Am Am F F E E', drums: 'bridge', lead: BRIDGE_TUNE },
  { chords: CHORUS, drums: 'chorus', lead: CHORUS_TUNE, harmony: true },
].map((section) => ({ ...section, chords: section.chords.split(' ').map((name) => CHORDS[name]) }));

// One character for each step. In the bass a 1 is the octave above.
const DRUMS = {
  verse: { kick: 'x-----x-x-----x-', snare: '----x-------x---', hat: 'x-x-x-x-x-x-x-xx' },
  chorus: { kick: 'x---x---x---x---', snare: '----x-------x--x', hat: '-xxx-xxx-xxx-xxx' },
  bridge: { kick: 'x-------x-------', snare: '--------x-------', hat: 'x---x---x---x---' },
};
const BASS = { verse: '0-010-010-010-11', chorus: '0010001000100011', bridge: '0-----0-1-----0-' };

// ------------------------------------------------------------------ sound parts

let seed = 1;
function noise() {      // -1 to 1, the same every time
  seed ^= seed << 13; seed ^= seed >>> 17; seed ^= seed << 5;
  return seed / 2147483648;
}

// One turn of a sawtooth wave. Rounding off its jump keeps it from sounding harsh.
function saw(phase, slope) {
  const value = 2 * phase - 1;
  if (phase < slope) return value + (phase / slope - 1) ** 2;
  if (phase > 1 - slope) return value - ((phase - 1) / slope + 1) ** 2;
  return value;
}

// A filter whose cutoff, in Hz, can move as the note goes on. `kind` is what it
// lets through: 0 the lows, 1 a band, 2 the highs.
function filter(out, count, cutoff, resonance = 0.7, kind = 0) {
  const damping = 1 / resonance;
  let a = 0, b = 0, a1 = 0, a2 = 0, a3 = 0;
  for (let i = 0; i < count; i++) {
    if (i % 32 === 0) {
      const g = Math.tan(Math.PI * Math.min(typeof cutoff === 'number' ? cutoff : cutoff(i / RATE), RATE * 0.45) / RATE);
      a1 = 1 / (1 + g * (g + damping)); a2 = g * a1; a3 = g * a2;
    }
    const input = out[i], v3 = input - b, band = a1 * a + a2 * v3, low = b + a2 * a + a3 * v3;
    a = 2 * band - a; b = 2 * low - b;
    out[i] = kind === 0 ? low : kind === 1 ? band : input - damping * band - low;
  }
}

// A pulse wave, high for `duty` of the time: a quarter sounds round, an eighth thin.
// Like the old sound chips it has only 16 loudnesses and changes 60 times a second.
// Long notes start to sing.
function pulse(out, count, note, duty, decay, hold = 0) {
  let slope = 0, loud = 0;
  for (let i = 0, phase = 0; i < count; i++, phase = (phase + slope) % 1) {
    const t = i / RATE;
    if (i % Math.round(RATE / 60) === 0) {
      slope = hz(note + 0.2 * Math.sin(38 * t) * Math.min(1, Math.max(0, t - 0.2) * 6)) / RATE;
      loud = Math.round(15 * (hold + (1 - hold) * Math.exp(-t / decay))) / 15;
    }
    out[i] = loud * (saw(phase, slope) - saw((phase + duty) % 1, slope)) * Math.min(1, i / 40, (count - i) / 120);
  }
}

function drumKit() {
  const make = (seconds, value) => {
    const out = new Float32Array(Math.round(seconds * RATE));
    for (let i = 0; i < out.length; i++) out[i] = value(i / RATE) * Math.min(1, (out.length - i) / 200);
    return out;
  };
  // A tone that drops fast. `sum` is how far the wave has come after t seconds.
  const drop = (low, high, time) => (t) => Math.sin(2 * Math.PI * (low * t + high * time * (1 - Math.exp(-t / time))));
  const hiss = (seconds, low, high, decay) => {
    const out = make(seconds, (t) => noise() * Math.exp(-t / decay));
    filter(out, out.length, high);
    filter(out, out.length, low, 0.7, 2);
    return out;
  };
  const kick = drop(50, 190, 0.028), body = drop(190, 160, 0.02), wires = hiss(0.2, 1200, 7000, 0.055);
  return {
    kick: make(0.25, (t) => Math.tanh(2.2 * kick(t) * Math.exp(-t / 0.1))),
    snare: make(0.2, (t) => 0.7 * body(t) * Math.exp(-t / 0.05)).map((value, i) => value + wires[i]),
    hat: hiss(0.05, 6000, 11000, 0.014),
    crash: hiss(1.2, 4000, 9000, 0.32),
    toms: [220, 165, 120].map((low) => { const skin = drop(low, low, 0.03); return make(0.2, (t) => skin(t) * Math.exp(-t / 0.08)); }),
  };
}

// --------------------------------------------------------------- the whole piece

// Returns the left and right channel. Played over and over, they have no seam:
// whatever still sounds at the end is carried over to the beginning.
export function renderMusic() {
  const step = Math.round(BAR * RATE / STEPS), length = BARS * STEPS * step;
  const ears = [new Float32Array(length), new Float32Array(length)];
  const voice = new Float32Array(2 * STEPS * step), kit = drumKit();

  const put = (bar, at, sound, gain, pan = 0, count = sound.length) => {
    const from = Math.round((bar * STEPS + at) * step);
    ears.forEach((ear, side) => {
      const loud = gain * Math.min(1, side ? 1 + pan : 1 - pan);
      for (let i = 0; i < count; i++) ear[(from + i) % length] += sound[i] * loud;
    });
  };

  for (let bar = 0; bar < BARS; bar++) {
    const { chords, drums, lead, harmony } = SECTIONS[Math.floor(bar / 8)], inside = bar % 8;
    const [root, ...chord] = chords[inside], fill = inside === 7;
    const quiet = drums === 'enter' && inside < 4, style = drums === 'enter' ? 'verse' : drums;

    // Drums. The last bar of eight ends in a roll down the toms.
    if (!quiet) for (const [name, loud] of [['kick', 0.5], ['snare', 0.32], ['hat', 0.3]])
      for (let k = 0; k < STEPS; k++)
        if (DRUMS[style][name][k] === 'x' && !(fill && k >= 8 && name !== 'kick'))
          put(bar, k, kit[name], loud * (name === 'hat' && k % 4 !== 2 ? 0.6 : 1), name === 'hat' ? 0.2 : 0);
    if (fill) for (let k = 8; k < STEPS; k++) put(bar, k, kit.toms[Math.floor((k - 8) / 3)], 0.28 + 0.02 * (k - 8), (12 - k) / 10);
    if (!inside && drums !== 'enter') put(bar, 0, kit.crash, 0.22);

    // Bass: a triangle wave, with a soft pulse so that small speakers carry it too.
    for (let k = 0; k < STEPS; k++) {
      const what = BASS[style][k];
      if (what === '-') continue;
      let steps = 1;
      while (BASS[style][k + steps] === '-') steps++;
      const note = root + 12 * what, count = Math.round(steps * step * 0.92), slope = hz(note) / RATE;
      pulse(voice, count, note, 0.5, 0.3, 0.4);
      filter(voice, count, 900);
      for (let i = 0; i < count; i++)
        voice[i] = (0.35 * voice[i] + 1 - 4 * Math.abs((i * slope + 0.25) % 1 - 0.5)) * Math.min(1, i / 60, (count - i) / 200);
      put(bar, k, voice, 0.26, 0, count);
    }

    // Broken chords, one note to a step, from the second pulse wave.
    for (let k = 0; k < STEPS; k++) {
      const note = chord[[0, 1, 2, 1][k % 4]] + (k % 8 >= 4 ? 12 : 0), count = Math.round(1.6 * step);
      pulse(voice, count, note, 0.125, 0.07);
      put(bar, k, voice, (lead ? 0.05 : 0.08) * (k % 4 ? 0.8 : 1), k % 2 ? 0.5 : -0.5, count);
    }

    // The tune, with a quiet copy just behind it for an echo.
    for (const { at, note, steps } of lead ?? []) {
      if (Math.floor(at / STEPS) !== inside) continue;
      const sing = (which, gain, pan) => {
        const count = Math.round(steps * step * 0.94);
        pulse(voice, count, which, 0.25, 0.35, 0.45);
        filter(voice, count, 5500);
        put(bar, at % STEPS, voice, gain, pan, count);
        put(bar, at % STEPS + 3, voice, gain * 0.28, -0.6, count);
      };
      sing(note, 0.15, 0);
      if (!harmony) continue;
      let below = note - 3;     // the nearest note of the chord at least a third down
      while (!chord.some((other) => (other - below) % 12 === 0)) below--;
      sing(below, 0.075, 0.4);
    }
  }

  return ears.map((ear) => ear.map((value) => Math.tanh(1.2 * value)));
}
