// Frostline's song: a calm glide through falling snow. Its chords are the soft, wide ones of
// vaporwave, over a beat with a little swing that keeps rolling. Every sound is modelled on
// the first synthesizers: a string machine, a deep bass, a lead that glides from note to
// note, a sequencer, bells from a ring modulator and a drum machine. All of it is played
// back from a tape that does not run quite evenly. It loops without a seam as well.
import { drop, filter, fraction, hiss, hz, ladder, make, noise, noteOf, RATE, saw, square, triangle, tune } from './synth.js';

const STEP = 4288;                          // samples in a sixteenth note, which makes 112 beats a minute
const SWING = 420;                          // how much later every second sixteenth comes
const STEPS = 16, BARS = 48;                // sixteenth notes in a bar
const LENGTH = BARS * STEPS * STEP;
export const START = 0;                     // where to begin, in seconds

// How loud each part is.
export const LEVELS = {
  kick: 0.8, snare: 0.6, hat: 0.28, blips: 0.18, wind: 0.24,
  bass: 0.85, strings: 0.085, keys: 0.65, lead: 0.47, sequence: 0.4, bells: 0.075, echo: 0.42, hall: 0.13, all: 0.74,
};

// ----------------------------------------------------------------------- notes

const CHORDS = {
  Amaj9: 'G#3 B3 C#4 E4', 'G#m7': 'G#3 B3 D#4 F#4', 'C#m9': 'B3 D#4 E4 G#4', 'F#m9': 'A3 C#4 E4 G#4', B9sus: 'A3 C#4 E4 F#4',
  B13: 'A3 C#4 D#4 G#4', Emaj9: 'G#3 B3 D#4 F#4', 'G#7': 'F#3 C4 D#4 G#4', Dmaj9: 'F#3 A3 C#4 E4', Cmaj9: 'G3 B3 D4 E4',
};
for (const name in CHORDS) CHORDS[name] = CHORDS[name].split(' ').map(noteOf);
const chords = (text) => tune(text, (name) => CHORDS[name]);

const VERSE = {
  chords: chords('Amaj9 16 G#m7 16 C#m9 32 Amaj9 16 G#m7 16 F#m9 16 B9sus 16'),
  bass: tune('A1 16 G#1 16 C#2 32 A1 16 G#1 16 F#1 16 B1 16'),
  riff: 'r--r--o-r--r-oo-', stabs: 'x--x------x-----',
};
const CHORUS = {
  chords: chords('F#m9 16 B9sus 8 B13 8 Emaj9 16 C#m9 16 Amaj9 16 G#7 16 C#m9 16 F#m9 8 B9sus 8'),
  bass: tune('F#1 16 B1 16 E2 16 C#2 16 A1 16 G#1 16 C#2 16 F#1 8 B1 8'),
  riff: 'r-o-r-o-r-o-r-oo', stabs: 'x--x--x---x--x--', sequence: true,
  lead: tune(`
    C#5 3 E5 3 G#5 6 F#5 4    F#5 3 E5 3 C#5 4 D#5 6    B4 3 D#5 3 F#5 6 E5 4     D#5 3 E5 3 B4 10
    C#5 3 E5 3 G#5 6 B5 4     G#5 3 F#5 3 D#5 4 C5 6    C#5 6 D#5 2 E5 8          C#5 4 E5 4 F#5 6 - 2`),
};

