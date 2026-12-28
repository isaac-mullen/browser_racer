// Drives the simulation with the same on/off keys a player has. The tests use it
// to prove a track can be finished, and the track generator can do the same.
import createSim from '../build/sim.mjs';

export const LEFT = 1, RIGHT = 2, THROTTLE = 4, BRAKE = 8, DRIFT = 16, NITRO = 32;

export async function newSim(trackText) {
  const sim = await createSim();
  sim.load = sim.cwrap('sim_load', 'string', ['string']);
  sim.replay = (inputs) => {
    sim.HEAPU8.set(inputs, sim._sim_inputs());
    return sim._sim_replay(inputs.length);
  };
  const names = Array.from({ length: sim._sim_tune_count() }, (_, i) =>
    sim.cwrap('sim_tune_name', 'string', ['number'])(i));
  sim.tune = (name, value) => sim._sim_tune(names.indexOf(name), value);
  sim.tuned = (name) => sim._sim_tuned(names.indexOf(name));
  if (trackText !== undefined) {
    const error = sim.load(trackText);
    if (error) throw new Error(error);
  }
  return sim;
}

const wrap = (angle) => Math.atan2(Math.sin(angle), Math.cos(angle));

// Returns { inputs, timeMs, ... }. timeMs is -1 if it gave up.
// `pace` scales how much of the available cornering grip it dares to use, and
// `drift` has it hold the drift key through every corner that needs slowing for.
// `nitro` has it fire nitrous whenever the road is clear for a good way ahead.
export function drive(sim, { pace = 0.9, drift = false, nitro = false, maxTicks = 180 * 120, onTick } = {}) {
  const line = Array.from({ length: sim._sim_line_count() }, (_, i) =>
    ({ x: sim._sim_line_x(i), z: sim._sim_line_z(i) }));
  const gap = line.map((p, i) => i ? Math.hypot(p.x - line[i - 1].x, p.z - line[i - 1].z) : 0);
  const cornering = sim.tuned('cornering') * (drift ? sim.tuned('driftTurn') : 1);
  const braking = sim.tuned('brake') * 0.75, topSpeed = sim.tuned('topSpeed');

  // Safe speed at each point from the radius of the circle through its neighbours.
  const safe = line.map((p, i) => {
    const a = line[i - 4], b = line[i + 4];
    if (!a || !b) return Infinity;
    const bend = Math.abs(wrap(Math.atan2(b.z - p.z, b.x - p.x) - Math.atan2(p.z - a.z, p.x - a.x)));
    const radius = Math.hypot(b.x - a.x, b.z - a.z) / 2 / Math.max(bend, 1e-6);
    return Math.sqrt(cornering * radius) * pace;
  });

  sim._sim_reset();
  const inputs = [];
  let near = 0, fastest = 0, offRoadTicks = 0;
  while (!sim._sim_finished() && inputs.length < maxTicks) {
    const x = sim._sim_x(), z = sim._sim_z(), speed = sim._sim_speed();
    const away = (i) => Math.hypot(line[i].x - x, line[i].z - z);
    while (near + 1 < line.length && away(near + 1) < away(near)) near++;

    let aim = near, ahead = 0;
    while (aim + 1 < line.length && ahead < 5 + speed * 0.22) ahead += gap[++aim];
    const error = wrap(Math.atan2(line[aim].z - z, line[aim].x - x) - sim._sim_heading());

    let limit = Infinity;
    for (let i = near, d = 0; i < line.length && d < 120; d += gap[++i] ?? 0)
      limit = Math.min(limit, Math.sqrt(safe[i] ** 2 + 2 * braking * d));

    let input = speed > limit + 1.5 ? BRAKE : speed > limit ? 0 : THROTTLE;
    if (error > 0.035) input |= RIGHT;
    if (error < -0.035) input |= LEFT;
    if (drift && Math.min(...safe.slice(near, near + 5)) < topSpeed) input |= DRIFT;
    if (nitro && limit > speed + 25) input |= NITRO;
    if (!inputs.length) input = THROTTLE;
    sim._sim_step(input);
    inputs.push(input);
    fastest = Math.max(fastest, speed);
    if (sim._sim_off_road() > 0) offRoadTicks++;
    onTick?.(input);
  }
  return {
    inputs: Uint8Array.from(inputs),
    timeMs: sim._sim_finished() ? sim._sim_time_ms() : -1,
    topSpeed: fastest, offRoadTicks,
  };
}
