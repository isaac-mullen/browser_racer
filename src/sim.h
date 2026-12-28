// The whole game world in plain C++: car, track, checkpoints and timing.
//
// Nothing here reads a clock, a random number or the screen. The same track and
// the same inputs always give the same result, which is what lets the server
// re-run a player's inputs and trust the time it gets.
#pragma once

#include <cstdint>
#include <vector>

constexpr int TICKS_PER_SECOND = 120;
constexpr double DT = 1.0 / TICKS_PER_SECOND;

// One byte of input per tick, any combination of these.
enum Input : uint8_t { LEFT = 1, RIGHT = 2, THROTTLE = 4, BRAKE = 8, DRIFT = 16, NITRO = 32 };

// The ground is flat: x and z in metres, y is up and only used for drawing.
struct Vec2 {
    double x = 0, z = 0;
};

// Every number that shapes the handling. Metres, seconds and radians.
struct Tuning {
    double topSpeed = 56;       // m/s on the road (56 is about 200 km/h)
    double accel = 21;          // m/s2 from standstill
    double accelFade = 3;       // how late that fades as speed rises: higher pulls for longer
    double brake = 40;          // m/s2
    double coast = 5;           // m/s2 lost with no pedal pressed

    double steerAttack = 8;     // how fast steering builds: 8 reaches full lock in 1/8 s
    double steerRelease = 14;   // how fast it lets go
    double steerCurve = 1.5;    // above 1, taps stay gentle while a held key still turns hard
    double turnRate = 2.2;      // rad/s at full lock, the limit at low speed
    double cornering = 60;      // m/s2 of sideways pull, the limit at high speed
    double grip = 28;           // how fast sideways motion dies away, per second

    double driftSteer = 0.5;    // share of full lock a turn has to keep up to count as a drift
    double driftTurn = 1.3;     // turn rate multiplier while drifting
    double driftGrip = 0.35;    // grip multiplier while drifting
    double driftKeep = 0.8;     // share of the speed lost by turning that a drift gives back
    double driftPower = 0.7;    // engine multiplier while drifting

    double turboAngle = 1.6;    // how far round the car turns in a drift to fill the mini turbo
    double turboMin = 0.3;      // share of that a drift takes before it earns anything
    double turboPower = 50;     // m/s2 a full one adds at topSpeed when the drift ends, and less below that
    double turboTime = 0.5;     // seconds in which most of that dies away
    double turboSpeed = 64;     // m/s it can push the car to: much more, and weaving would pay

    double nitroTime = 2.5;     // seconds of nitrous in a run, which never fills up again
    double nitroPower = 30;     // m/s2 it adds at topSpeed, and less below that
    double nitroSpeed = 75;     // m/s it can push the car to (75 is 270 km/h)
    double nitroFade = 0.6;     // how fast speed above topSpeed dies away afterwards, per second

    // Kind to mistakes. A perfect line over the sidewalk gains up to half a second a lap
    // with these: look for shortcuts again before making it any softer.
    double offRoadSpeed = 30;   // m/s the car is dragged down to beside the road
    double offRoadDrag = 0.45;  // how fast that happens, per second
    double offRoadGrip = 0.85;  // grip and turning multiplier there
    double offRoadEdge = 4;     // metres from the kerb until all of that is felt
};

// Describes each Tuning field, for the live sliders.
struct TuningField {
    const char* name;
    double Tuning::* field;
    double min, max;
};
extern const std::vector<TuningField> TUNING_FIELDS;

// A line across the road that must be crossed forwards.
struct Gate {
    Vec2 centre, dir;
    double halfWidth;
};

struct Track {
    double halfWidth = 0;       // of the road, not counting kerbs
    std::vector<Vec2> line;     // centreline including run-off at both ends
    double longestPiece = 0;    // of that line, not counting the run-off
    std::vector<Gate> gates;    // checkpoints in order, the finish last
    Vec2 start, startDir;

    // Reads the text format described in the README. Returns null if the track
    // is good, otherwise what is wrong with it.
    const char* load(const char* text);
};

constexpr double KERB_WIDTH = 0.8;      // drivable, outside the road edge
constexpr double GATE_MARGIN = 2.0;     // how far a gate reaches past the kerbs

// Distance from p to the centreline. `nearest` is the segment to look around
// first, and is updated to the one found.
double distanceFromCentre(const Track& track, Vec2 p, int& nearest);

struct Car {
    Vec2 pos, vel;
    double heading = 0;     // radians, growing to the right
    double steer = 0;       // -1 full left to 1 full right
    double turning = 0;     // steer over the last moment, which tells a turn from a tap
    int side = 0;           // which way it drifts: -1 left, 1 right, 0 not at all
    double drift = 0;       // 0 gripping to 1 drifting, eased in and out
    double offRoad = 0;     // 0 on the road to 1 well off it
    double charge = 0;      // how far round this drift has gone: 1 fills the mini turbo
    double back = 0;        // radians it has turned back since, below 0
    double turbo = 0;       // mini turbo pushing right now: 1 at most, dying away to 0
    int nitroTicks = 0;     // how long nitrous has been used for so far
    bool boosting = false;  // on nitrous right now

    double turboSaved(const Tuning& tuning) const;  // what letting go of the drift now would give, 0 to 1
};

// One attempt at a track.
struct Run {
    Car car, prev;              // now and one tick ago, for smooth drawing
    bool started = false;       // the clock starts on the first throttle press
    bool finished = false;
    bool missedGate = false;    // drove through a later gate than the next one
    int ticks = 0;              // since the clock started
    int timeMs = 0;             // final time, once finished
    std::vector<int> splits;    // time at each gate passed so far

    void reset(const Track& track);
    void step(const Track& track, const Tuning& tuning, uint8_t input);
    double nitroLeft(const Tuning& tuning) const;   // share of the supply, 1 to 0

private:
    int nearest = 0;            // centreline segment last driven on, a search hint
};