// Eight bars each. `beat` has a letter for every bar, and `open` is how far the filters are
// open at the beginning and at the end.
const SECTIONS = [
  { ...VERSE, riff: 'r-----------r-o-', stabs: 'x---------------', sequence: true, beat: 'aaaabbbf', open: [0.35, 0.8] },
  { ...VERSE, beat: 'bbbgbbbf', open: [0.7, 0.9], lead: tune(`
    - 4 C#5 3 B4 3 G#4 6       - 4 D#5 3 B4 3 F#4 6       - 4 E5 3 D#5 3 B4 6         G#4 10 - 6
    - 4 C#5 3 E5 3 G#5 6       - 2 F#5 4 D#5 4 B4 6       - 2 A4 2 C#5 3 E5 3 G#5 6  F#5 6 E5 2 C#5 6 - 2`) },
  { ...CHORUS, beat: 'ccchcccf', open: [1, 1.15] },
  { ...VERSE, sequence: true, beat: 'bbbgbbbf', open: [0.8, 1], lead: tune(`
    E5 3 C#5 3 B4 4 - 6        D#5 3 B4 3 F#4 4 - 6       - 2 G#4 2 B4 2 D#5 4 E5 6   B5 6 G#5 4 - 6
    E5 3 C#5 3 B4 4 - 2 C#5 4  D#5 6 F#5 4 B4 6           A4 2 C#5 2 E5 2 G#5 4 E5 6  F#5 10 - 6`) },
  {
    chords: chords('Dmaj9 32 Amaj9 32 Cmaj9 32 B9sus 16 B13 16'), bass: tune('D2 32 A1 32 C2 32 B1 32'),
    riff: 'r-----------o-r-', stabs: '----------------', soft: true, beat: 'ddddddbf', open: [0.5, 1], lead: tune(`
    F#5 12 E5 4   C#5 16   E5 12 C#5 4   B4 16   B4 6 D5 6 E5 4   G5 16   F#5 12 E5 4   D#5 14 - 2`),
  },
  { ...CHORUS, harmony: true, beat: 'ccchcccf', open: [1.05, 1.25] },
];
// The notes of all sections in a row. `at` counts steps from the beginning of the song.
const all = (part) => SECTIONS.flatMap((section, k) => (section[part] ?? []).map((note) => ({ ...note, section, at: 8 * STEPS * k + note.at })));
const chordAt = (step) => all('chords').findLast(({ at }) => at <= step).note;

// One character for each step. An o is an open hat, and a blip is 0, 1 or 2 from high to low.
const BEATS = {
  a: { kick: 'x-------x-------', hat: '--x---x---x---x-', blip: '------1--1------' },
  b: { kick: 'x-----x-x-----x-', snare: '----x-------x---', hat: 'x-xxx-x-x-xxx-x-', blip: '---0------1--1--' },
  g: { kick: 'x-----x-x--x--x-', snare: '----x-------x---', hat: 'x-xxx-x-x-xxx-o-', blip: '---0------1-1-2-' },
  c: { kick: 'x---x---x---x---', snare: '----x-------x---', hat: 'x-oxx-oxx-oxx-ox', blip: '---0--0---1--1--' },
  h: { kick: 'x---x---x---x-x-', snare: '----x-------x--x', hat: 'x-oxx-oxx-oxx-ox', blip: '---0--0---1-1-2-' },
  d: { kick: 'x---------x-----', snare: '--------x-------', hat: 'x---x---x---x---', blip: '------0--1----2-' },
  f: { kick: 'x-----x-x-------', snare: '----x-------x-xx', hat: 'x-xxx-x-x-------', blip: '--------0-01-122' },
};
const bars = SECTIONS.flatMap(({ beat }) => [...beat]).map((letter) => BEATS[letter]);

// ------------------------------------------------------------------- the parts

// The sample at which a step begins.
const when = (step) => step * STEP + (step % 2 ? SWING : 0);

// Adds a sound to one side or part of the song. What goes past the end carries on at the beginning.
function add(out, from, sound, gain, count = sound.length) {
  for (let i = 0, to = (from + LENGTH) % LENGTH; i < count; i++) {
    out[to] += gain * sound[i];
    if (++to === LENGTH) to = 0;
  }
}

