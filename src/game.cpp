// What the page (web/main.js) can call. The page decides when each tick and
// each frame happens, and the rules all live in sim.cpp.
#include "game.h"

#include <emscripten.h>
#include <utility>

#include "maths.h"
#include "raylib.h"
#include "scene.h"

#define EXPORT extern "C" EMSCRIPTEN_KEEPALIVE

Game game;

static Car blend(const Car& a, const Car& b, double t) {
    const auto mix = [t](double p, double q) { return p + (q - p) * t; };
    Car c = b;
    c.pos = {mix(a.pos.x, b.pos.x), mix(a.pos.z, b.pos.z)};
    c.vel = {mix(a.vel.x, b.vel.x), mix(a.vel.z, b.vel.z)};
    c.heading = mix(a.heading, b.heading);
    c.steer = mix(a.steer, b.steer);
    c.slid = {mix(a.slid.x, b.slid.x), mix(a.slid.z, b.slid.z)};
    return c;
}

EXPORT void game_init(int width, int height) {
    SetTraceLogLevel(LOG_ERROR);
    InitWindow(width, height, "Browser Racer");     // this is also what the browser's tab says
    sceneInit();
    game.theme = &THEMES[0];
    sceneRecolour();
}

// Returns how many real pixels make up one game pixel, so the page can match.
EXPORT int game_resize(int width, int height) { return sceneResize(width, height); }

EXPORT void game_calm(int on) { game.calm = on; }
EXPORT void game_show_map(int on) { game.showMap = on; }

EXPORT void game_restart() {
    game.run.reset(game.track);
    game.input = game.age = 0;
    game.feel.reset();
    game.ghost.stance = {};
}

// Returns what is wrong with the track, or null.
EXPORT const char* game_load(const char* text) {
    if (const char* error = game.track.load(text)) return error;
    game.ghost = {};
    sceneBuild();
    game_restart();
    return nullptr;
}

// The run to race against on this track, as the leaderboard recorded it: see recording.h.
// Write it to where the first of these says, and the second returns whether it can be shown.
// Without any bytes there is no ghost.
static std::vector<uint8_t> recording;
EXPORT uint8_t* game_ghost_room(int bytes) { return recording.resize(bytes), recording.data(); }
EXPORT int game_ghost() { return game.ghost.load(std::exchange(recording, {})); }

EXPORT int game_theme_count() { return (int)THEMES.size(); }
EXPORT const char* game_theme_name(int i) { return THEMES[i].name; }

// Can be changed at any time, even in the middle of a run.
EXPORT void game_theme(int i) {
    game.theme = &THEMES[i];
    sceneRecolour();
}

EXPORT void game_tick(int input) {
    game.age++;
    game.run.step(game.track, game.tuning, (uint8_t)input);
    game.input = game.run.finished ? BRAKE : (uint8_t)input;
}

// Draws a moment between the last two ticks: 0 is the earlier, 1 the later.
// `seconds` is the time since the previous frame.
EXPORT void game_draw(double between, double seconds) {
    game.car = blend(game.run.prev, game.run.car, between);
    game.feel.update(seconds);
    game.ghost.update(std::fmax(game.age - 1 + between, 0), seconds);
    sceneDraw(seconds);
}

EXPORT int game_started() { return game.run.started; }
EXPORT int game_finished() { return game.run.finished; }
EXPORT int game_missed_gate() { return game.run.missedGate; }
EXPORT int game_ticks() { return game.run.ticks; }
EXPORT int game_time_ms() { return game.run.timeMs; }
EXPORT int game_gates_passed() { return (int)game.run.splits.size(); }
EXPORT int game_split_ms(int gate) { return game.run.splits[gate]; }
EXPORT double game_speed() { return speedOf(game.run.car); }
EXPORT int game_gear() { return game.feel.gear; }
EXPORT double game_revs() { return game.feel.revs(); }
EXPORT double game_skid() { return game.feel.skid; }
EXPORT int game_throttle() { return game.input & THROTTLE; }
EXPORT double game_nitro() { return game.run.nitroLeft(game.tuning); }     // 1 is full
EXPORT double game_turbo() { return boostOf(game.run.car, game.tuning); }     // from a drift or the start, 0 when there is none
EXPORT int game_turbo_level() { return turboLevel(game.feel.fired, game.tuning); }     // of the latest one: 1 yellow, 2 blue, 3 purple
EXPORT double game_launch() { return game.run.car.launch; }
EXPORT double game_countdown() { return (double)game.run.countdown / TICKS_PER_SECOND; }     // seconds until the start
EXPORT int game_boosting() { return game.run.car.boosting; }

EXPORT int game_tune_count() { return (int)TUNING_FIELDS.size(); }
EXPORT const char* game_tune_name(int i) { return TUNING_FIELDS[i].name; }
EXPORT double game_tune_min(int i) { return TUNING_FIELDS[i].min; }
EXPORT double game_tune_max(int i) { return TUNING_FIELDS[i].max; }
EXPORT double game_tuned(int i) { return game.tuning.*TUNING_FIELDS[i].field; }
EXPORT void game_tune(int i, double value) { game.tuning.*TUNING_FIELDS[i].field = value; }
