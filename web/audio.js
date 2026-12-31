// The sound of the game: music, and a car that hums more than it roars. All of it is
// made from scratch.
import { flash, storage } from './page.js';

const MODES = ['Sound on', 'Music off', 'Sound off'];
export const LEVELS = { music: 0.36, engine: 0.045, tyres: 0.32, nitrous: 0.135, turbo: 0.13, lights: 0.16 };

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
  return ({ racing, revs, gear, throttle, boosting }, now) => {
    const turns = gear === 1 && throttle ? Math.max(revs, 0.3) : revs;      // the clutch slips when pulling away
    const semitones = 12 * turns + 1.5 * (gear - 1) + (boosting ? 3 : 0);
    for (const voice of voices) voice.frequency.setTargetAtTime(LOWEST * 2 ** (semitones / 12), now, 0.08);
    tone.frequency.setTargetAtTime(mix(260, 520, turns) * (throttle ? 1.5 : 1), now, 0.12);
    level.gain.setTargetAtTime(!racing ? 0 : throttle ? 1 : 0.6, now, 0.12);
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

// The voice of both boosts is a plasma jet. On either side a deep tone is bent up and
// down by another, far too fast to follow, which gives it an electric growl. A whine
// sits on top, and air rushes around them. Then all of it meets itself again a few
// thousandths of a second later. As that gap closes, a sweep runs up through the sound
// like a ship going to warp, and as it opens the sweep comes back down.
function plasma(context, { noise }, out, { growl, air, whine }) {
  const pitch = new ConstantSourceNode(context, { offset: 40 }), bite = new GainNode(context, { gain: 1 });
  const times = (ratio, param) => connect(pitch, new GainNode(context, { gain: ratio }), param);
  pitch.start();
  pitch.connect(bite);
  const level = new GainNode(context, { gain: 0 }), flutter = new GainNode(context, { gain: 0.8 });
  connect(flutter, new BiquadFilterNode(context, { type: 'highpass', frequency: 50, Q: 0.5 }), new BiquadFilterNode(context, { type: 'lowpass', frequency: 2300, Q: 0.4 }), level, out);
  for (const frequency of [19, 31]) connect(playTone(context, { frequency }), new GainNode(context, { gain: 0.1 }), flutter.gain);

  const rush = new BiquadFilterNode(context, { type: 'bandpass', frequency: 400, Q: 0.5 }), wind = new GainNode(context, { gain: air });
  connect(playLoop(context, noise), rush, wind);
  const high = playTone(context, { frequency: 0 }), thin = new GainNode(context, { gain: whine });
  times(10, high.frequency);
  high.connect(thin);
  const gaps = [-1, 1].map((side) => {
    const tone = playTone(context, { frequency: 0 }), bender = playTone(context, { frequency: 0 }), depth = new GainNode(context, { gain: 0 });
    times(1 + 0.003 * side, tone.frequency);
    times(1 - 0.007 * side, bender.frequency);
    bite.connect(depth.gain);
    connect(bender, depth, tone.frequency);
    const all = new GainNode(context), later = new DelayNode(context, { delayTime: 0.008, maxDelayTime: 0.02 }), pan = new StereoPannerNode(context, { pan: 0.8 * side });
    connect(tone, new GainNode(context, { gain: growl }), all);
    wind.connect(all);
    thin.connect(all);
    connect(all, pan, flutter);
    connect(all, later, pan);
    return later.delayTime;
  });
  return {
    pitch: pitch.offset, bite: bite.gain, rush: rush.frequency, level: level.gain,
    gap(seconds, now, time) { gaps.forEach((gap, i) => gap.setTargetAtTime(seconds * (1 + 0.3 * i), now, time)); },
  };
}

// Nitrous jumps to warp with a boom, roars for as long as it burns and winds down again.
export function nitrous(context, sounds, out) {
  const jet = plasma(context, sounds, out, { growl: 0.5, air: 0.85, whine: 0.07 });

  function boom(now) {
    const drum = new OscillatorNode(context, { frequency: 150 }), fall = new GainNode(context, { gain: 1.2 });
    connect(drum, fall, out);
    drum.frequency.setTargetAtTime(36, now, 0.07);
    fall.gain.setTargetAtTime(0, now + 0.05, 0.12);
    drum.start(now);
    drum.stop(now + 1);
  }

  let last = false, since = -9;
  return ({ boosting }, now) => {
    if (boosting !== last) {
      if (boosting && now - since > 0.4) {
        boom(now);
        jet.pitch.setValueAtTime(30, now);
        jet.bite.setValueAtTime(8, now);
      }
      since = now;
    }
    last = boosting;
    const age = now - since;
    jet.level.setTargetAtTime(boosting ? 1 : 0, now, boosting ? 0.04 : 0.2);
    jet.pitch.setTargetAtTime(boosting ? 125 + 16 * age : 30, now, boosting ? 0.15 : 0.22);
    jet.bite.setTargetAtTime(boosting ? 2.6 : 1, now, boosting ? 0.3 : 0.15);
    jet.rush.setTargetAtTime(boosting ? 1300 : 250, now, 0.2);
    // Shut within a moment, and then it rolls on slowly.
    jet.gap(!boosting ? 0.009 : age < 0.3 ? 0.0005 : 0.0021 - 0.0015 * Math.cos((age - 0.3) * 2.6), now, boosting ? 0.1 : 0.25);
  };
}

// A mini turbo is a smaller shot of the same, lighter and gone sooner: a zap up, and
// then it sinks as the push dies away. There is more of it after a long drift.
export function turbo(context, sounds, out) {
  const jet = plasma(context, sounds, out, { growl: 0.42, air: 0.8, whine: 0.07 });
  let last = 0, since = -9, strength = 0;
  return ({ turbo: push }, now) => {
    if (push > last + 0.02) {
      since = now;
      strength = push;
      jet.pitch.setValueAtTime(60, now);
      jet.bite.setValueAtTime(6, now);
    }
    last = push;
    const zap = now - since < 0.12;
    jet.level.setTargetAtTime(push ** 0.55, now, zap ? 0.02 : 0.07);
    jet.pitch.setTargetAtTime(zap ? 210 + 110 * strength : 70 + 140 * push, now, zap ? 0.05 : 0.14);
    jet.bite.setTargetAtTime(1.2 + 1.6 * push, now, 0.1);
    jet.rush.setTargetAtTime(mix(400, 1500, push), now, 0.06);
    jet.gap(zap ? 0.0005 : mix(0.006, 0.0008, push), now, 0.05);
  };
}

// Three short notes and a long, higher one to go.
export function lights(context, _, out) {
  const note = playTone(context, { type: 'triangle', frequency: 440 }), level = new GainNode(context, { gain: 0 });
  connect(note, new BiquadFilterNode(context, { type: 'lowpass', frequency: 2400 }), level, out);
  let last = -1;
  return ({ count }, now) => {
    if (count !== last && count >= 0) {
      note.frequency.setValueAtTime(count ? 440 : 880, now);
      level.gain.cancelScheduledValues(now);
      level.gain.setTargetAtTime(1, now, 0.005);
      level.gain.setTargetAtTime(0, now + (count ? 0.12 : 0.4), count ? 0.05 : 0.15);
    }
    last = count;
  };
}

// Muffled in the menu and at the start line, as if from next door, until the car sets off.
// When another song is up, it fades in as the last one fades out.
export function music(context, sounds, out) {
  const tone = new BiquadFilterNode(context, { type: 'lowpass', frequency: 600 });
  tone.connect(out);
  let song, source, level;
  return ({ driving }, now) => {
    if (song !== sounds.song) {
      level?.gain.setTargetAtTime(0, now, 0.15);
      source?.stop(now + 1.5);
      song = sounds.song;
      level = song && new GainNode(context, { gain: 0 });
      source = song && playLoop(context, song.buffer, song.start);
      if (song) connect(source, level, tone);
      level?.gain.setTargetAtTime(1, now, 0.4);
    }
    tone.frequency.setTargetAtTime(driving ? 11000 : 600, now, driving ? 0.15 : 0.3);
  };
}

const PARTS = { music, engine, tyres, nitrous, turbo, lights };
const KEPT = 4;     // songs in memory at most, as each takes up to 30 MB

export function createSound() {
  let { mode } = storage.get('sound');
  if (![0, 1, 2].includes(mode)) mode = 0;
  let context, master;
  const sounds = {}, channels = {}, updates = {};       // `sounds` holds the noise and the song that is up
  let wanted, others = [], driving = false;
  const songs = new Map();        // { buffer, start } by name, or null for one that is being made

  // Sound is an extra: if a browser cannot make any, the race goes on in silence.
  const attempt = (action) => (...values) => {
    try { action(...values); } catch (error) { console.warn('No sound:', error); mode = 2; }
  };

  // Songs take a moment to make, so that happens in the background: first the one that is
  // up, and while nobody is driving the ones that may come next.
  const makeSongs = attempt(() => {
    if (mode !== 0 || !wanted) return;
    const idle = !driving && ![...songs.values()].includes(null);
    const name = !songs.has(wanted) ? wanted : idle && others.find((other) => !songs.has(other));
    if (!name) return;
    songs.set(name, null);
    const worker = new Worker(new URL('music-worker.js', import.meta.url), { type: 'module' });
    worker.onmessage = async ({ data: { rate, start, ears } }) => {
      worker.terminate();     // it needed a lot of memory
      const length = ears[0].length, buffer = new AudioBuffer({ numberOfChannels: 2, length, sampleRate: rate });
      // It is up to 30 MB, so it goes over in pieces to not hold up a frame.
      for (let at = 0; at < length; at += 5e5) {
        ears.forEach((ear, side) => buffer.copyToChannel(ear.subarray(at, at + 5e5), side, at));
        await new Promise((done) => { setTimeout(done); });
      }
      songs.set(name, { buffer, start });
      sounds.song = songs.get(wanted);
      makeSongs();
    };
    worker.postMessage(name);
  });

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
    for (const name in PARTS) begin(name, PARTS[name]);
  }

  // Browsers only allow sound once the player has pressed something, and do not
  // all agree on what counts, so this is called for every key until it works.
  const wake = attempt(() => {
    if (mode === 2 || context?.state === 'running') return;
    if (!context) open();
    setLevels();
  });

  addEventListener('pointerdown', wake);
  document.addEventListener('visibilitychange', setLevels);

  return {
    wake,
    // Which song is up, and which ones may be next.
    play(song, next) {
      wanted = song;
      others = [...new Set(next)].filter((other) => other !== song).slice(0, KEPT - 1);
      for (const [name, made] of songs) if (made && name !== song && !others.includes(name)) songs.delete(name);
      sounds.song = songs.get(song);
      makeSongs();
    },
    next: attempt(() => {
      mode = (mode + 1) % MODES.length;
      storage.set('sound', { mode });
      flash(MODES[mode]);
      makeSongs();
      wake();
      setLevels();
    }),
    // What the car is doing right now, every frame.
    update(car) {
      if (context?.state === 'running') for (const name in updates) updates[name](car, context.currentTime);
      if (driving === car.driving) return;
      driving = car.driving;
      makeSongs();
    },
  };
}