function playDrums(ears) {
  const skin = drop(48, 110, 0.03), kick = make(0.36, (t) => Math.tanh(1.6 * skin(t) * Math.exp(-t / 0.12)));
  const hats = { x: hiss(0.06, 6500, 12000, 0.014), o: hiss(0.24, 6000, 11000, 0.06) };
  const blips = [820, 610, 410].map((low) => { const ring = drop(low, 0.12 * low, 0.01); return make(0.16, (t) => ring(t) * Math.exp(-t / 0.035)); });
  const body = drop(185, 90, 0.02), wires = hiss(0.3, 1100, 6500, 0.075);
  const snares = ears.map(() => {
    const hall = make(0.34, (t) => 0.7 * noise() * Math.exp(-t / 0.3) * Math.min(1, Math.max(0, (0.32 - t) / 0.06)));
    filter(hall, hall.length, 2600);
    filter(hall, hall.length, 400, 0.7, 2);
    return hall.map((value, i) => value + (wires[i] ?? 0) + 0.7 * body(i / RATE) * Math.exp(-i / RATE / 0.08));
  });

  bars.forEach((beat, bar) => {
    for (let k = 0; k < STEPS; k++) ears.forEach((ear, side) => {
      const from = when(bar * STEPS + k), hat = hats[beat.hat[k]], blip = blips[beat.blip[k]];
      const pan = (where) => Math.min(1, side ? 1 + where : 1 - where);
      if (beat.kick[k] === 'x') add(ear, from, kick, LEVELS.kick);
      if (beat.snare?.[k] === 'x') add(ear, from, snares[side], LEVELS.snare * (k % 4 ? 0.5 : 1));
      if (hat) add(ear, from, hat, LEVELS.hat * (k % 2 ? 0.45 : k % 4 ? 1 : 0.65) * pan(0.25));
      if (blip) add(ear, from, blip, LEVELS.blips * pan(0.5 * (beat.blip[k] - 1)));
    });
  });
}

// A gust that grows until a chorus begins and then dies down.
function playWind(ears) {
  const rise = 2 * STEPS * STEP, fall = STEPS * STEP;
  SECTIONS.forEach((section, k) => {
    if (section.lead && !section.soft && section.riff !== CHORUS.riff) return;
    for (const ear of ears) {
      const gust = new Float32Array(rise + fall).map((_, i) => noise() * (i < rise ? (i / rise) ** 2 : (1 - (i - rise) / fall) ** 2));
      ladder(gust, gust.length, (t) => 300 + 2600 * Math.min(1, t * RATE / rise) ** 2 * (1 + 0.15 * Math.sin(5 * t)), 2.6);
      add(ear, 8 * k * STEPS * STEP - rise, gust, LEVELS.wind);
    }
  });
}

// How far the filters are open at a moment, in seconds.
function openness(t) {
  const sections = t * RATE / STEP / STEPS / 8, [from, to] = SECTIONS[Math.floor(sections + SECTIONS.length) % SECTIONS.length].open;
  return from + (to - from) * fraction(sections);
}

// Two saws and a square an octave below them. The filter snaps shut on every note.
function playBass(out) {
  const tone = new Float32Array(STEPS * STEP);
  for (const { at, note, steps, section } of all('bass')) for (let k = at; k < at + steps; k++) {
    const kind = section.riff[k % STEPS];
    if (kind === '-') continue;
    let long = 1;
    while (k + long < at + steps && section.riff[(k + long) % STEPS] === '-') long++;
    const count = Math.round((long > 2 ? 0.92 : 0.8) * long * STEP), high = note + (kind === 'o' ? 12 : 0), slope = hz(high) / RATE, wide = openness(k * STEP / RATE);
    for (let i = 0; i < count; i++)
      tone[i] = 0.5 * (saw(fraction(i * slope), slope) + 0.7 * saw(fraction(0.3 + 1.005 * i * slope), 1.005 * slope) + 0.7 * square(fraction(i * slope / 2), slope / 2) * (kind === 'o' ? 1 : 0.35));
    ladder(tone, count, (t) => 1.5 * hz(high) + wide * (240 + 1700 * Math.exp(-t / 0.09)), 1.5);
    for (let i = 0; i < count; i++) tone[i] = (tone[i] + 0.45 * triangle(i * slope)) * Math.min(1, i / 90, (count - i) / 500);
    add(out, when(k), tone, LEVELS.bass, count);
  }
}

