import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import { test } from 'node:test';
import { readTracks } from '../server/files.mjs';
import { BRAKE, choices, DRIFT, drive, LEFT, newSim, NITRO, RIGHT, shortcuts, THROTTLE } from './autopilot.mjs';

// The official tracks, and the ones for practice.
const tracks = ['../tracks/', 'tracks/'].flatMap((folder) => readdirSync(new URL(folder, import.meta.url)).filter((file) => file.endsWith('.txt'))
  .map((file) => ({ file, text: readFileSync(new URL(folder + file, import.meta.url), 'utf8') })));

const STRAIGHT = 'width 12\n0 0\n400 0\n';
const WITH_CHECKPOINT = 'width 12\n0 0\n100 0 cp\n200 0\n';
const WIDE = 'width 40\n0 0\n5000 0\n';
// Straight over something 10 metres high: a bridge, or a hill.
const BRIDGE = 'width 12\n0 0\n100 0 0 bridge\n200 0 10 bridge cp\n300 0 10 bridge\n400 0 0 bridge\n600 0\n';
const TUNNEL = BRIDGE.replaceAll('bridge', 'tunnel'), HILL = BRIDGE.replaceAll(' bridge', '');
// A bend to the right, and a way straight through the middle of it that is half as wide.
const FORK = 'width 16\n0 0\n100 0 cp\n150 0\n260 0\n330 40\n400 90\n470 40\n540 0\n650 0\n700 0 cp\n800 0\n';
const BRANCH = 'branch 8\n150 0\n260 -8\n330 -20\n400 -26\n470 -20\n540 -8\n650 0\n';
const step = (sim, ticks, input) => { for (let i = 0; i < ticks; i++) sim._sim_step(input); };
const near = (a, b, within, what) => assert.ok(Math.abs(a - b) <= within, `${what}: ${a} vs ${b}`);

// What is in the recording of the latest replay: see src/recording.h.
function posesOf(sim) {
  const data = new DataView(sim.HEAPU8.buffer, sim._sim_recording(), sim._sim_recording_bytes());
  assert.equal(data.getUint32(0, true), 1, 'the format');
  return Array.from({ length: (data.byteLength - 4) / 16 }, (_, i) => {
    const at = 4 + i * 16;
    return {
      x: data.getInt32(at, true) / 1000, z: data.getInt32(at + 4, true) / 1000, heading: data.getUint16(at + 8, true) * 2 * Math.PI / 65536,
      segment: data.getUint16(at + 10, true), side: data.getInt8(at + 12), turning: data.getInt8(at + 13) / 127, steer: data.getInt8(at + 14) / 127,
    };
  });
}

for (const { file, text } of tracks) {
  test(`${file} can be finished in a sensible time without leaving the road, whichever way`, async () => {
    const sim = await newSim(text), times = [];
    for (const ways of choices(sim)) for (const drift of [false, true]) {
      const run = drive(sim, { ways, drift });
      assert.ok(run.timeMs > 60_000 && run.timeMs < 120_000, `took ${run.timeMs} ms by ${ways}`);
      assert.equal(run.offRoadTicks, 0);
      if (ways.length < 2 && drift) times.push(run.timeMs);
    }
    const [main, ...branches] = times;
    for (const time of branches) assert.ok(time < main && time > main - 3000, `a branch is worth taking, but not a must: ${times}`);
  });

  test(`${file} is quicker with the drift key, but not by too much`, async () => {
    const sim = await newSim(text);
    const grip = drive(sim), drift = drive(sim, { drift: true });
    assert.equal(drift.offRoadTicks, 0);
    const gain = 1 - drift.timeMs / grip.timeMs;
    assert.ok(gain > 0.01 && gain < 0.13, `${(gain * 100).toFixed(1)}% quicker`);
  });

  test(`${file} is a few seconds quicker with nitrous`, async () => {
    const sim = await newSim(text);
    const without = drive(sim, { drift: true }), boosted = drive(sim, { drift: true, nitro: true });
    assert.equal(boosted.offRoadTicks, 0);
    const gain = without.timeMs - boosted.timeMs;
    assert.ok(gain > 1500 && gain < 12_000, `${gain} ms quicker`);
  });

  test(`${file} is recorded as it was driven, from the countdown until the car has stopped`, async () => {
    const sim = await newSim(text), { inputs, timeMs } = drive(sim, { drift: true, nitro: true });
    assert.equal(sim.replay(inputs), timeMs);
    const poses = posesOf(sim), last = poses.at(-1), drifts = new Set();
    assert.equal(poses.length, Math.ceil((inputs.length + 3 * 120) / 6));
    sim._sim_reset();
    for (const [tick, input] of inputs.entries()) {
      if (tick % 6 === 0) {
        const { x, z, heading, segment, side, turning, steer } = poses[tick / 6];
        assert.ok(Math.hypot(x - sim._sim_x(), z - sim._sim_z()) < 0.001, `tick ${tick}`);
        near(Math.sin((heading - sim._sim_heading()) / 2), 0, 0.0001, `heading at tick ${tick}`);
        assert.equal(segment, sim._sim_segment());
        if (sim._sim_drifting()) assert.equal(side, sim._sim_drifting());
        assert.ok(Math.abs(turning) <= 1 && Math.abs(steer) <= 1);
        drifts.add(side);
      }
      sim._sim_step(input);
    }
    assert.deepEqual([...drifts].sort(), [-1, 0, 1]);
    assert.deepEqual(last, poses.at(-2), 'it stands');
    const finish = sim._sim_gate_count() - 1, heading = sim._sim_gate_heading(finish);
    const beyond = (last.x - sim._sim_gate_x(finish)) * Math.cos(heading) + (last.z - sim._sim_gate_z(finish)) * Math.sin(heading);
    assert.ok(beyond > 10 && beyond < 90, `${beyond} metres past the finish`);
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
    const ways = Array.from({ length: sim._sim_way_count() }, (_, way) => {
      const first = sim._sim_way_first(way), reach = sim._sim_way_half_width(way) + 0.8;    // road plus kerb
      const points = Array.from({ length: sim._sim_way_last(way) - first + 1 }, (_, k) => first + k).map((i) => (
        { reach, x: sim._sim_line_x(i), z: sim._sim_line_z(i), up: sim._sim_line_height(i), apart: sim._sim_bridge(i) || sim._sim_tunnel(i) }));
      let along = 0;
      points.forEach((p, i) => { p.at = along += i ? Math.hypot(p.x - points[i - 1].x, p.z - points[i - 1].z) : 0; });
      return points;
    });
    // A bridge or a tunnel has to leave room for a car, its camera and a lamp.
    const touch = (a, b) => Math.hypot(a.x - b.x, a.z - b.z) <= a.reach + b.reach && !((a.apart || b.apart) && Math.abs(a.up - b.up) > 8.5);
    for (const way of ways) for (const a of way) for (const b of way) {
      // Going round a half circle covers pi/2 times the distance across it.
      if (b.at - a.at > a.reach * Math.PI + 4) assert.ok(!touch(a, b), `road ${a.at.toFixed()} m and ${b.at.toFixed()} m in touch`);
    }
    // A branch leaves the main road once, comes back to it once and touches nothing else.
    const [main, ...branches] = ways;
    branches.forEach((branch, n) => {
      const [from, to] = [sim._sim_way_from(n + 1), sim._sim_way_to(n + 1)], others = branches.filter((other) => other !== branch).flat();
      const clear = branch.map((p) => !main.slice(from, to + 1).some((q) => touch(p, q))), out = clear.indexOf(true), back = clear.lastIndexOf(true);
      const alone = branch.slice(out, back + 1);
      assert.ok(clear.slice(out, back + 1).every(Boolean) && alone.length > 50, `branch ${n + 1} is by itself from point ${out} to ${back}`);
      for (const p of alone) assert.ok(![...main.slice(0, from), ...main.slice(to + 1), ...others].some((q) => touch(p, q)), `branch ${n + 1} at ${p.at.toFixed()} m`);
    });
  });

  test(`${file} has no shortcuts across country`, async () => {
    const [best] = shortcuts(await newSim(text));
    assert.ok(!best || best.gain < 0.1, JSON.stringify(best));
  });
}

