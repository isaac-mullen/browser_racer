// Shoreline's song: a dark drive along the coast at night. It has the square and triangle
// waves of the arcade beat too, but played the way a big old synthesizer does it: several
// at once and a little out of tune, through filters that slowly open and close, with a
// chorus, an echo and a hall around them. It loops without a seam as well.
import { drop, filter, fraction, hiss, hz, make, noise, noteOf, RATE, square, triangle, tune } from './synth.js';

const STEP = 4608;                          // samples in a sixteenth note, which makes 104 beats a minute
const STEPS = 16, BARS = 48;                // sixteenth notes in a bar
const LENGTH = BARS * STEPS * STEP;
export const START = 0;                     // where to begin, in seconds

// How loud each part is.
export const LEVELS = {
  kick: 0.9, snare: 0.65, hat: 0.26, toms: 0.65, crash: 0.26,
  bass: 0.37, pads: 0.08, choir: 0.026, lead: 0.16, runs: 0.1, echo: 0.4, hall: 0.12, all: 0.68,
};

// ----------------------------------------------------------------------- notes

const CHORDS = {
  'F#m': 'F#3 A3 C#4 F#4', D: 'F#3 A3 D4 F#4', Bm: 'F#3 B3 D4 F#4', 'C#m': 'G#3 B3 C#4 E4',
  E: 'G#3 B3 E4 G#4', G: 'G3 B3 D4 G4', 'C#sus': 'G#3 C#4 F#4 G#4', 'C#': 'G#3 C#4 F4 G#4',
};
for (const name in CHORDS) CHORDS[name] = CHORDS[name].split(' ').map(noteOf);
const chords = (text) => tune(text, (name) => CHORDS[name]);

const VERSE = {
  chords: chords('F#m 32 D 32 Bm 32 C#m 32'), riff: 'eighths',
  bass: tune('F#1 14 F#2 2 F#1 14 C#2 2     D2 14 D3 2 D2 14 C#2 2     B1 14 B2 2 B1 16     C#2 14 C#3 2 C#2 12 E2 2 C#2 2'),
};
const CHORUS = {
  chords: chords('Bm 16 C#m 16 D 24 E 8 F#m 16 E 16 D 16 C#m 16'), riff: 'sixteenths', runs: true,
  bass: tune('B1 14 B2 2     C#2 14 C#3 2     D2 14 D3 2     D2 8 E2 8     F#2 14 F#1 2     E2 14 E3 2     D2 14 D3 2     C#2 12 E2 2 C#2 2'),
  lead: tune(`
    F#5 6 E5 2 D5 8     E5 6 D5 2 C#5 8     D5 6 C#5 2 A4 8          B4 4 C#5 4 E5 8
    A5 6 G#5 2 F#5 8    G#5 6 F#5 2 E5 8    F#5 6 E5 2 D5 4 C#5 4    C#5 12 - 4`),
};

