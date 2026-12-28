import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import { test } from 'node:test';
import { BRAKE, DRIFT, drive, LEFT, newSim, NITRO, RIGHT, THROTTLE } from './autopilot.mjs';

const tracksDir = new URL('../tracks/', import.meta.url);
const tracks = readdirSync(tracksDir).filter((f) => f.endsWith('.txt'))
  .map((file) => ({ file, text: readFileSync(new URL(file, tracksDir), 'utf8') }));

const STRAIGHT = 'width 12\n0 0\n400 0\n';
const WITH_CHECKPOINT = 'width 12\n0 0\n100 0 cp\n200 0\n';
const WIDE = 'width 40\n0 0\n5000 0\n';
const step = (sim, ticks, input) => { for (let i = 0; i < ticks; i++) sim._sim_step(input); };
const near = (a, b, within, what) => assert.ok(Math.abs(a - b) <= within, `${what}: ${a} vs ${b}`);

for (const { file, text } of tracks) {
  test(`${file} can be finished in a sensible time without leaving the road`, async () => {
    const run = drive(await newSim(text));
    assert.ok(run.timeMs > 20_000 && run.timeMs < 75_000, `took ${run.timeMs} ms`);
    assert.equal(run.offRoadTicks, 0);
  });

  test(`${file} is quicker with the drift key, but not by too much`, async () => {
    const sim = await newSim(text);
    const grip = drive(sim), drift = drive(sim, { drift: true });
    assert.equal(drift.offRoadTicks, 0);
    const gain = 1 - drift.timeMs / grip.timeMs;
    assert.ok(gain > 0.01 && gain < 0.11, `${(gain * 100).toFixed(1)}% quicker`);
  });

  test(`${file} is quicker with nitrous, by around a second`, async () => {
    const sim = await newSim(text);
    const without = drive(sim, { drift: true }), boosted = drive(sim, { drift: true, nitro: true });
    assert.equal(sim._sim_nitro_left(), 0);
    assert.equal(boosted.offRoadTicks, 0);
    const gain = without.timeMs - boosted.timeMs;
    assert.ok(gain > 400 && gain < 1600, `${gain} ms quicker`);
  });

  test(`${file} gives the same result every time`, async () => {
    const first = await newSim(text), second = await newSim(text);
    const run = drive(first, { drift: true, nitro: true });
    assert.equal(second.replay(run.inputs), run.timeMs);
    assert.equal(second.replay(run.inputs), run.timeMs);
    for (const get of ['_sim_x', '_sim_z', '_sim_heading', '_sim_speed']) {
      drive(first, { drift: true, nitro: true });
      assert.equal(first[get](), second[get](), get);
    }
  });

  test(`${file} has no overlapping road and no corner tighter than its own width`, async () => {
    const sim = await newSim(text);
    const reach = sim._sim_half_width() + 0.8;    // road plus kerb
    const line = Array.from({ length: sim._sim_line_count() },
      (_, i) => ({ x: sim._sim_line_x(i), z: sim._sim_line_z(i) }));
    let along = 0;
    line.forEach((p, i) => { p.at = along += i ? Math.hypot(p.x - line[i - 1].x, p.z - line[i - 1].z) : 0; });
    for (const a of line) for (const b of line) {
      const gap = Math.hypot(a.x - b.x, a.z - b.z), travelled = b.at - a.at;
      // Going round a half circle covers pi/2 times the distance across it.
      if (travelled > reach * Math.PI + 4) assert.ok(gap > reach * 2, `road ${a.at.toFixed()} m and ${b.at.toFixed()} m in touch`);
    }
  });
}

test('the clock waits for the throttle', async () => {
  const sim = await newSim(STRAIGHT);
  step(sim, 50, LEFT);
  step(sim, 50, BRAKE);
  assert.equal(sim._sim_ticks(), 0);
  assert.equal(sim._sim_heading(), 0);
  sim._sim_step(THROTTLE);
  assert.equal(sim._sim_ticks(), 1);
});