// The leaderboards keep every time for good, so all of them have to be made with the same car
// on the same road. This is what a lap by the autopilot takes. If you change the driving or a
// track on purpose, put the new numbers in here and think about emptying the boards, see
// "Look after the leaderboards" in README.md.
const LAPS = { frostline: 96_486, shoreline: 93_596, skyline: 76_623 };
test('a lap takes as long as when the times on the leaderboards were set', async () => {
  const laps = {};
  for (const { name, text } of readTracks()) laps[name] = drive(await newSim(text), { drift: true, nitro: true }).timeMs;
  assert.deepEqual(laps, LAPS);
});

// Steps on the gas so many seconds before the start and stays on it.
const startWith = (sim, seconds) => {
  sim._sim_reset();
  step(sim, 360 - Math.round(seconds * 120), 0);
  step(sim, Math.round(seconds * 120), THROTTLE);
};

test('the clock starts after a countdown of three seconds, in which nothing moves the car', async () => {
  const sim = await newSim(STRAIGHT);
  sim._sim_reset();
  for (let i = 0; i < 359; i++) sim._sim_step(i % 64);
  assert.equal(sim._sim_started(), 0);
  sim._sim_step(LEFT | NITRO);
  assert.equal(sim._sim_started(), 1);
  assert.deepEqual([sim._sim_ticks(), sim._sim_x(), sim._sim_speed(), sim._sim_heading(), sim._sim_nitro_left()], [0, 0, 0, 0, 1]);
  sim._sim_step(0);
  assert.equal(sim._sim_ticks(), 1, 'whether or not anybody drives');
});

test('stepping on the gas 1.8 seconds before the start gives a boost, less so the further off', async () => {
  const sim = await newSim(STRAIGHT);
  const boost = (seconds) => { startWith(sim, seconds); return sim._sim_launch(); };
  for (const perfect of [1.7, 1.8, 1.9]) assert.equal(boost(perfect), 1, `${perfect} s`);
  for (const [better, worse] of [[2, 2.2], [1.6, 1.4]]) assert.ok(1 > boost(better) && boost(better) > boost(worse) && boost(worse) > 0.2, `${better} and ${worse} s`);
  for (const wrong of [3, 2.3, 1.3, 0.5, 0]) assert.equal(boost(wrong), 0, `${wrong} s`);

  startWith(sim, 0);
  sim._sim_reset(); step(sim, 144, THROTTLE); step(sim, 216, 0);
  assert.equal(sim._sim_launch(), 0, 'letting go loses it');
  sim._sim_reset(); step(sim, 100, THROTTLE); step(sim, 44, 0); step(sim, 216, THROTTLE);
  assert.equal(sim._sim_launch(), 1, 'the last press is the one that counts');

  const after = (early, seconds = 1) => { startWith(sim, early); step(sim, seconds * 120, THROTTLE); return sim._sim_speed(); };
  assert.ok(after(1.8) > after(0) * 3, `${after(1.8)} and ${after(0)} m/s a second in`);
  assert.ok(after(2.1) > after(0) * 2, `${after(2.1)} m/s after a start that was only good`);
  assert.ok(after(1.8, 2) > sim.tuned('topSpeed') + 3, 'it goes past top speed');
  assert.equal(after(3), after(0));
});

test('the finish time falls inside the final tick, at the exact crossing point', async () => {
  const sim = await newSim(STRAIGHT);
  sim._sim_go();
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

  sim._sim_place(90, 18, 0, 30);
  step(sim, 60, THROTTLE);
  assert.ok(sim._sim_x() > 100);
  assert.equal(sim._sim_gates_passed(), 0);
  step(sim, 60, THROTTLE);
  assert.equal(sim._sim_missed_gate(), 1, 'which the driver is told within a second');
});