// Eight bars each. `beat` has a letter for every bar, and `open` is how far the filters are
// open at the beginning and at the end.
const SECTIONS = [
  {
    chords: chords('F#m 64 D 32 Bm 16 C#m 16'), riff: 'eighths', runs: true, beat: 'aaaabbbf', open: [0.25, 0.7],
    bass: tune('F#1 62 C#2 2     D2 14 D3 2 D2 14 C#2 2     B1 16     C#2 12 E2 2 C#2 2'),
  },
  { ...VERSE, beat: 'bbbgbbbf', open: [0.6, 0.8], lead: tune(`
    - 2 F#4 2 G#4 2 A4 6 C#5 4    B4 6 A4 2 G#4 8    - 2 F#4 2 G#4 2 A4 6 B4 4    A4 6 F#4 2 E4 8
    - 2 D4 2 E4 2 F#4 6 B4 4      A4 6 F#4 2 D4 8    - 2 E4 2 F#4 2 G#4 6 B4 4    G#4 12 - 4`) },
  { ...CHORUS, beat: 'ccchcccf', open: [1, 1.2] },
  { ...VERSE, runs: true, beat: 'bbbgbbbf', open: [0.7, 0.9], lead: tune(`
    - 2 F#4 2 G#4 2 A4 6 C#5 4    B4 6 A4 2 G#4 8    - 2 F#4 2 G#4 2 A4 6 D5 4     C#5 6 B4 2 A4 8
    - 2 B4 2 C#5 2 D5 6 F#5 4     E5 6 D5 2 B4 8     - 2 B4 2 C#5 2 E5 6 G#5 4     E5 12 - 4`) },
  {
    chords: chords('F#m 32 G 32 Bm 32 C#sus 16 C# 16'), riff: 'long', choir: true, soft: true, beat: 'ddddddbf', open: [0.35, 1],
    bass: tune('F#1 30 F#2 2     G1 30 G2 2     B1 30 B2 2     C#2 30 C#3 2'), lead: tune(`
    C#5 12 B4 2 A4 2     C#5 16         D5 12 C#5 2 B4 2    D5 16
    F#5 12 E5 2 D5 2     F#5 8 B4 8     F#5 16              F5 14 - 2`),
  },
  { ...CHORUS, choir: true, harmony: true, beat: 'ccchcccf', open: [1.1, 1.3] },
];
// The notes of all sections in a row. `at` counts steps from the beginning of the song.
const all = (part) => SECTIONS.flatMap((section, k) => (section[part] ?? []).map((note) => ({ ...note, section, at: 8 * STEPS * k + note.at })));

// One character for each step. An o is an open hat, and a tom is 0, 1 or 2 from high to low.
const BEATS = {
  a: { kick: 'x-------x-------', hat: '--x---x---x---x-' },
  b: { kick: 'x-----x---x-----', snare: '----x-------x---', hat: 'x-x-x-x-x-x-x-x-' },
  g: { kick: 'x-----x---x--x--', snare: '----x-------x---', hat: 'x-x-x-x-x-x-x-o-' },
  c: { kick: 'x---x---x---x---', snare: '----x-------x---', hat: 'x-o-x-o-x-o-x-o-' },
  h: { kick: 'x---x---x---x---', snare: '----x-------x--x', hat: 'x-o-x-o-x-o-x-o-' },
  d: { kick: 'x---------x-----', snare: '--------x-------', hat: 'x---x---x---x---' },
  f: { kick: 'x-----x---------', snare: '----x-----------', hat: 'x-x-x-x---------', tom: '--------0-01-122' },
};
const bars = SECTIONS.flatMap(({ beat }) => [...beat]).map((letter) => BEATS[letter]);
const RIFFS = { eighths: 'x-x-x-x-x-x-x-x-', sixteenths: 'xxxxxxxxxxxxxxxx', long: 'x---------x---x-' };

// ------------------------------------------------------------------- the parts

// Adds a sound to one side or part of the song. What goes past the end carries on at the beginning.
function add(out, from, sound, gain, count = sound.length) {
  for (let i = 0, to = (from + LENGTH) % LENGTH; i < count; i++) {
    out[to] += gain * sound[i];
    if (++to === LENGTH) to = 0;
  }
}