test('the finish time falls inside the final tick, at the exact crossing point', async () => {
  const sim = await newSim(STRAIGHT);
  sim._sim_reset();
  let before = 0;
  while (!sim._sim_finished()) { before = sim._sim_x(); sim._sim_step(THROTTLE); }
  const fraction = (400 - before) / (sim._sim_x() - before);
  assert.ok(fraction > 0 && fraction <= 1);
  assert.equal(sim._sim_time_ms(), Math.floor((sim._sim_ticks() - 1 + fraction) * 1000 / 120));
});

test('skipping a checkpoint does not finish the run, going back for it does', async () => {
  const sim = await newSim(WITH_CHECKPOINT);
  sim._sim_step(THROTTLE);
  sim._sim_place(150, 0, 0, 30);
  step(sim, 240, THROTTLE);
  assert.ok(sim._sim_x() > 200);
  assert.equal(sim._sim_finished(), 0);
  assert.equal(sim._sim_missed_gate(), 1);

  sim._sim_place(90, 0, 0, 30);
  step(sim, 60, THROTTLE);
  assert.equal(sim._sim_gates_passed(), 1);
  assert.equal(sim._sim_missed_gate(), 0);
  step(sim, 480, THROTTLE);
  assert.equal(sim._sim_finished(), 1);
});

test('a checkpoint does not count when crossed backwards or driven around', async () => {
  const sim = await newSim(WITH_CHECKPOINT);
  sim._sim_step(THROTTLE);
  sim._sim_place(110, 0, Math.PI, 30);
  step(sim, 60, THROTTLE);
  assert.ok(sim._sim_x() < 100);
  assert.equal(sim._sim_gates_passed(), 0);

  sim._sim_place(90, 12, 0, 30);
  step(sim, 120, THROTTLE);
  assert.ok(sim._sim_x() > 100);
  assert.equal(sim._sim_gates_passed(), 0);
});

test('a moment beside the road costs little, staying there costs a lot', async () => {
  const sim = await newSim(WIDE);
  const speedAfter = (outside, seconds) => {
    sim._sim_reset();
    sim._sim_step(THROTTLE);
    sim._sim_place(100, sim._sim_half_width() + 0.8 + outside, 0, 45);
    step(sim, seconds * 120, THROTTLE);
    return sim._sim_speed();
  };
  assert.equal(speedAfter(0, 0.5), speedAfter(-10, 0.5), 'the kerb is still road');
  const clipped = speedAfter(1.5, 0.5), wide = speedAfter(6, 0.5), stayed = speedAfter(6, 6);
  assert.ok(clipped > 42, `${clipped} m/s after clipping the edge`);
  assert.ok(wide > 37 && wide < clipped, `${wide} m/s after half a second well off it`);
  assert.ok(stayed > 20 && stayed < 0.6 * sim.tuned('topSpeed'), `${stayed} m/s in the end`);
});

test('left and right are mirror images', async () => {
  const sim = await newSim(WIDE);
  const path = (a, b) => {
    sim._sim_reset();
    step(sim, 200, THROTTLE); step(sim, 40, THROTTLE | a); step(sim, 30, b); step(sim, 40, BRAKE | a);
    step(sim, 30, THROTTLE | b | DRIFT); step(sim, 30, THROTTLE | a | NITRO); step(sim, 30, THROTTLE);
    return [sim._sim_x(), sim._sim_z(), sim._sim_heading(), sim._sim_speed()];
  };
  const [x1, z1, h1, v1] = path(LEFT, RIGHT), [x2, z2, h2, v2] = path(RIGHT, LEFT);
  near(x1, x2, 1e-9, 'x'); near(z1, -z2, 1e-9, 'z'); near(h1, -h2, 1e-9, 'heading'); near(v1, v2, 1e-9, 'speed');
  assert.ok(Math.abs(z1) > 0.5);
});

test('full lock turns tighter at low speed, and a short tap is only a nudge', async () => {
  const sim = await newSim(WIDE);
  const turned = (speed, ticks) => {
    sim._sim_reset();
    sim._sim_step(THROTTLE);
    sim._sim_place(100, 0, 0, speed);
    step(sim, ticks, THROTTLE | RIGHT); step(sim, 30, THROTTLE);
    return sim._sim_heading() * 180 / Math.PI;
  };
  assert.ok(turned(20, 60) > turned(50, 60) * 1.5);
  assert.ok(turned(50, 6) > 0.2 && turned(50, 6) < 1.5, `${turned(50, 6)} degrees`);
});