// The string machine: every note as a saw and once more an octave higher.
function playStrings(out) {
  const rise = 0.35 * RATE, fall = 1.1 * RATE;
  for (const { at, note: chord, steps } of all('chords')) for (const note of chord) {
    const tone = new Float32Array(steps * STEP + fall), slope = hz(note + 0.03 * noise()) / RATE;
    let phase = 0.5 + 0.5 * noise();
    for (let i = 0; i < tone.length; i++, phase = fraction(phase + slope))
      tone[i] = (saw(phase, slope) + 0.45 * saw(fraction(2 * phase), 2 * slope)) * Math.min(1, i / rise, (tone.length - i) / fall);
    add(out, at * STEP, tone, LEVELS.strings);
  }
  filter(out, LENGTH, (t) => 500 + 1900 * openness(t), 0.6, 0, true);
  filter(out, LENGTH, 220, 0.6, 2, true);
}

// Short chords whose filter opens with a wah and falls shut again.
function playKeys(out) {
  const chord = new Float32Array(6 * STEP);
  for (let k = 0; k < BARS * STEPS; k++) {
    const section = SECTIONS[Math.floor(k / 8 / STEPS)], wide = openness(k * STEP / RATE);
    if (section.stabs[k % STEPS] !== 'x') continue;
    chord.fill(0);
    for (const note of chordAt(k)) for (const apart of [-0.06, 0.06]) {
      const slope = hz(note + apart + 0.02 * noise()) / RATE;
      let phase = 0.5 + 0.5 * noise();
      for (let i = 0; i < chord.length; i++, phase = fraction(phase + slope)) chord[i] += 0.12 * square(phase, slope, 0.3);
    }
    ladder(chord, chord.length, (t) => 260 + wide * 2100 * Math.min(1, t / 0.03) * Math.exp(-t / 0.22), 1.2);
    for (let i = 0; i < chord.length; i++) chord[i] *= Math.min(1, i / 150, (chord.length - i) / 3000) * Math.exp(-i / RATE / 0.5);
    add(out, when(k), chord, LEVELS.keys * (k % 4 ? 0.8 : 1));
  }
}

// One voice that glides from note to note, made of two saws and a square. When it is soft it
// is nearly a pure whistle, like a hand moving in the air in front of an aerial.
function playLead(out) {
  const bright = new Float32Array(LENGTH / 32).fill(1500);
  const sing = (notes, gain) => {
    let pitch = notes[0].note, loud = 0, slope = 0, one = 0, two = 0, three = 0;
    notes.forEach(({ at, note, steps, section }, index) => {
      const next = when(notes[index + 1]?.at ?? BARS * STEPS), from = when(at), count = Math.min(next - from, (steps + 4) * STEP), held = steps * STEP - 0.03 * RATE;
      const last = notes[index - 1], glide = section.soft ? 0.014 : 0.026, buzz = section.soft ? 0.12 : 1;
      if (last && at > last.at + last.steps) pitch = note - 1;
      for (let i = 0, to = from; i < count; i++, to++) {
        if (to % 32 === 0) {
          const t = i / RATE;
          pitch += glide * (note - pitch);
          slope = hz(pitch + (section.soft ? 0.22 : 0.17) * Math.sin(34 * t) * Math.min(1, Math.max(0, 2.5 * t - 0.6))) / RATE;
          bright[to / 32] = 700 + 1.7 * hz(note) + 1500 * Math.exp(-t / 0.25) * buzz;
        }
        loud += i < held ? (section.soft ? 0.0009 : 0.003) * (1 - loud) : -0.0008 * loud;
        out[to] += gain * loud * (buzz * 0.45 * (saw(one, slope) + saw(two, 1.004 * slope) + 0.2 * square(three, slope / 2)) + 0.75 * (1 - buzz) * triangle(one));
        one = fraction(one + slope); two = fraction(two + 1.004 * slope); three = fraction(three + slope / 2);
      }
    });
  };
  const notes = all('lead');
  sing(notes, 1);
  // Under the last chorus a second voice sings the nearest note of the chord that is at least a third lower.
  sing(notes.filter(({ section }) => section.harmony).map((note) => {
    const chord = chordAt(note.at);
    let below = note.note - 3;
    while (!chord.some((other) => (other - below) % 12 === 0)) below--;
    return { ...note, note: below };
  }), 0.45);
  ladder(out, LENGTH, (t) => bright[(Math.round(t * RATE / 32) + bright.length) % bright.length], 1.1, true);
  for (let i = 0; i < LENGTH; i++) out[i] *= LEVELS.lead;
}