function playDrums(ears) {
  const skin = drop(46, 170, 0.035), kick = make(0.32, (t) => Math.tanh(2.4 * skin(t) * Math.exp(-t / 0.1)));
  const hats = { x: hiss(0.08, 7000, 14000, 0.018), o: hiss(0.3, 6500, 13000, 0.08) };
  const crash = hiss(2.4, 3000, 9000, 0.6), swell = crash.slice().reverse();
  const toms = [150, 108, 78].map((low) => { const skin = drop(low, low, 0.05); return make(0.4, (t) => skin(t) * Math.exp(-t / 0.15)); });
  // The big snare of the time, with a hall around it that is cut off all of a sudden.
  const body = drop(180, 150, 0.025), wires = hiss(0.32, 900, 8000, 0.05);
  const snares = ears.map(() => {
    const hall = make(0.32, (t) => 1.1 * noise() * Math.exp(-t / 0.4) * Math.min(1, Math.max(0, (0.3 - t) / 0.03)));
    filter(hall, hall.length, 3500);
    filter(hall, hall.length, 350, 0.7, 2);
    return hall.map((value, i) => value + wires[i] + 0.8 * body(i / RATE) * Math.exp(-i / RATE / 0.07));
  });

  bars.forEach((beat, bar) => {
    for (let k = 0; k < STEPS; k++) ears.forEach((ear, side) => {
      const from = (bar * STEPS + k) * STEP, hat = hats[beat.hat[k]], tom = toms[beat.tom?.[k]];
      const pan = (where) => Math.min(1, side ? 1 + where : 1 - where);
      if (beat.kick[k] === 'x') add(ear, from, kick, LEVELS.kick);
      if (beat.snare?.[k] === 'x') add(ear, from, snares[side], LEVELS.snare);
      if (hat) add(ear, from, hat, LEVELS.hat * (k % 4 ? 1 : 0.6) * pan(0.25));
      if (tom) add(ear, from, tom, LEVELS.toms * pan(0.4 * (beat.tom[k] - 1)));
    });
  });
  SECTIONS.forEach((section, k) => {
    for (const ear of ears) {
      add(ear, 8 * k * STEPS * STEP, crash, LEVELS.crash);
      if (section.riff === 'sixteenths') add(ear, 8 * k * STEPS * STEP - swell.length, swell, 0.6 * LEVELS.crash);
    }
  });
}

// How far the filters are open at a moment, in seconds.
function openness(t) {
  const sections = t * RATE / STEP / STEPS / 8, [from, to] = SECTIONS[Math.floor(sections + SECTIONS.length) % SECTIONS.length].open;
  return from + (to - from) * fraction(sections);
}

// Two square waves an octave apart, which open up and close again with every note, and a
// triangle wave below them.
function playBass(out) {
  const tone = new Float32Array(STEPS * STEP);
  for (const { at, note, steps, section } of all('bass')) for (let k = at; k < at + steps; k++) {
    const riff = RIFFS[section.riff];
    if (riff[k % STEPS] === '-') continue;
    let long = 1;
    while (k + long < at + steps && riff[(k + long) % STEPS] === '-') long++;
    const count = Math.round(0.88 * long * STEP), slope = hz(note) / RATE, wide = openness(k * STEP / RATE), bite = [1, 0.7, 0.85, 0.7][k % 4];
    for (let i = 0; i < count; i++) tone[i] = square(fraction(i * slope), slope) + 0.5 * square(fraction(0.3 + 2.006 * i * slope), 2.006 * slope);
    for (const resonance of [0.6, 1.3]) filter(tone, count, (t) => 160 + wide * (220 + 1500 * bite * Math.exp(-t / 0.07)), resonance);
    for (let i = 0; i < count; i++) tone[i] = (tone[i] + 0.8 * triangle(i * slope)) * Math.min(1, i / 80, (count - i) / 400);
    add(out, k * STEP, tone, LEVELS.bass, count);
  }
}

// In each ear a square wave whose width keeps changing, and a triangle wave.
function playPads(sides) {
  const rise = 0.3 * RATE, fall = 0.9 * RATE;
  for (const { at, note: chord, steps } of all('chords')) for (const note of chord) sides.forEach((out, side) => {
    const tone = new Float32Array(steps * STEP + fall), slope = hz(note + (side ? 0.05 : -0.05) + 0.02 * noise()) / RATE, turn = 3 * noise();
    let phase = 0.5 + 0.5 * noise(), duty = 0;
    for (let i = 0; i < tone.length; i++, phase = fraction(phase + slope)) {
      if (i % 64 === 0) duty = 0.37 + 0.12 * Math.sin(2.5 * i / RATE + turn);
      tone[i] = (square(phase, slope, duty) + triangle(phase)) * Math.min(1, i / rise, (tone.length - i) / fall);
    }
    add(out, at * STEP, tone, LEVELS.pads);
  });
  for (const out of sides) for (const resonance of [0.6, 1]) filter(out, LENGTH, (t) => 250 + 1100 * openness(t), resonance, 0, true);
}