test('running wide through a checkpoint still counts, up to ten metres past the kerb', async () => {
  const sim = await newSim(WITH_CHECKPOINT);
  for (const side of [-1, 1]) for (const [beyond, passed] of [[9.5, 1], [10.5, 0]]) {
    sim._sim_go();
    sim._sim_step(THROTTLE);
    sim._sim_place(95, side * (6.8 + beyond), 0, 30);
    step(sim, 30, THROTTLE);
    assert.equal(sim._sim_gates_passed(), passed, `${beyond} m past the kerb`);
  }
});

test('hills and scenery are only for show', async () => {
  const flat = drive(await newSim(HILL.replaceAll(' 10', ''))), sim = await newSim(HILL);
  let highest = 0, last = 0;
  const run = drive(sim, { onTick() {
    const height = sim._sim_height();
    assert.ok(Math.abs(height - last) < 0.12, 'no jumps');
    if (height > 1 && height < 9) assert.equal(Math.sign(sim._sim_pitch()), sim._sim_x() < 250 ? 1 : -1, 'it faces the way it goes');
    highest = Math.max(highest, last = height);
  } });
  near(highest, 10, 0.01, 'height');
  assert.equal(run.timeMs, flat.timeMs);
  for (let i = 0; i < sim._sim_line_count(); i++) assert.equal(sim._sim_rail(i, 0) + sim._sim_rail(i, 1), 0);
  for (const name of ['forest', 'plaza', 'mountain', 'woods', 'ruins', 'ruins\nsnow']) {
    const dressed = await newSim(HILL.replace('100 0', `scenery ${name}\n100 0`) + 'train -50 90 3\ntrain 700 90 3\nriver 250 -90 -4\nriver 250 90 -4\nsea 700 9 -2\nsea -90 9 -2\n');
    assert.equal(dressed.replay(run.inputs), run.timeMs);
  }
});

test('nobody falls off a bridge or gets through the wall of a tunnel, and leaning on them is slow', async () => {
  for (const text of [BRIDGE, TUNNEL]) {
    const sim = await newSim(text);
    const across = (steering) => {
      sim._sim_go();
      sim._sim_step(THROTTLE);
      sim._sim_place(50, 0, 0, 50);
      let widest = 0;
      for (let i = 0; i < 3000 && sim._sim_x() < 380; i++) {
        sim._sim_step(THROTTLE | steering);
        if (sim._sim_height() > 0) widest = Math.max(widest, Math.abs(sim._sim_z()));
      }
      assert.ok(sim._sim_x() >= 380, 'it gets across');
      assert.equal(sim._sim_gates_passed(), 1);
      return { widest, ticks: sim._sim_ticks() };
    };
    const straight = across(0), left = across(LEFT), right = across(RIGHT);
    for (const lean of [left, right]) {
      assert.ok(lean.widest < 6.8, `${lean.widest} m from the middle`);
      assert.ok(lean.ticks > straight.ticks * 1.2, `${lean.ticks} ticks, ${straight.ticks} without leaning`);
    }
    assert.equal(left.ticks, right.ticks);
  }
});

test('holding the throttle always gets the car away from a rail', async () => {
  const sim = await newSim(BRIDGE);
  for (let heading = 0; heading < 360; heading += 15) {
    sim._sim_go();
    sim._sim_step(THROTTLE);
    sim._sim_place(50, 0, 0, 40);
    while (sim._sim_x() < 200) sim._sim_step(THROTTLE);
    sim._sim_turn(heading * Math.PI / 180);
    step(sim, 360, THROTTLE);
    assert.ok(sim._sim_speed() > 15, `${sim._sim_speed()} m/s after facing ${heading} degrees`);
  }
});

test('a car a little beside the road is led onto a bridge or into a tunnel, one that crosses it is not', async () => {
  for (const text of [BRIDGE, TUNNEL]) {
    const sim = await newSim(text);
    sim._sim_step(THROTTLE);
    sim._sim_place(50, 14, 0, 40);
    step(sim, 360, THROTTLE);
    assert.ok(sim._sim_x() > 150 && sim._sim_height() > 5 && Math.abs(sim._sim_z()) < 6.8);

    sim._sim_place(250, -60, Math.PI / 2, 40);
    let highest = 0;
    for (let i = 0; i < 360; i++) { sim._sim_step(THROTTLE); highest = Math.max(highest, sim._sim_height()); }
    assert.ok(sim._sim_z() > 20, 'it drove right through');
    assert.equal(highest, 0);
  }
});

test('a rail can stand on one side only, and further from the road', async () => {
  for (const [rails, side, gap] of [['left', -1, 0.7], ['right', 1, 0.7], ['left 12', -1, 12], ['right 4', 1, 4]]) {
    const sim = await newSim(`width 12\n0 0\nrails ${rails}\n100 0\nrails none\n900 0\n1000 0\n`);
    // How far to that side the car gets when it steers there all the time.
    const furthest = (to) => {
      sim._sim_go();
      sim._sim_place(200, 0, 0, 40);
      let most = 0;
      for (let i = 0; i < 240; i++) { sim._sim_step(THROTTLE | (to > 0 ? RIGHT : LEFT)); most = Math.max(most, to * sim._sim_z()); }
      return most;
    };
    near(furthest(side), 6.8 + gap - 0.95, 0.5, `rails ${rails}`);
    assert.ok(furthest(-side) > 25, `${furthest(-side)} m where there is none`);
  }
});

test('a rail moves over gently where it has to stand elsewhere', async () => {
  const sim = await newSim('width 12\n0 0\nrails both 8\n100 0\nrails both\n300 0\nrails both 8\n500 0\nrails none\n700 0\n900 0\n');
  for (const side of [0, 1]) {
    const rail = Array.from({ length: sim._sim_line_count() }, (_, i) => sim._sim_rail(i, side));
    near(rail[100], 14.8, 1e-9, 'first'); near(rail[200], 7.5, 1e-9, 'then'); near(rail[300], 14.8, 1e-9, 'and again');
    for (let i = 1; i < rail.length; i++) if (rail[i] && rail[i - 1]) {
      const metres = sim._sim_line_x(i) - sim._sim_line_x(i - 1);
      assert.ok(Math.abs(rail[i] - rail[i - 1]) <= 0.2 * metres + 1e-9, `from ${rail[i - 1]} to ${rail[i]} within ${metres} m`);
    }
  }
});

