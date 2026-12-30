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

// The points of the line that lead from the start to the finish: the main road, or a
// branch instead of it wherever `ways` names one, counting from 1.
export function route(sim, ways = []) {
  const points = [];
  let i = 0;
  for (const way of [...ways].sort((a, b) => a - b)) {
    while (i < sim._sim_way_from(way)) points.push(i++);
    for (i = sim._sim_way_first(way); i < sim._sim_way_last(way);) points.push(i++);
    i = sim._sim_way_to(way);
  }
  while (i <= sim._sim_way_last(0)) points.push(i++);
  return points;
}

// Every choice of branches that a driver has.
export const choices = (sim) => Array.from({ length: 2 ** (sim._sim_way_count() - 1) }, (_, bits) =>
  Array.from({ length: sim._sim_way_count() - 1 }, (_, i) => i + 1).filter((way) => bits >> way - 1 & 1));

// Returns { inputs, timeMs, ... }. timeMs is -1 if it gave up.
// `pace` scales how much of the available cornering grip it dares to use, and
// `drift` has it hold the drift key through every corner that needs slowing for.
// `nitro` has it fire nitrous whenever the road is clear for a good way ahead. It lets go when
// the tank is empty, as holding on would keep it empty, and starts again from a third.
// `start` is how many seconds before the start it steps on the gas, and `ways` are the
// branches it takes.
export function drive(sim, { pace = 0.9, drift = false, nitro = false, start = 0, ways = [], maxTicks = 300 * 120, onTick } = {}) {
  const points = route(sim, ways), place = new Map(points.map((point, i) => [point, i]));
  const line = points.map((i) => ({ x: sim._sim_line_x(i), z: sim._sim_line_z(i) }));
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
    // Where a branch begins or ends it can still count as being on the other road.
    near = place.get(sim._sim_segment()) ?? near;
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
    burning = nitro && limit > speed + 25 && sim._sim_nitro_left() > (burning ? 0 : 1 / 3);
    if (burning) input |= NITRO;
    sim._sim_step(input);
    inputs.push(input);
    fastest = Math.max(fastest, speed);
    if (!sim._sim_on_road()) offRoadTicks++;
    onTick?.(input);
  }
  return {
    inputs: Uint8Array.from(inputs),
    timeMs: sim._sim_finished() ? sim._sim_time_ms() : -1,
    topSpeed: fastest, offRoadTicks,
  };
}

// Looks for places where driving straight across country from one part of the road to
// another would beat every way of following it, with no checkpoint in between to stop that.
// Returns them as { from, to, gain }, in metres along the road or its branch, and seconds.
export function shortcuts(sim) {
  const gates = Array.from({ length: sim._sim_gate_count() }, (_, i) => sim._sim_gate_segment(i));
  // For every point the shortest time since the checkpoint before it and to the one after it.
  const parts = gates.map(() => ({ points: new Set(), whole: Infinity })), since = [], until = [];
  for (const ways of choices(sim)) {
    const at = [], points = route(sim, ways);
    let ticks = 0;
    drive(sim, { drift: true, ways, onTick() { at[sim._sim_segment()] = ++ticks / 120; } });
    parts.forEach((part, n) => {
      const first = n ? gates[n - 1] : 1;
      part.whole = Math.min(part.whole, at[gates[n]] - at[first]);
      for (const i of points.slice(points.indexOf(first), points.indexOf(gates[n]))) if (at[i] > 0) {
        part.points.add(i);
        since[i] = Math.min(since[i] ?? Infinity, at[i] - at[first]);
        until[i] = Math.min(until[i] ?? Infinity, at[gates[n]] - at[i]);
      }
    });
  }

  const x = (i) => sim._sim_line_x(i), z = (i) => sim._sim_line_z(i);
  const heading = (i) => Math.atan2(z(i + 1) - z(i), x(i + 1) - x(i));
  // Metres from one point to a later one by road, if there is one.
  const byRoad = (i, j) => {
    const [a, b] = [sim._sim_way(i), sim._sim_way(j)];
    if (a === b) return 2 * (j - i);
    const out = a ? sim._sim_way_last(a) - i : -i, back = b ? j - sim._sim_way_first(b) : j;
    const metres = 2 * (out + back + (b ? sim._sim_way_from(b) : 0) - (a ? sim._sim_way_to(a) : 0));
    return a && b || (a ? j >= sim._sim_way_to(a) : i <= sim._sim_way_from(b)) ? metres : Infinity;
  };
  const name = (i) => sim._sim_way(i) ? `${2 * (i - sim._sim_way_first(sim._sim_way(i)))} on branch ${sim._sim_way(i)}` : 2 * i;
  const found = [];
  for (const { points, whole } of parts) for (const i of points) for (const j of points) {
    if (!(since[j] > since[i])) continue;
    const across = Math.atan2(z(j) - z(i), x(j) - x(i)), straight = Math.hypot(x(j) - x(i), z(j) - z(i));
    const road = byRoad(i, j);
    if (road < 16 || straight > road * 0.8) continue;     // that is just the road
    const out = wrap(across - heading(i)), back = wrap(heading(j) - across);
    if (sim._sim_rail(i, out > 0 ? 1 : 0) || sim._sim_rail(j, back > 0 ? 0 : 1)) continue;
    // Beside the road the car drops from racing speed to about 30 m/s, and it takes
    // some room to turn off and on again.
    const metres = straight + 14 * (Math.abs(out) + Math.abs(back));
    const gain = whole - since[i] - until[j] - (Math.min(metres, 40) / 40 + Math.max(metres - 40, 0) / 30);
    if (gain > 0) found.push({ from: name(i), to: name(j), gain });
  }
  return found.sort((a, b) => b.gain - a.gain);
}
