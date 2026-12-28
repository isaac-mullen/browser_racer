// The sound of the game: arcade music, and a car that hums more than it roars. All
// of it is made from scratch.
import { BAR } from './music.js';
import { flash, storage } from './page.js';

const BEAT_ENTERS = 4 * BAR;     // seconds into the music, after four quiet bars
const MODES = ['Sound on', 'Music off', 'Sound off'];
export const LEVELS = { music: 0.36, engine: 0.045, tyres: 0.32, nitrous: 0.18, turbo: 0.2 };

const mix = (from, to, share) => from + (to - from) * share;
const connect = (...nodes) => nodes.reduce((from, to) => from.connect(to));

function playLoop(context, buffer, from = 0) {
  const source = new AudioBufferSourceNode(context, { buffer, loop: true });
  source.start(0, from);
  return source;
}

function playTone(context, options) {
  const source = new OscillatorNode(context, options);
  source.start();
  return source;
}

// The hiss that wind and tyres are filtered from.
export function makeNoise(context) {
  const noise = new AudioBuffer({ length: 3 * context.sampleRate, sampleRate: context.sampleRate });
  noise.getChannelData(0).forEach((_, i, all) => { all[i] = Math.random() * 2 - 1; });
  return noise;
}

// Each part below returns a function to call every frame with what the car is
// doing and the present time. It only sets targets, which the browser then glides
// towards, so nothing ever clicks.

// A soft hum. Every gear sweeps up an octave and starts a little higher than the
// one before, so the ear can tell how fast the car is going.
const LOWEST = 55;      // Hz

export function engine(context, _, out) {
  const soft = new PeriodicWave(context, { real: [0, 0, 0, 0, 0, 0, 0], imag: [0, 1, 0.6, 0.32, 0.17, 0.08, 0.04] });
  const tone = new BiquadFilterNode(context, { type: 'lowpass', frequency: 300, Q: 0.5 });
  const level = new GainNode(context, { gain: 0 });
  connect(tone, level, out);
  // Two voices a touch out of tune drift in and out of step, which keeps it alive.
  const voices = [-5, 5].map((detune) => {
    const voice = playTone(context, { type: 'custom', periodicWave: soft, frequency: LOWEST, detune });
    connect(voice, new StereoPannerNode(context, { pan: detune / 12 }), tone);
    return voice;
  });
  return ({ revs, gear, throttle, boosting }, now) => {
    const turns = gear === 1 && throttle ? Math.max(revs, 0.3) : revs;      // the clutch slips when pulling away
    const semitones = 12 * turns + 1.5 * (gear - 1) + (boosting ? 3 : 0);
    for (const voice of voices) voice.frequency.setTargetAtTime(LOWEST * 2 ** (semitones / 12), now, 0.08);
    tone.frequency.setTargetAtTime(mix(260, 520, turns) * (throttle ? 1.5 : 1), now, 0.12);
    level.gain.setTargetAtTime(throttle ? 1 : 0.6, now, 0.12);
  };
}

// Tyres that brush over the road, with only a hint of a note in it.
export function tyres(context, { noise }, out) {
  const brush = new BiquadFilterNode(context, { type: 'bandpass', frequency: 600, Q: 0.7 });
  const level = new GainNode(context, { gain: 0 }), flutter = new GainNode(context, { gain: 1 });
  connect(playLoop(context, noise), brush, new BiquadFilterNode(context, { type: 'lowpass', frequency: 1200, Q: 0.5 }), flutter, level, out);
  connect(playTone(context, { frequency: 11 }), new GainNode(context, { gain: 0.18 }), flutter.gain);
  const note = playTone(context, { type: 'triangle', frequency: 440 });
  connect(playTone(context, { frequency: 6 }), new GainNode(context, { gain: 9 }), note.frequency);
  connect(note, new GainNode(context, { gain: 0.035 }), flutter);
  let last = 0;
  return ({ skid }, now) => {
    level.gain.setTargetAtTime(skid ** 1.4, now, skid > last ? 0.06 : 0.12);
    brush.frequency.setTargetAtTime(mix(500, 850, skid), now, 0.1);
    last = skid;
  };
}

// A soft thump, then rushing air and a note that climbs while it burns.
export function nitrous(context, { noise }, out) {
  const air = new BiquadFilterNode(context, { type: 'bandpass', frequency: 300, Q: 0.6 });
  const level = new GainNode(context, { gain: 0 });
  connect(playLoop(context, noise), air, new BiquadFilterNode(context, { type: 'lowpass', frequency: 1600, Q: 0.5 }), level, out);
  const note = playTone(context, { type: 'triangle', frequency: 110 });
  connect(note, new GainNode(context, { gain: 0.12 }), level);

  function thump(now) {
    const drum = new OscillatorNode(context, { frequency: 120 }), fall = new GainNode(context, { gain: 1.2 });
    connect(drum, fall, out);
    drum.frequency.setTargetAtTime(42, now, 0.05);
    fall.gain.setTargetAtTime(0, now, 0.09);
    drum.start(now);
    drum.stop(now + 0.6);
  }

  let last = false, quietSince = -1;
  return ({ boosting }, now) => {
    if (boosting && !last && now - quietSince > 0.4) thump(now);
    if (last && !boosting) quietSince = now;
    last = boosting;
    level.gain.setTargetAtTime(boosting ? 1 : 0, now, boosting ? 0.07 : 0.2);
    air.frequency.setTargetAtTime(boosting ? 1000 : 300, now, boosting ? 0.45 : 0.3);
    note.frequency.setTargetAtTime(boosting ? 330 : 110, now, boosting ? 0.6 : 0.4);
  };
}

