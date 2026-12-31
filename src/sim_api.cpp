// The simulation on its own, for the server and the tests. No drawing.
#include <cmath>
#include <emscripten.h>

#include "recording.h"
#include "sim.h"

#define EXPORT extern "C" EMSCRIPTEN_KEEPALIVE

constexpr int MAX_RUN_TICKS = 300 * TICKS_PER_SECOND;   // five minutes, with the countdown
constexpr int ROLL_OUT = 3 * TICKS_PER_SECOND;          // past the finish, until any car has come to a stop

static Track track;
static Tuning tuning;
static Run run;
static uint8_t inputs[MAX_RUN_TICKS];
static struct {
    uint32_t format = RECORDING_FORMAT;
    Pose poses[(MAX_RUN_TICKS + ROLL_OUT) / POSE_TICKS + 1];
} recording;
static int poses;

// Returns what is wrong with the track, or null.
EXPORT const char* sim_load(const char* text) {
    const char* error = track.load(text);
    if (!error) run.reset(track);
    return error;
}

// Replays a whole run: write the inputs to sim_inputs() first. Returns the time
// in milliseconds, or -1 unless the last input is the one that finishes.
EXPORT int sim_max_ticks() { return MAX_RUN_TICKS; }
EXPORT uint8_t* sim_inputs() { return inputs; }
EXPORT int sim_replay(int count) {
    if (count < 1 || count > MAX_RUN_TICKS) return -1;
    run.reset(track);
    poses = 0;
    const auto drive = [](Run& run, int tick, uint8_t input) {
        if (tick % POSE_TICKS == 0) recording.poses[poses++] = poseOf(run);
        run.step(track, tuning, input);
    };
    for (int i = 0; i < count; i++) {
        if (run.finished) return -1;
        drive(run, i, inputs[i]);
    }
    if (!run.finished) return -1;
    Run after = run;
    for (int i = 0; i < ROLL_OUT; i++) drive(after, count + i, BRAKE);
    return run.timeMs;
}
// That run as a recording, see recording.h.
EXPORT const uint8_t* sim_recording() { return (const uint8_t*)&recording; }
EXPORT int sim_recording_bytes() { return (int)(offsetof(decltype(recording), poses) + poses * sizeof(Pose)); }

// Step by step, for the tests.
EXPORT void sim_reset() { run.reset(track); }
EXPORT void sim_go() { run.reset(track), run.countdown = 0, run.started = true; }     // skips the countdown
EXPORT void sim_step(int input) { run.step(track, tuning, (uint8_t)input); }
EXPORT void sim_place(double x, double z, double heading, double speed) {
    run.car.pos = {x, z};
    run.car.heading = heading;
    run.car.vel = {std::cos(heading) * speed, std::sin(heading) * speed};
    run.nearest = 0;
}
// Stops the car where it is and has it face another way.
EXPORT void sim_turn(double heading) { run.car.heading = heading, run.car.vel = {}; }
EXPORT double sim_x() { return run.car.pos.x; }
EXPORT double sim_z() { return run.car.pos.z; }
EXPORT double sim_heading() { return run.car.heading; }
EXPORT double sim_speed() { return std::hypot(run.car.vel.x, run.car.vel.z); }
EXPORT double sim_height() { return track.place(run.car.pos, run.nearest).y; }
EXPORT double sim_pitch() { return track.place(run.car.pos, run.nearest).pitch; }
EXPORT double sim_beside() { return track.beside(run.car.pos, run.nearest); }
EXPORT int sim_segment() { return run.nearest; }
EXPORT double sim_off_road() { return run.car.offRoad; }
EXPORT int sim_on_road() { return run.car.offRoad <= (track.wayOf(run.nearest).dirt ? tuning.dirt : 0); }
EXPORT int sim_drifting() { return run.car.side; }
EXPORT double sim_turbo_saved() { return run.car.turboSaved(tuning); }
EXPORT double sim_turbo() { return run.car.turbo; }
EXPORT double sim_launch() { return run.car.launch; }
EXPORT int sim_countdown() { return run.countdown; }
EXPORT double sim_nitro_left() { return run.nitroLeft(tuning); }
EXPORT int sim_boosting() { return run.car.boosting; }
EXPORT int sim_ticks() { return run.ticks; }
EXPORT int sim_started() { return run.started; }
EXPORT int sim_finished() { return run.finished; }
EXPORT int sim_missed_gate() { return run.missedGate; }
EXPORT int sim_time_ms() { return run.timeMs; }
EXPORT int sim_gates_passed() { return (int)run.splits.size(); }

EXPORT double sim_half_width() { return track.halfWidth; }
EXPORT int sim_line_count() { return (int)track.line.size(); }
EXPORT double sim_line_x(int i) { return track.line[i].x; }
EXPORT double sim_line_z(int i) { return track.line[i].z; }
EXPORT double sim_line_height(int i) { return track.height[i]; }
EXPORT double sim_rail(int i, int side) { return track.rail[side][i]; }   // 0 left, 1 right
EXPORT int sim_bridge(int i) { return track.bridge[i]; }
EXPORT int sim_tunnel(int i) { return track.tunnel[i]; }
EXPORT int sim_way(int i) { return track.way[i]; }
EXPORT int sim_way_count() { return (int)track.ways.size(); }
EXPORT int sim_way_first(int w) { return track.ways[w].first; }
EXPORT int sim_way_last(int w) { return track.ways[w].last; }
EXPORT int sim_way_from(int w) { return track.ways[w].from; }
EXPORT int sim_way_to(int w) { return track.ways[w].to; }
EXPORT double sim_way_half_width(int w) { return track.halfWidth - track.ways[w].narrower; }
EXPORT int sim_gate_segment(int i) { return track.gates[i].segment; }
EXPORT double sim_gate_reach(int i) { return track.gates[i].halfWidth; }
EXPORT int sim_gate_count() { return (int)track.gates.size(); }
EXPORT double sim_gate_x(int i) { return track.gates[i].centre.x; }
EXPORT double sim_gate_z(int i) { return track.gates[i].centre.z; }
EXPORT double sim_gate_heading(int i) { return std::atan2(track.gates[i].dir.z, track.gates[i].dir.x); }

EXPORT void sim_tune(int field, double value) { tuning.*TUNING_FIELDS[field].field = value; }
EXPORT double sim_tuned(int field) { return tuning.*TUNING_FIELDS[field].field; }
EXPORT int sim_tune_count() { return (int)TUNING_FIELDS.size(); }
EXPORT const char* sim_tune_name(int field) { return TUNING_FIELDS[field].name; }