// A row of eight notes that runs round and round, while its filter slowly opens and closes.
function playSequence(out) {
  const tone = new Float32Array(2 * STEP), order = [0, 2, 3, 1, 2, 0, 3, 2];
  for (let k = 0; k < BARS * STEPS; k++) {
    if (!SECTIONS[Math.floor(k / 8 / STEPS)].sequence) continue;
    const t = k * STEP / RATE, slope = hz(chordAt(k)[order[k % 8]] + (k % 16 === 6 ? 24 : 12)) / RATE, sweep = 1 - Math.cos(2 * Math.PI * k / STEPS / 8);
    for (let i = 0; i < tone.length; i++) tone[i] = 0.6 * square(fraction(i * slope), slope, 0.4);
    ladder(tone, tone.length, (t) => 350 + (500 + 900 * sweep) * Math.exp(-t / 0.07), 2.4);
    for (let i = 0; i < tone.length; i++) tone[i] *= Math.exp(-i / RATE / 0.11) * Math.min(1, i / 100, (tone.length - i) / 400);
    add(out, when(k), tone, LEVELS.sequence * (k % 4 ? 0.75 : 1) * Math.min(1, openness(t) + 0.2));
  }
}

// Two tones multiplied with each other ring like a bell, high up and far away.
function playBells(out) {
  const bells = {};
  for (const { at, note: chord, steps } of all('chords')) for (const [late, which] of [[6, 3], [9, 1], [22, 2]]) {
    if (late >= steps) continue;
    const pitch = hz(chord[which] + 24);
    bells[pitch] ??= make(1.6, (t) => Math.min(1, 300 * t) * (Math.sin(2 * Math.PI * pitch * t) * Math.exp(-t / 0.45)
      + 0.7 * Math.sin(2 * Math.PI * 2.5 * pitch * t) * Math.sin(2 * Math.PI * 0.5 * pitch * t) * Math.exp(-t / 0.12)));
    add(out, when(at + late), bells[pitch], LEVELS.bells);
  }
}

// --------------------------------------------------------------- the whole piece