test('without the drift key the tyres hold, at any speed and even under braking', async () => {
  const sim = await newSim(WIDE);
  for (const speed of [15, 30, 45, 56]) for (const pedal of [THROTTLE, 0, BRAKE]) {
    sim._sim_reset();
    sim._sim_step(THROTTLE);
    sim._sim_place(100, -18, 0, speed);
    let slip = 0;
    for (let i = 0; i < 40 && sim._sim_speed() > 8; i++) {
      const x = sim._sim_x(), z = sim._sim_z();
      sim._sim_step(RIGHT | pedal);
      slip = Math.max(slip, Math.abs(sim._sim_heading() - Math.atan2(sim._sim_z() - z, sim._sim_x() - x)));
    }
    assert.equal(sim._sim_off_road(), 0);
    assert.ok(slip * 180 / Math.PI < 6, `${(slip * 180 / Math.PI).toFixed(1)} degrees sideways at ${speed} m/s, pedal ${pedal}`);
  }
});

test('at top speed a held key turns inside a circle of 55 metres', async () => {
  const sim = await newSim(WIDE);
  sim._sim_step(THROTTLE);
  sim._sim_place(100, -18, 0, 55);
  step(sim, 30, THROTTLE | RIGHT);
  const before = sim._sim_heading();
  step(sim, 12, THROTTLE | RIGHT);
  const radius = sim._sim_speed() / ((sim._sim_heading() - before) / 0.1);
  assert.ok(radius < 55, `${radius.toFixed(0)} m`);
});

test('a drift turns tighter and comes out faster, but is no use on a straight', async () => {
  const sim = await newSim(WIDE);
  // Full lock until the car is travelling at 60 degrees to the road.
  const corner = (extra) => {
    sim._sim_reset();
    sim._sim_step(THROTTLE);
    sim._sim_place(100, -18, 0, 35);
    for (let ticks = 1; ticks < 600; ticks++) {
      const x = sim._sim_x(), z = sim._sim_z();
      sim._sim_step(RIGHT | extra);
      if (Math.atan2(sim._sim_z() - z, sim._sim_x() - x) > Math.PI / 3)
        return { ticks, reach: sim._sim_x() - 100, speed: sim._sim_speed(), grass: sim._sim_off_road() };
    }
  };
  const grip = corner(0), drift = corner(DRIFT);
  assert.equal(grip.grass + drift.grass, 0);
  assert.ok(drift.speed > grip.speed + 0.5, `${drift.speed} vs ${grip.speed} m/s`);
  assert.ok(drift.reach < grip.reach && drift.ticks < grip.ticks);

  const straight = (extra) => { sim._sim_reset(); step(sim, 360, THROTTLE | extra); return sim._sim_x(); };
  assert.equal(straight(DRIFT), straight(0));
});

test('only a steep turn is a drift, and it is over when the turn is', async () => {
  const sim = await newSim(WIDE);
  // Drives on with the drift key held all along. Returns the share of the time that was a drift.
  const drifting = (seconds, steering) => {
    let count = 0;
    for (let i = 0; i < seconds * 120; i++) { sim._sim_step(THROTTLE | DRIFT | steering(i)); count += sim._sim_drifting() !== 0; }
    return count / (seconds * 120);
  };
  for (const speed of [20, 35, 55]) {
    const start = () => { sim._sim_reset(); sim._sim_step(THROTTLE); sim._sim_place(100, 0, 0, speed); };
    start();
    assert.equal(drifting(2, () => 0), 0, 'straight on');
    assert.equal(drifting(2, (i) => (i % 24 < 12 ? (i % 48 < 24 ? LEFT : RIGHT) : 0)), 0, 'small corrections');
    assert.equal(drifting(0.4, (i) => (i % 24 < 12 ? RIGHT : 0)), 0, 'a gentle bend, tapping the key half of the time');
    start();
    assert.ok(drifting(0.6, () => RIGHT) > 0.6, 'a held key');
    const saved = sim._sim_turbo_saved();
    assert.ok(saved > 0);
    drifting(0.3, () => 0);
    assert.equal(sim._sim_drifting(), 0, 'straightened out, with the drift key still down');
    assert.equal(sim._sim_turbo_saved(), 0);
    assert.ok(sim._sim_turbo() > saved * 0.5, 'which set off the turbo');
  }
});