test('a branch is a road that the driver may take or not', async () => {
  const sim = await newSim(FORK + BRANCH), alone = drive(await newSim(FORK)), seen = [];
  assert.deepEqual(choices(sim), [[], [1]]);
  const main = drive(sim);
  assert.deepEqual([main.timeMs, main.offRoadTicks], [alone.timeMs, 0], 'the main road is the same as ever');
  const branch = drive(sim, { ways: [1], onTick() {
    const way = sim._sim_way(sim._sim_segment());
    if (seen.at(-1) !== way) seen.push(way);
    assert.equal(sim._sim_missed_gate(), 0);
  } });
  assert.deepEqual(seen, [0, 1, 0]);
  assert.equal(branch.offRoadTicks, 0);
  assert.ok(branch.timeMs > 0 && branch.timeMs < main.timeMs - 500, `${branch.timeMs} and ${main.timeMs} ms`);
  assert.equal(sim._sim_gates_passed(), 3);
  assert.equal(sim.replay(branch.inputs), branch.timeMs);

  // On the branch the driver hears of a checkpoint missed before it, and only of that.
  for (const x of [100, 101]) {
    sim._sim_go();
    sim._sim_place(x - 0.5, 0, 0, 40); step(sim, 6, THROTTLE);
    sim._sim_place(400, -26, 0, 40); step(sim, 6, THROTTLE);
    assert.equal(sim._sim_way(sim._sim_segment()), 1);
    assert.equal(sim._sim_missed_gate(), x > 100 ? 1 : 0);
  }
});

test('a branch is as wide as it says, and dirt is slower than a road but no trap', async () => {
  const times = [];
  for (const kind of ['', ' dirt']) {
    const sim = await newSim(FORK + BRANCH.replace('branch 8', 'branch 8' + kind)), dirt = kind ? sim.tuned('dirt') : 0;
    const offRoad = (z) => { sim._sim_go(); sim._sim_place(400, z, 0, 0); sim._sim_step(0); return sim._sim_off_road(); };
    for (const side of [-1, 1]) {
      assert.equal(offRoad(-26 + side * 4.7), dirt, 'road and kerb');
      assert.ok(offRoad(-26 + side * 6) > dirt && offRoad(-26 + side * 6) < 1, 'its edge');
      assert.equal(offRoad(-26 + side * 20), 1, 'and beyond');
    }
    const run = drive(sim, { ways: [1] });
    assert.equal(run.offRoadTicks, 0);
    times.push(run.timeMs);
  }
  const [road, dirt] = times, main = drive(await newSim(FORK)).timeMs;
  assert.ok(dirt > road + 100 && dirt < main, `${road} ms by road, ${dirt} by dirt, ${main} the long way round`);
});

test('a moment beside the road costs little, staying there costs a lot', async () => {
  const sim = await newSim(WIDE);
  const speedAfter = (outside, seconds) => {
    sim._sim_go();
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
    sim._sim_go();
    step(sim, 200, THROTTLE); step(sim, 40, THROTTLE | a); step(sim, 30, b); step(sim, 40, BRAKE | a);
    step(sim, 30, THROTTLE | b | DRIFT); step(sim, 30, THROTTLE | a | NITRO); step(sim, 30, THROTTLE);
    return [sim._sim_x(), sim._sim_z(), sim._sim_heading(), sim._sim_speed()];
  };
  const [x1, z1, h1, v1] = path(LEFT, RIGHT), [x2, z2, h2, v2] = path(RIGHT, LEFT);
  near(x1, x2, 1e-9, 'x'); near(z1, -z2, 1e-9, 'z'); near(h1, -h2, 1e-9, 'heading'); near(v1, v2, 1e-9, 'speed');
  assert.ok(Math.abs(z1) > 0.5);
});

test('letting go of the gas slows the car down for any corner, without the brake', async () => {
  const sim = await newSim(WIDE);
  const slow = (input, seconds, from = 63) => {
    sim._sim_go();
    sim._sim_place(100, 0, 0, from);
    step(sim, seconds * 120, input);
    return sim._sim_speed();
  };
  assert.ok(slow(0, 1) > 30 && slow(0, 1) < 45, `${slow(0, 1)} m/s after a second`);
  assert.ok(slow(BRAKE, 1) < slow(0, 1) - 10, 'the brake is still stronger');
  assert.equal(slow(0, 5), 0, 'it comes to a stand, and does not roll back');
  assert.ok(slow(NITRO, 0.5, 45) > 48, 'nitrous alone does not count as letting go');
});