// Returns the left and right channel.
export function renderMusic() {
  const [left, right, bass, voice, lead, wide] = Array.from({ length: 6 }, () => new Float32Array(LENGTH)), ears = [left, right];
  playDrums(ears);
  playWind(ears);
  playBass(bass);
  playStrings(wide);
  playKeys(wide);
  playLead(lead);
  playSequence(voice);
  playBells(voice);
  for (let i = 0; i < LENGTH; i++) voice[i] += lead[i];

  // Everything comes together here. It starts a few seconds early, so that whatever still
  // rings at the end is carried over to the beginning.
  const kicks = bars.map(({ kick }) => kick).join('');
  const sizes = [1031, 1259, 1493, 1657, 1867, 2069, 2311, 2503], lines = sizes.map((size) => new Float32Array(size));
  const places = sizes.map(() => 0), dull = sizes.map(() => 0), echo = [0, 0], chorus = [0, 0], late = new Float64Array(6), move = new Float64Array(6);
  const heard = (part, now, late) => part[now < late ? now - late + LENGTH : now - late];
  // Something that swings `count` times in the whole song, so that it ends as it began.
  const swing = (count, now, from = 0) => Math.sin(2 * Math.PI * count * now / LENGTH + from);
  const lateness = (k, now) => RATE * (0.008 + 0.0016 * swing(64, now, k * 2.1) + 0.00022 * swing(600, now, k * 2.1));
  let push = 0, pump = 0;
  for (let i = -4 * RATE; i < LENGTH; i++) {
    const now = i < 0 ? i + LENGTH : i;

    // Every kick pushes the rest down for a moment.
    if (now % STEP === 0 && kicks[now / STEP] === 'x') push = 1;
    push *= 0.99972;
    pump += 0.02 * (push - pump);

    // The string machine's own trick: three copies in each ear, each a few thousandths of a
    // second late by a time that keeps swinging, both slowly and quickly.
    if (i % 64 === 0) for (let k = 0; k < 6; k++) late[k] = lateness(k, now), move[k] = (lateness(k, now + 64) - late[k]) / 64;
    for (let side = 0; side < 2; side++) {
      let sum = 0;
      for (let k = 3 * side; k < 3 * side + 3; k++) {
        late[k] += move[k];
        const whole = Math.floor(late[k]), old = heard(wide, now, whole);
        sum += old + (heard(wide, now, whole + 1) - old) * (late[k] - whole);
      }
      chorus[side] = 0.6 * sum * (1 - 0.5 * pump);
      // The echo comes from one side, then from the other, quieter each time.
      const answer = heard(voice, now, 3 * (1 + side) * STEP) + 0.3 * heard(voice, now, 3 * (3 + side) * STEP);
      echo[side] += 0.28 * ((side ? 0.55 : 1) * answer - echo[side]);
    }

    // The hall: eight echoes that keep feeding each other, and get duller each time round.
    const input = 0.5 * (chorus[0] + chorus[1]) + heard(voice, now, 800) + 0.3 * (echo[0] + echo[1]);
    let sum = 0;
    for (let k = 0; k < 8; k++) sum += dull[k] += 0.32 * (lines[k][places[k]] - dull[k]);
    for (let k = 0; k < 8; k++) {
      lines[k][places[k]] = input + 0.88 * (dull[k] - sum / 4);
      if (++places[k] === sizes[k]) places[k] = 0;
    }

    if (i < 0) continue;
    const middle = voice[now] + bass[now] * (1 - 0.45 * pump);
    for (let side = 0; side < 2; side++) {
      const hall = dull[side] - dull[2 + side] + dull[4 + side] - dull[6 + side];
      ears[side][now] = LEVELS.all * Math.tanh(ears[side][now] + middle + chorus[side] + LEVELS.echo * echo[side] + LEVELS.hall * hall * (1 - 0.4 * pump));
    }
  }

  // The tape: it runs a touch slower and faster all the time, which bends every note a little.
  const behind = (now) => 60 + 34 * swing(41, now) + 5 * swing(113, now) + 0.3 * swing(690, now);
  let back = 0, drift = 0;
  return ears.map((ear) => ear.map((_, now) => {
    if (now % 64 === 0) back = behind(now), drift = (behind(now + 64) - back) / 64;
    else back += drift;
    const whole = Math.floor(back), x = back - whole;
    const a = heard(ear, now, whole - 1), b = heard(ear, now, whole), c = heard(ear, now, whole + 1), d = heard(ear, now, whole + 2);
    return b + 0.5 * x * (c - a + x * (2 * a - 5 * b + 4 * c - d + x * (3 * (b - c) + d - a)));
  }));
}