test('letting go of drift straightens the car out at once', async () => {
  const sim = await newSim(WIDE);
  sim._sim_step(THROTTLE);
  sim._sim_place(100, -18, 0, 35);
  const slip = () => {
    const x = sim._sim_x(), z = sim._sim_z();
    sim._sim_step(THROTTLE);
    return Math.abs(sim._sim_heading() - Math.atan2(sim._sim_z() - z, sim._sim_x() - x)) * 180 / Math.PI;
  };
  step(sim, 60, THROTTLE | RIGHT | DRIFT);
  assert.ok(slip() > 6, 'it was sliding');
  step(sim, 48, THROTTLE);
  assert.ok(slip() < 1, 'and 0.4 s later it is not');
});

// Drives like that for a while, then on down a straight. Returns how much faster
// the turbo made the car, half a second in.
function turboFrom(sim, speed, ticks, input) {
  const power = sim.tuned('turboPower');
  const [on, off] = [power, 0].map((value) => {
    sim.tune('turboPower', value);
    sim._sim_reset();
    sim._sim_step(THROTTLE);
    sim._sim_place(2000, -18, 0, speed);
    step(sim, ticks, input);
    assert.equal(sim._sim_off_road(), 0);
    sim._sim_place(100, 0, 0, sim._sim_speed());
    step(sim, 60, THROTTLE);
    return sim._sim_speed();
  });
  sim.tune('turboPower', power);
  return on - off;
}

test('a drift gives a push when it ends, and a longer one gives more', async () => {
  const sim = await newSim(WIDE);
  const gains = [0.25, 0.5, 0.75, 1].map((seconds) => turboFrom(sim, 35, seconds * 120, THROTTLE | RIGHT | DRIFT));
  assert.equal(gains[0], 0, 'a flick earns nothing');
  for (let i = 1; i < gains.length; i++) assert.ok(gains[i] > gains[i - 1] + 0.1, gains.join(' '));
  assert.ok(gains.at(-1) > 4 && gains.at(-1) < 8, `${gains.at(-1)} m/s at most`);
});

test('the push comes on letting go, dies away, and the brake stops it', async () => {
  const sim = await newSim(WIDE);
  sim._sim_step(THROTTLE);
  sim._sim_place(100, -18, 0, 35);
  step(sim, 100, THROTTLE | RIGHT | DRIFT);
  assert.ok(sim._sim_turbo_saved() > 0.3);
  assert.equal(sim._sim_turbo(), 0);
  sim._sim_step(THROTTLE);
  assert.equal(sim._sim_turbo_saved(), 0);
  assert.ok(sim._sim_turbo() > 0.3);
  const speed = sim._sim_speed();
  step(sim, 12, BRAKE);
  assert.ok(sim._sim_speed() < speed - 3);
  step(sim, 240, THROTTLE);
  assert.equal(sim._sim_turbo(), 0);
});

test('a tight drift fills the turbo quickly, and a shallow one gets there too', async () => {
  const sim = await newSim(WIDE);
  // Taps the key for so many ticks out of every twenty. Returns the ticks a full turbo takes.
  const fill = (held) => {
    sim._sim_reset();
    sim._sim_step(THROTTLE);
    for (let ticks = 0; ticks < 1200; ticks++) {
      sim._sim_place(100, 0, 0, 35);
      sim._sim_step(THROTTLE | DRIFT | (ticks % 20 < held ? RIGHT : 0));
      if (sim._sim_turbo_saved() === 1) return ticks;
    }
  };
  const tight = fill(20), shallow = fill(14);
  assert.ok(tight < 150, `${tight} ticks`);
  assert.ok(shallow > tight * 1.4 && shallow < tight * 3, `${tight} and ${shallow} ticks`);
  assert.equal(fill(10), undefined, 'too shallow to be a drift');
});