test('full lock turns tighter at low speed, and a short tap is only a nudge', async () => {
  const sim = await newSim(WIDE);
  const turned = (speed, ticks) => {
    sim._sim_go();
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
  for (const speed of [15, 30, 45, 63]) for (const pedal of [THROTTLE, 0, BRAKE]) {
    sim._sim_go();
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

test('at top speed a held key turns inside a circle of 70 metres', async () => {
  const sim = await newSim(WIDE);
  sim._sim_step(THROTTLE);
  sim._sim_place(100, -18, 0, 62);
  step(sim, 30, THROTTLE | RIGHT);
  const before = sim._sim_heading();
  step(sim, 12, THROTTLE | RIGHT);
  const radius = sim._sim_speed() / ((sim._sim_heading() - before) / 0.1);
  assert.ok(radius < 70, `${radius.toFixed(0)} m`);
});

test('a drift turns tighter and comes out faster, but is no use on a straight', async () => {
  const sim = await newSim(WIDE);
  // Full lock until the car is travelling at a right angle to where it came from, and
  // then on up the next road until two seconds have passed.
  const corner = (extra) => {
    sim._sim_go();
    sim._sim_step(THROTTLE);
    sim._sim_place(100, -18, 0, 35);
    for (let ticks = 1; ticks < 240; ticks++) {
      const x = sim._sim_x(), z = sim._sim_z();
      sim._sim_step(THROTTLE | RIGHT | extra);
      if (Math.atan2(sim._sim_z() - z, sim._sim_x() - x) < Math.PI / 2) continue;
      const reach = sim._sim_x() - 100, offRoad = sim._sim_off_road();
      sim._sim_place(100, 0, 0, sim._sim_speed());
      step(sim, 240 - ticks, THROTTLE);
      return { ticks, reach, offRoad, speed: sim._sim_speed(), metres: sim._sim_x() - 100 };
    }
  };
  const grip = corner(0), drift = corner(DRIFT);
  assert.equal(grip.offRoad + drift.offRoad, 0);
  assert.ok(drift.reach < grip.reach - 1 && drift.ticks < grip.ticks - 10, JSON.stringify({ grip, drift }));
  assert.ok(drift.speed > grip.speed + 5 && drift.metres > grip.metres + 10, JSON.stringify({ grip, drift }));

  const straight = (extra) => { sim._sim_go(); step(sim, 360, THROTTLE | extra); return sim._sim_x(); };
  assert.equal(straight(DRIFT), straight(0));
});

test('only a steep turn becomes a drift, and it is over a moment after the turn is', async () => {
  const sim = await newSim(WIDE);
  // Drives on with the drift key held all along. Returns the share of the time that was a drift.
  const drifting = (seconds, steering) => {
    let count = 0;
    for (let i = 0; i < seconds * 120; i++) { sim._sim_step(THROTTLE | DRIFT | steering(i)); count += sim._sim_drifting() !== 0; }
    return count / (seconds * 120);
  };
  for (const speed of [20, 35, 55]) {
    const start = () => { sim._sim_go(); sim._sim_step(THROTTLE); sim._sim_place(100, 0, 0, speed); };
    start();
    assert.equal(drifting(2, () => 0), 0, 'straight on');
    assert.equal(drifting(2, (i) => (i % 24 < 12 ? (i % 48 < 24 ? LEFT : RIGHT) : 0)), 0, 'small corrections');
    assert.equal(drifting(0.4, (i) => (i % 24 < 12 ? RIGHT : 0)), 0, 'a gentle bend, tapping the key half of the time');
    start();
    assert.ok(drifting(0.8, () => RIGHT) > 0.6, 'a held key');
    const saved = sim._sim_turbo_saved();
    assert.ok(saved > 0);
    assert.ok(drifting(0.6, () => 0) === 1, 'it survives a moment of going straight');
    drifting(0.5, () => 0);
    assert.equal(sim._sim_drifting(), 0, 'but no more than that, with the drift key still down');
    assert.equal(sim._sim_turbo_saved(), 0);
    assert.ok(sim._sim_turbo() > saved * 0.4, 'which set off the turbo');
  }
});

test('a drift begins with one slide over the other way, which changes nothing but the place', async () => {
  const sim = await newSim(WIDE), full = sim.tuned('driftSlide');
  // Room to drift in circles: beside the road it is no different, and there is no turbo.
  for (const [name, value] of [['offRoadDrag', 0], ['offRoadGrip', 1], ['offRoadSpeed', sim.tuned('topSpeed')], ['turboPower', 0]]) sim.tune(name, value);
  const drive = (slide, keys) => {
    sim.tune('driftSlide', slide);
    sim._sim_go();
    sim._sim_place(20, 0, 0, 40);
    for (const [ticks, input] of keys) step(sim, ticks, THROTTLE | input);
    return { x: sim._sim_x(), z: sim._sim_z(), speed: sim._sim_speed(), heading: sim._sim_heading() };
  };
  // How far that takes the car from where it would be without the slide: right is above 0.
  const moved = (...keys) => {
    const now = drive(full, keys), without = drive(0, keys);
    assert.equal(now.speed, without.speed);
    assert.equal(now.heading, without.heading);
    return Math.hypot(now.x - without.x, now.z - without.z) * Math.sign(now.z - without.z);
  };
  assert.ok(full >= 0.5 && full <= 1.5);
  near(moved([40, DRIFT | LEFT]), full, 0.01, 'to the right before a drift to the left');
  near(moved([40, DRIFT | RIGHT]), -full, 0.01, 'and the other way round');
  assert.ok(moved([10, DRIFT | LEFT]) > full / 2 && sim._sim_drifting() === 0, 'it comes before the drift');
  near(moved([60, LEFT], [40, DRIFT | LEFT]), full, 0.01, 'steering first');
  near(moved([90, DRIFT], [60, DRIFT | LEFT]), full, 0.01, 'the key long before');
  near(moved([240, DRIFT | LEFT]), full, 0.01, 'only once in a long drift');
  near(moved([25, DRIFT | LEFT], [1, 0], [25, DRIFT | LEFT]), 2 * full, 0.1, 'and again in the next');
  assert.ok(Math.abs(moved([90, DRIFT | LEFT], [90, DRIFT | RIGHT])) < full, 'and back when swinging over');
  assert.equal(moved([60, LEFT]), 0, 'no drift');
  assert.equal(moved([60, DRIFT]), 0, 'no direction');
  assert.ok(Math.abs(moved([5, DRIFT | LEFT], [60, 0])) < full / 3, 'called off');
});

test('steering against a drift opens it up, and only ends it when held for long', async () => {
  const sim = await newSim(WIDE);
  for (const [name, value] of [['offRoadDrag', 0], ['offRoadGrip', 1], ['offRoadSpeed', sim.tuned('topSpeed')]]) sim.tune(name, value);    // room to turn
  // In a steady drift to the left, presses something else for a while and then goes on.
  // Returns how many degrees less that turns the car, and what became of the drift.
  const press = (seconds, key, speed = 35) => {
    const [held, pressed] = [LEFT, key].map((input) => {
      sim._sim_go();
      sim._sim_place(500, 0, 0, speed);
      step(sim, 72, THROTTLE | DRIFT | LEFT);
      let before = sim._sim_heading(), back = 0, over = false;
      for (let i = 0; i < seconds * 120 + 60; i++) {
        sim._sim_step(THROTTLE | DRIFT | (i < seconds * 120 ? input : LEFT));
        back += Math.max(0, sim._sim_heading() - before);
        before = sim._sim_heading();
        over ||= sim._sim_drifting() !== -1;
      }
      return { heading: before, back, over };
    });
    return { less: (pressed.heading - held.heading) * 180 / Math.PI, back: pressed.back * 180 / Math.PI, over: pressed.over };
  };
  for (const speed of [25, 35, 50]) {
    const tap = press(0.1, RIGHT, speed), short = press(0.15, RIGHT, speed), firm = press(0.4, RIGHT, speed), long = press(0.8, RIGHT, speed);
    assert.ok(tap.less > 5 && tap.less < 16 && short.less > tap.less + 4 && short.less < 27, `${tap.less} and ${short.less} degrees at ${speed} m/s`);
    assert.ok(firm.less > short.less + 20 && firm.back > 3, `it turns the car back ${firm.back} degrees at ${speed} m/s`);
    assert.ok(!tap.over && !short.over && !firm.over && short.back < 1, `the drift goes on at ${speed} m/s`);
    assert.ok(long.over && long.back > 20, `holding it swings the car over at ${speed} m/s`);
  }
  for (const seconds of [0.05, 0.1, 0.15, 0.2, 0.3]) assert.ok(press(seconds, RIGHT).less >= press(seconds, 0).less, `letting go for ${seconds} s does no more than that`);

  // None of this is felt without the drift key.
  const usual = sim.tuned('driftCounter');
  const [now, before] = [usual, 1].map((value) => {
    sim.tune('driftCounter', value);
    sim._sim_go();
    sim._sim_place(20, 0, 0, 40);
    for (const [ticks, input] of [[40, LEFT], [25, RIGHT], [30, 0], [50, DRIFT | RIGHT], [30, LEFT], [20, 0]]) step(sim, ticks, THROTTLE | input);
    return [sim._sim_x(), sim._sim_z(), sim._sim_heading()];
  });
  sim.tune('driftCounter', usual);
  assert.deepEqual(now, before);
});

test('a long and shallow bend is one drift, which goes on saving up a turbo', async () => {
  const sim = await newSim(WIDE);
  // Steers into the bend for part of every half a second, and against it or not at all for the rest.
  const bend = (into, otherwise, seconds, speed) => {
    sim._sim_go();
    sim._sim_place(100, 0, 0, speed);
    step(sim, 50, THROTTLE | DRIFT | RIGHT);
    let kept = true, last = 0, growing = 0;
    for (let i = 0; i < seconds * 120; i++) {
      sim._sim_step(THROTTLE | DRIFT | (i % 60 < 60 - into * 120 ? otherwise : RIGHT));
      if (Math.abs(sim._sim_z()) > 15) sim._sim_place(100, 0, sim._sim_heading(), sim._sim_speed());    // room to go on
      kept &&= sim._sim_drifting() === 1;
      if (sim._sim_turbo_saved() > last) growing++;
      last = Math.max(last, sim._sim_turbo_saved());
    }
    return { kept, saved: last, degrees: sim._sim_heading() * 180 / Math.PI };
  };
  for (const speed of [30, 45, 60]) for (const [into, otherwise] of [[0.2, 0], [0.25, 0], [0.3, LEFT], [0.35, LEFT]]) {
    const { kept, saved, degrees } = bend(into, otherwise, 4, speed);
    assert.ok(kept, `${into} s into the bend and then ${otherwise ? 'against it' : 'no key'} at ${speed} m/s`);
    assert.ok(degrees > 60 && degrees < 330, `a shallow one: ${degrees} degrees in 4 s`);
    assert.ok(saved > sim.tuned('turboBlue') * Math.min(1, degrees / 100), `${saved} saved after ${degrees} degrees`);
  }
  const { kept } = bend(0.15, LEFT, 3, 45);
  assert.ok(!kept, 'but steering mostly the other way is no drift any more');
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
    sim._sim_go();
    sim._sim_step(THROTTLE);
    sim._sim_place(2000, -18, 0, speed);
    for (let i = 0; i < ticks; i++) {
      sim._sim_step(input);
      if (Math.abs(sim._sim_z() + 18) > 15) sim._sim_place(2000, -18, sim._sim_heading(), sim._sim_speed());    // room for a full circle
    }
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
  const gains = [0.4, 0.8, 1.2, 1.6, 2].map((seconds) => turboFrom(sim, 35, seconds * 120, THROTTLE | RIGHT | DRIFT));
  assert.equal(gains[0], 0, 'a flick earns nothing');
  for (let i = 1; i < gains.length; i++) assert.ok(gains[i] > gains[i - 1] + 0.1, gains.join(' '));
  assert.ok(gains.at(-1) > 11 && gains.at(-1) < 16, `${gains.at(-1)} m/s at most`);
});

test('the push comes on letting go, dies away, and the brake stops it', async () => {
  const sim = await newSim(WIDE);
  sim._sim_step(THROTTLE);
  sim._sim_place(100, -18, 0, 35);
  step(sim, 120, THROTTLE | RIGHT | DRIFT);
  assert.ok(sim._sim_turbo_saved() > 0.3);
  assert.equal(sim._sim_turbo(), 0);
  sim._sim_step(THROTTLE);
  assert.equal(sim._sim_turbo_saved(), 0);
  assert.ok(sim._sim_turbo() > 0.3);
  const speed = sim._sim_speed();
  step(sim, 12, BRAKE);
  assert.ok(sim._sim_speed() < speed - 3);
  step(sim, 270, THROTTLE);
  assert.equal(sim._sim_turbo(), 0);
});

test('a tight drift fills the turbo quickly, and a shallow one gets there too', async () => {
  const sim = await newSim(WIDE);
  // Taps the key for so many ticks out of every twenty. Returns the ticks a full turbo takes.
  const fill = (held) => {
    sim._sim_go();
    sim._sim_step(THROTTLE);
    for (let ticks = 0; ticks < 1200; ticks++) {
      sim._sim_place(100, 0, 0, 35);
      sim._sim_step(THROTTLE | DRIFT | (ticks % 20 < held ? RIGHT : 0));
      if (sim._sim_turbo_saved() === 1) return ticks;
    }
  };
  const tight = fill(20), shallow = fill(13);
  assert.ok(tight > 180 && tight < 250, `${tight} ticks`);
  assert.ok(shallow > tight * 1.4 && shallow < tight * 3, `${tight} and ${shallow} ticks`);
  assert.equal(fill(10), undefined, 'too shallow to be a drift');
});

test('an ordinary corner earns part of the turbo, only a long one all of it', async () => {
  const sim = await newSim(WIDE);
  const saved = (degrees) => {
    sim._sim_go();
    sim._sim_step(THROTTLE);
    sim._sim_place(100, 0, 0, 35);
    while (sim._sim_heading() * 180 / Math.PI < degrees) {
      sim._sim_step(THROTTLE | RIGHT | DRIFT);
      if (Math.abs(sim._sim_z()) > 15) sim._sim_place(100, 0, sim._sim_heading(), sim._sim_speed());
    }
    return sim._sim_turbo_saved();
  };
  const blue = sim.tuned('turboBlue'), purple = sim.tuned('turboPurple');
  assert.equal(saved(30), 0, 'a flick');
  assert.ok(saved(60) > 0.2 && saved(60) < blue, `${saved(60)} after a bend is yellow`);
  assert.ok(saved(90) > blue && saved(150) < purple, `${saved(90)} after a right angle is blue, and so is ${saved(150)} much later`);
  assert.ok(saved(180) > purple && saved(180) < 1, `${saved(180)} after a whole hairpin is purple`);
  assert.equal(saved(220), 1);
});

test('drifting on into a bend the other way sets off the turbo and saves up a new one', async () => {
  const sim = await newSim(WIDE);
  sim._sim_step(THROTTLE);
  sim._sim_place(100, -18, 0, 35);
  step(sim, 115, THROTTLE | RIGHT | DRIFT);
  const saved = sim._sim_turbo_saved();
  assert.ok(saved > 0.3);
  step(sim, 9, THROTTLE | LEFT | DRIFT);
  near(sim._sim_turbo_saved(), saved, 0.1, 'a small correction costs nothing');
  assert.equal(sim._sim_turbo(), 0);
  let most = 0;
  for (let i = 0; i < 150; i++) {
    if (Math.abs(sim._sim_z()) > 15) sim._sim_place(100, 0, sim._sim_heading(), sim._sim_speed());    // room to go on
    sim._sim_step(THROTTLE | LEFT | DRIFT);
    most = Math.max(most, sim._sim_turbo());
  }
  near(most, saved, 0.1, 'all of it was set off');
  assert.ok(sim._sim_turbo_saved() > 0, 'and the next is on its way');
});

test('holding drift on a straight earns nothing, and weaving there next to nothing', async () => {
  const sim = await newSim(WIDE);
  assert.equal(turboFrom(sim, 50, 240, THROTTLE | DRIFT), 0);
  // Slides one way and the other for so many ticks each, with a gap in between.
  const weave = (speed, ticks, slide, gap, times) => {
    sim._sim_go();
    sim._sim_step(THROTTLE);
    if (speed) sim._sim_place(100, 0, 0, speed);
    const from = sim._sim_x();
    let most = 0;
    for (let i = 0; i < ticks; i++) {
      const at = i - (speed ? 0 : 60) + slide / 2, count = Math.floor(at / (slide + gap));     // half a slide first
      const turning = slide && i >= (speed ? 0 : 60) && count < times;
      const drift = turning && at % (slide + gap) < slide ? DRIFT : 0;
      sim._sim_step(THROTTLE | drift | (turning ? (count % 2 ? LEFT : RIGHT) : 0));
      most = Math.max(most, sim._sim_turbo());
    }
    return { metres: sim._sim_x() - from, most };
  };
  for (const [speed, ticks] of [[62, 1800], [0, 900], [31, 780]]) {
    const straight = weave(speed, ticks, 0).metres;
    let fired = 0;
    for (let slide = 40; slide <= 200; slide += 10) for (const gap of [0, 6, 12]) for (const times of [2, 3, 5, Infinity]) {
      const { metres, most } = weave(speed, ticks, slide, gap, times);
      if (most > 0.1) fired++;
      assert.ok(metres < straight * 1.01, `${slide} and ${gap} ticks, ${times} times: ${metres} vs ${straight} m`);
    }
    assert.ok(fired > 5, 'some of them did set off a turbo');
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

test('a tank of nitrous lasts for so long, in one go or in short bursts', async () => {
  const sim = await newSim(WIDE), tank = sim.tuned('nitroTime') * 120;
  const used = (on, off) => {
    sim._sim_go();
    assert.equal(sim._sim_nitro_left(), 1);
    let ticks = 0;
    for (let i = 0; i < 1500; i++) {
      sim._sim_step(THROTTLE | (i % (on + off) < on ? NITRO : 0));
      ticks += sim._sim_boosting();
    }
    assert.equal(sim._sim_nitro_left(), 0);
    return ticks;
  };
  assert.equal(used(1, 0), tank, 'holding the key on an empty tank keeps it empty');
  assert.equal(used(7, 13), tank);
});

test('two seconds after the last use the tank fills up, in five seconds, until it is used again', async () => {
  const sim = await newSim(WIDE), left = () => sim._sim_nitro_left();
  step(sim, 600, THROTTLE | NITRO);
  assert.equal(left(), 0);
  step(sim, 240, THROTTLE);
  assert.equal(left(), 0, 'nothing for two seconds');
  step(sim, 120, THROTTLE);
  near(left(), 0.2, 0.001, 'a fifth in the next one');
  step(sim, 300, THROTTLE);
  near(left(), 0.7, 0.001);

  // One touch of the key is enough to stop it, and the wait begins again.
  step(sim, 1, THROTTLE | NITRO);
  assert.equal(sim._sim_boosting(), 1);
  const after = left();
  assert.ok(after < 0.7);
  step(sim, 240, THROTTLE);
  assert.equal(left(), after);
  step(sim, 60, THROTTLE);
  near(left(), after + 0.1, 0.001);
  step(sim, 600, THROTTLE);
  assert.equal(left(), 1, 'full, and no more than that');
  step(sim, 30, THROTTLE | NITRO);
  near(left(), 1 - 30 / (sim.tuned('nitroTime') * 120), 0.001);
});

test('a blue mini turbo gives back 40% of the missing nitrous, a purple one 70%', async () => {
  const sim = await newSim(WIDE);
  // Burns so many ticks of nitrous, drifts for so long, and returns what is in the tank before and after.
  const drift = (burn, ticks, then = 0) => {
    sim._sim_go();
    step(sim, burn, THROTTLE | NITRO);
    sim._sim_place(2000, 0, 0, 35);
    for (let i = 0; i < ticks; i++) {
      sim._sim_step(THROTTLE | RIGHT | DRIFT);
      if (Math.abs(sim._sim_z()) > 15) sim._sim_place(2000, 0, sim._sim_heading(), sim._sim_speed());
    }
    const before = sim._sim_nitro_left(), saved = sim._sim_turbo_saved();
    for (let i = 0; i < 90 && !sim._sim_turbo(); i++) sim._sim_step(THROTTLE | then);
    return { before, saved, after: sim._sim_nitro_left() };
  };
  const [blue, purple] = [sim.tuned('turboBlue'), sim.tuned('turboPurple')];
  for (const [ticks, least, most, share] of [[70, 0.1, blue, 0], [130, blue, purple, 0.4], [220, purple, 1.01, 0.7]]) {
    for (const burn of [600, 225, 45]) {
      const { before, saved, after } = drift(burn, ticks);
      assert.ok(saved > least && saved < most, `${saved} saved in ${ticks} ticks`);
      near(after, before + share * (1 - before), 0.005, `${ticks} ticks of drifting with ${before} in the tank`);
    }
    assert.equal(drift(0, ticks).after, 1, 'a full tank stays full');
  }
  const { before, after } = drift(225, 130, LEFT | DRIFT);
  near(after, before + 0.4 * (1 - before), 0.005, 'swinging straight into the next drift counts too');
});

test('nitrous needs no throttle, and the brake wins', async () => {
  const sim = await newSim(WIDE);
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
  const sim = await newSim(WIDE), tank = sim.tuned('nitroTime') * 120;
  const reach = (from) => {
    sim._sim_go();
    for (let i = 0; i < 1200; i++) sim._sim_step(THROTTLE | (i >= from && i < from + tank ? NITRO : 0));
    return sim._sim_x();
  };
  assert.ok(reach(0) > reach(Infinity) + 20, 'it does help from a standstill');
  assert.ok(reach(180) > reach(0) + 5, 'but more on the move');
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
    ['width 12\n0 0\n50 0 300\n90 0\n', /range/], ['width 12\n0 0\n50 0 8 bridge\n', /cannot be on a bridge/],
    ['width 12\n0 0\n50 0 8 bridge\n90 0 8 bridge\n140 0\n', /needs a checkpoint/], ['width 12\n0 0\n50 0\nloop 20 20\n90 20\n', /expected/],
    ['width 12\nscenery moon\n0 0\n50 0\n', /city, forest, plaza, mountain, woods or ruins/], ['width 12\nsnow deep\n0 0\n50 0\n', /expected/], ['width 12\n0 0\n50 0\ntrain 0 9\n', /expected/],
    ['width 12\n0 0\n50 0\nriver 0 9 1\n', /at least two/], ['width 12\n0 0\n50 0\ntrain 0 9 1\n\ntrain 9 9 1\n', /at least two/],
    ['width 12\n0 0\n50 0\nsea 0 9 1\n', /at least two/], ['width 12\n0 0\n50 0\nsea 0 9 1\nsea 0 9 1\n', /close/],
    ['width 12\n0 0\n50 0 8 tunnel\n', /in a tunnel/], ['width 12\n0 0\n50 0 8 tunnel\n90 0 8 tunnel\n140 0\n', /needs a checkpoint/],
    ['width 12\n0 0\n50 0 0 cp cp\n90 0\n', /after a point/], ['width 12\nrails up\n0 0\n50 0\n', /none, left, right or both/],
    ...['0', '30', 'nan', '-4'].map((gap) => [`width 12\nrails left ${gap}\n0 0\n50 0\n`, /between 0.7 and 20/]),
    // Branches
    ['branch 8', /three points/], ['branch 8 mud', /expected/], [BRANCH.replace('8', '3'), /6 wide/], [BRANCH.replace('8', '17'), /no wider/],
    [BRANCH.replace('150', '151'), /begin on a point/], [BRANCH.replace('650', '651'), /end on a later one/], [BRANCH.replace('150', '0'), /begin on a point/],
    [BRANCH.replace('650', '800'), /end on a later one/], ['branch 8\n650 0\n400 -26\n150 0', /end on a later one/], [BRANCH + BRANCH, /before the next/],
    [BRANCH.replace('-26', '-26 0 cp'), /no checkpoint on a branch/], [BRANCH.replace('650', '700'), /no checkpoint beside/], ['branch 8\n'.repeat(8), /too many branches/],
    [BRANCH.replace('470', 'rails right\n470'), /rails are in the way/], ['branch 8\n150 0\n400 -26 9 bridge\n650 0', null], ['# nothing', null],
  ].map(([text, reason]) => /^(branch|#)/.test(text) ? [FORK + text, reason ?? /accepted/] : [text, reason])) assert.match(sim.load(text) || 'accepted', reason, JSON.stringify(text.replace(FORK, '')));
  assert.equal(sim.load('# note\r\nwidth 12\r\n\r\n0 0\r\n50 0 cp\r\n100 0\r\n'), '');
});