// A buzz that is shaped by the hollows of a mouth, from an oh to an ah.
function playChoir(sides) {
  const rise = 0.25 * RATE, fall = 0.5 * RATE;
  for (const { at, note: chord, steps, section } of all('chords')) if (section.choir) sides.forEach((out, side) => {
    const buzz = new Float32Array(steps * STEP + fall);
    for (const note of chord.slice(1)) {
      const turn = 3 * noise();
      let phase = 0.5 + 0.5 * noise(), slope = 0;
      for (let i = 0; i < buzz.length; i++, phase = fraction(phase + slope)) {
        if (i % 64 === 0) slope = hz(note + (side ? -0.04 : 0.04) + 0.12 * Math.sin(31 * i / RATE + turn)) / RATE;
        buzz[i] += square(phase, slope, 0.25) * Math.min(1, i / rise, (buzz.length - i) / fall);
      }
    }
    for (const [oh, ah, gain] of [[380, 640, 1], [760, 1080, 0.6], [2400, 2600, 0.15]]) {
      const tone = buzz.slice();
      filter(tone, tone.length, (t) => oh + (ah - oh) * Math.min(1, t / 0.9), 5, 1);
      add(out, at * STEP, tone, LEVELS.choir * gain);
    }
  });
}

// One voice that glides from note to note, made of two square waves and a triangle wave an
// octave below them. When it is soft, there is mostly a triangle wave.
function playLead(out) {
  const bright = new Float32Array(LENGTH / 32).fill(2000);
  const sing = (notes, gain) => {
    let pitch = notes[0].note, loud = 0, slope = 0, fresh = 0, one = 0, two = 0, below = 0;
    notes.forEach(({ at, note, steps, section }, index) => {
      const next = notes[index + 1]?.at ?? BARS * STEPS, count = Math.min(next - at, steps + 4) * STEP, held = steps * STEP - 0.03 * RATE;
      const last = notes[index - 1], squares = section.soft ? 0.25 : 1;
      if (last && at > last.at + last.steps) pitch = note - 0.6;
      for (let i = 0, to = at * STEP; i < count; i++, to++) {
        if (i % 32 === 0) {
          const t = i / RATE;
          pitch += 0.032 * (note - pitch);
          slope = hz(pitch + 0.16 * Math.sin(33 * t) * Math.min(1, Math.max(0, 3 * t - 0.9))) / RATE;
          fresh = Math.exp(-t / 0.3);
          bright[to / 32] = 1100 + 2 * hz(note) + 1800 * fresh;
        }
        loud += i < held ? 0.003 * (0.75 + 0.25 * fresh - loud) : -0.0012 * loud;
        out[to] += gain * loud * (squares * (square(one, slope, 0.46) + 0.6 * square(two, 1.004 * slope) + 0.8 * triangle(below)) + 3 * (1 - squares) * triangle(one));
        one = fraction(one + slope); two = fraction(two + 1.004 * slope); below = fraction(below + slope / 2);
      }
    });
  };
  const notes = all('lead');
  // Under the last chorus a second voice sings the nearest note of the chord that is at least a third lower.
  sing(notes.filter(({ section }) => section.harmony).map((note) => {
    const { note: chord } = all('chords').findLast(({ at }) => at <= note.at);
    let below = note.note - 3;
    while (!chord.some((other) => (other - below) % 12 === 0)) below--;
    return { ...note, note: below };
  }), 0.5 * LEVELS.lead);
  sing(notes, LEVELS.lead);
  for (const resonance of [0.6, 1.1]) filter(out, LENGTH, (t) => bright[(Math.round(t * RATE / 32) + bright.length) % bright.length], resonance, 0, true);
}