test('drifting on into a bend the other way sets off the turbo and saves up a new one', async () => {
  const sim = await newSim(WIDE);
  sim._sim_step(THROTTLE);
  sim._sim_place(100, -18, 0, 35);
  step(sim, 80, THROTTLE | RIGHT | DRIFT);
  const saved = sim._sim_turbo_saved();
  assert.ok(saved > 0.3);
  step(sim, 9, THROTTLE | LEFT | DRIFT);
  near(sim._sim_turbo_saved(), saved, 0.1, 'a small correction costs nothing');
  assert.equal(sim._sim_turbo(), 0);
  let most = 0;
  for (let i = 0; i < 110; i++) { sim._sim_step(THROTTLE | LEFT | DRIFT); most = Math.max(most, sim._sim_turbo()); }
  near(most, saved, 0.1, 'all of it was set off');
  assert.ok(sim._sim_turbo_saved() > 0.3, 'and the next is on its way');
});

test('holding drift on a straight or weaving there earns nothing', async () => {
  const sim = await newSim(WIDE);
  assert.equal(turboFrom(sim, 50, 240, THROTTLE | DRIFT), 0);
  // "41R* 17L 9-" is 41 ticks right with drift, 17 left without and 9 straight on.
  const drives = (keys, speed, ticks, repeat) => {
    sim._sim_reset();
    sim._sim_step(THROTTLE);
    if (speed) sim._sim_place(100, 0, 0, speed);
    const from = sim._sim_x();
    let mirrored = false, left = ticks, most = 0;
    const go = (count, input) => {
      for (; count > 0 && left > 0; count--, left--) { sim._sim_step(THROTTLE | input); most = Math.max(most, sim._sim_turbo()); }
    };
    do {
      for (const [, count, way, drift] of keys.matchAll(/(\d+)([LR-])(\*?)/g))
        go(+count, (way === '-' ? 0 : (way === 'L') === mirrored ? RIGHT : LEFT) | (drift ? DRIFT : 0));
      mirrored = !mirrored;
    } while (repeat && left > 0);
    go(left, 0);
    return { metres: sim._sim_x() - from, most };
  };
  // The best that a long search could find: weaving at speed, then wiggling once to get going.
  for (const [speed, ticks, repeat, patterns] of [
    [55, 1800, true, ['47R* 52L* 12R*', '9R* 53L* 9R* 10R 26R*', '9R* 52L* 22R* 2R 24R*']],
    [0, 900, false, ['30R* 1L 76L* 13R 78R* 33L* 4L 11R 18L*', '12- 52R 23L 64L* 36R* 11L 34R 13L*', '26- 22R* 14L 4R 17R 4L 61L* 10R* 34R']],
    [28, 780, false, ['397- 11R* 89- 49L* 88R* 53L* 17R* 11L* 19-*', '272-* 38R* 23L 64L* 53R* 18L* 14R* 30-']],
  ]) {
    const straight = drives('1-', speed, ticks, repeat).metres;
    for (const keys of patterns) {
      const { metres, most } = drives(keys, speed, ticks, repeat);
      assert.ok(most > 0.1, `${keys} sets off a turbo`);
      assert.ok(metres < straight - 1, `${keys}: ${metres} vs ${straight} m`);
    }
  }
});

test('nitrous goes past top speed, and what it gained lasts a while', async () => {
  const sim = await newSim(WIDE), top = sim.tuned('topSpeed');
  sim._sim_step(THROTTLE);
  sim._sim_place(20, 0, 0, top);
  step(sim, 120, THROTTLE | NITRO);
  const fastest = sim._sim_speed();
  assert.ok(fastest > top + 8 && fastest < sim.tuned('nitroSpeed'), `${fastest} m/s`);
  step(sim, 60, THROTTLE);
  assert.ok(sim._sim_speed() > top + (fastest - top) / 2, 'half a second later');
  step(sim, 1200, THROTTLE);
  near(sim._sim_speed(), top, 0.5, 'ten seconds later');
});