// A soft puff of air with a note that hops up, louder and higher after a long drift.
export function turbo(context, { noise }, out) {
  const air = new BiquadFilterNode(context, { type: 'bandpass', frequency: 500, Q: 0.6 }), level = new GainNode(context, { gain: 0 });
  connect(playLoop(context, noise), air, new BiquadFilterNode(context, { type: 'lowpass', frequency: 1800, Q: 0.5 }), level, out);
  const note = playTone(context, { type: 'triangle', frequency: 220 });
  connect(note, new GainNode(context, { gain: 0.25 }), level);
  let last = 0;
  return ({ turbo: push }, now) => {
    if (push > last) {
      note.frequency.setValueAtTime(220, now);
      note.frequency.setTargetAtTime(330 + 220 * push, now, 0.06);
    }
    level.gain.setTargetAtTime(push ** 0.6, now, push > last ? 0.03 : 0.08);
    air.frequency.setTargetAtTime(mix(500, 1100, push), now, 0.05);
    last = push;
  };
}

// Muffled at the start line, as if from next door, until the car sets off.
export function music(context, { music: buffer }, out) {
  const tone = new BiquadFilterNode(context, { type: 'lowpass', frequency: 600 }), level = new GainNode(context, { gain: 0 });
  connect(playLoop(context, buffer, BEAT_ENTERS), tone, level, out);
  level.gain.setTargetAtTime(1, context.currentTime, 0.4);
  return ({ driving }, now) => tone.frequency.setTargetAtTime(driving ? 11000 : 600, now, driving ? 0.15 : 0.3);
}

const CAR = { engine, tyres, nitrous, turbo };

export function createSound() {
  let mode = storage.get('sound').mode ?? 0;
  let context, master, asked = false;
  const sounds = {}, channels = {}, updates = {};

  // The music takes a moment to make, so that starts early and in the background.
  function prepare() {
    if (asked || mode !== 0) return;
    asked = true;
    const worker = new Worker(new URL('music-worker.js', import.meta.url), { type: 'module' });
    worker.onmessage = async ({ data: { rate, ears } }) => {
      worker.terminate();     // it needed a lot of memory
      const length = ears[0].length, buffer = new AudioBuffer({ numberOfChannels: 2, length, sampleRate: rate });
      // It is 20 MB, so it goes over in pieces to not hold up a frame.
      for (let at = 0; at < length; at += 5e5) {
        ears.forEach((ear, side) => buffer.copyToChannel(ear.subarray(at, at + 5e5), side, at));
        await new Promise((done) => { setTimeout(done); });
      }
      sounds.music = buffer;
      if (context) begin('music', music);
    };
  }

  function begin(name, play) {
    channels[name] = new GainNode(context, { gain: LEVELS[name] });
    channels[name].connect(master);
    updates[name] = play(context, sounds, channels[name]);
    setLevels();
  }

  function setLevels() {
    if (!context) return;
    channels.music?.gain.setTargetAtTime(mode === 0 ? LEVELS.music : 0, context.currentTime, 0.05);
    if (mode === 2 || document.hidden) context.suspend();
    else context.resume();
  }

  function open() {
    context = new AudioContext();
    // Holds back the loudest moments, when everything comes together.
    master = new DynamicsCompressorNode(context, { threshold: -8, knee: 6, ratio: 8, attack: 0.004, release: 0.2 });
    master.connect(context.destination);
    sounds.noise = makeNoise(context);
    for (const name in CAR) begin(name, CAR[name]);
    if (sounds.music) begin('music', music);
  }

  // Sound is an extra: if a browser cannot make any, the race goes on in silence.
  const attempt = (action) => () => {
    try { action(); } catch (error) { console.warn('No sound:', error); mode = 2; }
  };

  // Browsers only allow sound once the player has pressed something, and do not
  // all agree on what counts, so this is called for every key until it works.
  const wake = attempt(() => {
    if (mode === 2 || context?.state === 'running') return;
    if (!context) open();
    setLevels();
  });

  addEventListener('pointerdown', wake);
  document.addEventListener('visibilitychange', setLevels);
  attempt(prepare)();

  return {
    wake,
    next: attempt(() => {
      mode = (mode + 1) % MODES.length;
      storage.set('sound', { mode });
      flash(MODES[mode]);
      prepare();
      wake();
      setLevels();
    }),
    // What the car is doing right now, every frame.
    update(car) {
      if (context?.state === 'running') for (const name in updates) updates[name](car, context.currentTime);
    },
  };
}