// Quick, soft notes up and down the chord.
function playRuns(out) {
  const tone = new Float32Array(2 * STEP), pluck = tone.map((_, i) => Math.exp(-i / RATE / 0.09) * Math.min(1, i / 160, (tone.length - i) / 400));
  for (const { at, note: chord, steps, section } of all('chords')) if (section.runs) for (let k = at; k < at + steps; k++) {
    const slope = hz(chord[[0, 1, 2, 3, 2, 1][k % STEPS % 6]] + 12) / RATE;
    for (let i = 0; i < tone.length; i++) tone[i] = triangle(i * slope) * pluck[i];
    add(out, k * STEP, tone, LEVELS.runs);
  }
}

// --------------------------------------------------------------- the whole piece

// Returns the left and right channel.
export function renderMusic() {
  const [left, right, ...others] = Array.from({ length: 6 }, () => new Float32Array(LENGTH)), ears = [left, right];
  const [bass, voice, ...pads] = others;
  playDrums(ears);
  playBass(bass);
  playPads(pads);
  playChoir(pads);
  playLead(voice);
  playRuns(voice);

  // Everything comes together here. It starts a few seconds early, so that whatever still
  // rings at the end is carried over to the beginning.
  const kicks = bars.map(({ kick }) => kick).join('');
  const sizes = [1031, 1259, 1493, 1657, 1867, 2069, 2311, 2503], lines = sizes.map((size) => new Float32Array(size));
  const places = sizes.map(() => 0), dull = sizes.map(() => 0), echo = [0, 0], wide = [0, 0];
  const heard = (part, now, late) => part[now < late ? now - late + LENGTH : now - late];
  let push = 0, pump = 0;
  for (let i = -4 * RATE; i < LENGTH; i++) {
    const now = i < 0 ? i + LENGTH : i;

    // Every kick pushes the rest down for a moment.
    if (now % STEP === 0 && kicks[now / STEP] === 'x') push = 1;
    push *= 0.99972;
    pump += 0.02 * (push - pump);

    const sway = 0.0022 * Math.sin(2 * Math.PI * 55 * now / LENGTH);
    for (let side = 0; side < 2; side++) {
      // Each ear also hears the pads a few thousandths of a second later, by a time that keeps changing.
      const pad = pads[side], late = RATE * (side ? 0.007 + sway : 0.007 - sway), whole = Math.floor(late);
      const old = heard(pad, now, whole), older = heard(pad, now, whole + 1);
      wide[side] = (pad[now] + old + (older - old) * (late - whole)) * (1 - 0.6 * pump);
      // The echo of the lead comes from one side, then from the other, quieter each time.
      const answer = heard(voice, now, 3 * (1 + side) * STEP) + 0.25 * heard(voice, now, 3 * (3 + side) * STEP);
      echo[side] += 0.3 * ((side ? 0.5 : 1) * answer - echo[side]);
    }

    // The hall: eight echoes that keep feeding each other, and get duller each time round.
    const input = 0.5 * (wide[0] + wide[1]) + heard(voice, now, 800) + 0.3 * (echo[0] + echo[1]);
    let sum = 0;
    for (let k = 0; k < 8; k++) sum += dull[k] += 0.35 * (lines[k][places[k]] - dull[k]);
    for (let k = 0; k < 8; k++) {
      lines[k][places[k]] = input + 0.86 * (dull[k] - sum / 4);
      if (++places[k] === sizes[k]) places[k] = 0;
    }

    if (i < 0) continue;
    const middle = voice[now] + bass[now] * (1 - 0.45 * pump);
    for (let side = 0; side < 2; side++) {
      const hall = dull[side] - dull[2 + side] + dull[4 + side] - dull[6 + side];
      ears[side][now] = LEVELS.all * Math.tanh(ears[side][now] + middle + wide[side] + LEVELS.echo * echo[side] + LEVELS.hall * hall * (1 - 0.4 * pump));
    }
  }
  return ears;
}