test('there is only so much nitrous in a run, however it is used', async () => {
  const sim = await newSim(WIDE), supply = sim.tuned('nitroTime') * 120;
  const used = (on, off) => {
    sim._sim_reset();
    assert.equal(sim._sim_nitro_left(), 1);
    let ticks = 0;
    for (let i = 0; i < 1500; i++) {
      sim._sim_step(THROTTLE | (i % (on + off) < on ? NITRO : 0));
      ticks += sim._sim_boosting();
    }
    assert.equal(sim._sim_nitro_left(), 0);
    return ticks;
  };
  assert.equal(used(1, 0), supply);
  assert.equal(used(7, 13), supply);
});

test('nitrous needs no throttle, but does not start the clock, and the brake wins', async () => {
  const sim = await newSim(WIDE);
  step(sim, 50, NITRO);
  assert.equal(sim._sim_ticks(), 0);
  sim._sim_step(THROTTLE);
  sim._sim_place(20, 0, 0, 40);
  step(sim, 60, THROTTLE | BRAKE | NITRO);
  assert.ok(sim._sim_speed() < 25);
  assert.equal(sim._sim_nitro_left(), 1);
  sim._sim_place(20, 0, 0, 40);
  step(sim, 60, NITRO);
  assert.ok(sim._sim_speed() > 45);
  assert.ok(sim._sim_nitro_left() < 1);
});

test('nitrous is worth more at speed than from a standstill', async () => {
  const sim = await newSim(WIDE), supply = sim.tuned('nitroTime') * 120;
  const reach = (from) => {
    sim._sim_reset();
    for (let i = 0; i < 1200; i++) sim._sim_step(THROTTLE | (i >= from && i < from + supply ? NITRO : 0));
    return sim._sim_x();
  };
  assert.ok(reach(0) > reach(Infinity) + 20, 'it does help from a standstill');
  assert.ok(reach(420) > reach(0) + 5, 'but more on the move');
});

test('beside the road nitrous is wasted', async () => {
  const sim = await newSim(STRAIGHT);
  sim._sim_step(THROTTLE);
  sim._sim_place(20, 20, 0, 40);
  const speeds = [NITRO, 0].map((nitro) => {
    sim._sim_place(20, 20, 0, 40);
    step(sim, 240, THROTTLE | nitro);
    return sim._sim_speed();
  });
  near(speeds[0], speeds[1], 1, 'speed with and without');
});

test('a replay must end exactly at the finish', async () => {
  const sim = await newSim(STRAIGHT);
  const { inputs, timeMs } = drive(sim);
  assert.equal(sim.replay(inputs), timeMs);
  assert.equal(sim.replay(inputs.slice(0, -1)), -1);
  assert.equal(sim.replay(Uint8Array.from([...inputs, 0])), -1);
  assert.equal(sim.replay(new Uint8Array(0)), -1);
  assert.equal(sim._sim_replay(sim._sim_max_ticks() + 1), -1);
  assert.equal(sim.replay(new Uint8Array(sim._sim_max_ticks())), -1);
});

test('broken track files are refused with a reason', async () => {
  const sim = await newSim();
  for (const [text, reason] of [
    ['', /width/], ['width 12\n', /two points/], ['width 2\n0 0\n9 9\n', /width/],
    ['width 12\n0 0\nnonsense\n', /expected/], ['width 12\n0 0\n10 0 xx\n', /expected/],
    ['width 12\n0 0\n10 0 cp extra\n', /expected/], ['width 12\n0 0\nnan 5\n', /range/],
    ['width 12\n0 0\n0.1 0\n', /close/], ['width 12\n0 0 cp\n50 0\n', /start and finish/],
    ['width 12\n' + '#'.repeat(200) + '\n', /long/],
  ]) assert.match(sim.load(text) || 'accepted', reason, JSON.stringify(text.slice(0, 40)));
  assert.equal(sim.load('# note\r\nwidth 12\r\n\r\n0 0\r\n50 0 cp\r\n100 0\r\n'), '');
});
