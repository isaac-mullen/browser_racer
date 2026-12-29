// Drives the simulation with the same on/off keys a player has. The tests use it
// to prove a track can be finished, and the track generator can do the same.
import { openSim } from '../server/files.mjs';

export const LEFT = 1, RIGHT = 2, THROTTLE = 4, BRAKE = 8, DRIFT = 16, NITRO = 32;

export async function newSim(trackText) {
  const sim = await openSim();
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
    sim._sim_go();
  }
  return sim;
}

const wrap = (angle) => Math.atan2(Math.sin(angle), Math.cos(angle));

// Returns { inputs, timeMs, ... }. timeMs is -1 if it gave up.
// `pace` scales how much of the available cornering grip it dares to use, and
// `drift` has it hold the drift key through every corner that needs slowing for.
// `nitro` has it fire nitrous whenever the road is clear for a good way ahead. It lets go when
// the tank is empty, as holding on would keep it empty, and starts again from a third.
// `start` is how many seconds before the start it steps on the gas.
export function drive(sim, { pace = 0.9, drift = false, nitro = false, start = 0, maxTicks = 300 * 120, onTick } = {}) {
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
  for (let left; (left = sim._sim_countdown());) {
    inputs.push(left <= start * 120 ? THROTTLE : 0);
    sim._sim_step(inputs.at(-1));
  }
  let near = 0, fastest = 0, offRoadTicks = 0, burning = false;
  while (!sim._sim_finished() && inputs.length < maxTicks) {
    const x = sim._sim_x(), z = sim._sim_z(), speed = sim._sim_speed();
    const away = (i) => Math.hypot(line[i].x - x, line[i].z - z);
    near = sim._sim_segment();
    if (away(near + 1) < away(near)) near++;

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
    burning = nitro && limit > speed + 25 && sim._sim_nitro_left() > (burning ? 0 : 1 / 3);
    if (burning) input |= NITRO;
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

// Looks for places where driving straight across the city from one part of the road
// to a later one would beat following it, with no checkpoint in between to stop that.
// Returns them as { from, to, gain }, in metres along the road and seconds.
export function shortcuts(sim) {
  const count = sim._sim_line_count() - 1, at = new Float64Array(count).fill(NaN);
  let ticks = 0;
  drive(sim, { drift: true, onTick() { at[sim._sim_segment()] = ++ticks / 120; } });
  const heading = (i) => Math.atan2(sim._sim_line_z(i + 1) - sim._sim_line_z(i), sim._sim_line_x(i + 1) - sim._sim_line_x(i));
  const ground = (i) => at[i] > 0 && sim._sim_rail(i) === 0;
  const gates = Array.from({ length: sim._sim_gate_count() }, (_, i) => sim._sim_gate_segment(i));
  const found = [];
  let from = 1;
  for (const gate of gates) {
    for (let i = from; i < gate; i++) for (let j = i + 8; j <= gate && ground(i); j++) {
      if (!ground(j)) continue;
      const x = sim._sim_line_x(j) - sim._sim_line_x(i), z = sim._sim_line_z(j) - sim._sim_line_z(i);
      const straight = Math.hypot(x, z), across = Math.atan2(z, x);
      if (straight > (j - i) * 2 * 0.8) continue;     // that is just the road
      // Beside the road the car drops from racing speed to about 30 m/s, and it takes
      // some room to turn off and on again.
      const metres = straight + 14 * (Math.abs(wrap(across - heading(i))) + Math.abs(wrap(heading(j) - across)));
      const gain = at[j] - at[i] - (Math.min(metres, 40) / 40 + Math.max(metres - 40, 0) / 30);
      if (gain > 0) found.push({ from: i * 2, to: j * 2, gain });
    }
    from = gate;
  }
  return found.sort((a, b) => b.gain - a.gain);
}
