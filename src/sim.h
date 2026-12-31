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

// The car drives as if everything were flat: x and z in metres. How high the road
// is there only matters for drawing, and for which of two crossing roads it is on.
struct Vec2 {
    double x = 0, z = 0;
};

// Every number that shapes the handling. Metres, seconds and radians.
struct Tuning {
    double topSpeed = 63;       // m/s on the road (63 is 227 km/h)
    double accel = 20;          // m/s2 from standstill
    double accelFade = 3.43;    // how late that fades as speed rises: higher pulls for longer
    double brake = 40;          // m/s2
    double coast = 25;          // m/s2 lost with no pedal pressed: enough to never need the brake

    double steerAttack = 8;     // how fast steering builds: 8 reaches full lock in 1/8 s
    double steerRelease = 14;   // how fast it lets go
    double steerCurve = 1.5;    // above 1, taps stay gentle while a held key still turns hard
    double turnRate = 2.2;      // rad/s at full lock, the limit at low speed
    double cornering = 60;      // m/s2 of sideways pull, the limit at high speed
    double grip = 28;           // how fast sideways motion dies away, per second

    double driftSteer = 0.5;    // share of full lock that a turn needs to become a drift
    double driftTurn = 1.3;     // turn rate multiplier while drifting
    double driftGrip = 0.287;   // grip multiplier while drifting
    double driftKeep = 0.8;     // share of the speed lost by turning that a drift gives back
    double driftPower = 0.7;    // engine multiplier while drifting
    double driftCounter = 0.55; // how fast the wheel comes out of the turn in a drift: 1 is as fast as without
    double driftCross = 0.4;    // and how fast it then goes over to the other side
    double driftBack = 0.4;     // radians the car can be steered back before the drift is over
    double driftHold = 0.8;     // seconds a drift goes on without getting any further round
    double driftSlide = 0.9;    // metres the car slides over the other way as a drift begins
    double driftSlideTime = 0.16;   // seconds that takes

    double turboAngle = 3.2;    // how far round the car turns in a drift to fill the mini turbo
    double turboMin = 0.18;     // share of that a drift takes before it earns anything
    double turboCurve = 0.59;   // below 1, a turbo grows faster at first and slower towards the end
    double turboBlue = 0.44;    // how full one has to be to count as blue
    double turboPurple = 0.9;   // and as purple, which takes most of a hairpin
    double turboPower = 90;     // m/s2 a full one adds at topSpeed when the drift ends, and less below that
    double turboTime = 0.7;     // seconds in which most of that dies away
    double turboSpeed = 80;     // m/s it can push the car to: much more, and weaving would pay
    double startPower = 120;    // m/s2 that a perfect start adds at once, and it dies away like a turbo

    double nitroTime = 3.75;    // seconds that a full tank of nitrous lasts
    double nitroPower = 34.2;   // m/s2 it adds at topSpeed, and less below that
    double nitroSpeed = 89.1;   // m/s it can push the car to (89.1 is 321 km/h)
    double nitroFade = 0.556;   // how fast speed above topSpeed dies away afterwards, per second
    double nitroWait = 2;       // seconds after letting go of it until the tank fills up again
    double nitroFill = 0.2;     // share of a full tank that comes back per second then
    double nitroBlue = 0.4;     // share of what is missing that a blue mini turbo gives back at once
    double nitroPurple = 0.7;   // and a purple one

    // Kind to mistakes. A perfect line over the sidewalk gains up to half a second a lap
    // with these: look for shortcuts again before making it any softer.
    double offRoadSpeed = 30;   // m/s the car is dragged down to beside the road
    double offRoadDrag = 0.45;  // how fast that happens, per second
    double offRoadGrip = 0.85;  // grip and turning multiplier there
    double offRoadEdge = 4;     // metres from the kerb until all of that is felt
    double dirt = 0.22;         // share of that which is felt on a dirt road
};

// Describes each Tuning field, for the live sliders.
struct TuningField {
    const char* name;
    double Tuning::* field;
    double min, max;
};
extern const std::vector<TuningField> TUNING_FIELDS;

// Mini turbos come in three colours, and each is worth more than the one before.
enum TurboLevel { NO_TURBO, YELLOW_TURBO, BLUE_TURBO, PURPLE_TURBO };
TurboLevel turboLevel(double saved, const Tuning& tuning);

// A line across the road that must be crossed forwards.
struct Gate {
    Vec2 centre, dir;
    double halfWidth;
    int segment;            // of the centreline, where it stands
};

// Where a spot is in the world: how high, which way the road runs there and how
// steeply it climbs.
struct Place {
    double x, y, z;
    Vec2 dir;
    double pitch = 0;
};

// What lies along a stretch of road. The car feels nothing of it.
enum class Scenery : uint8_t { CITY, FOREST, PLAZA, MOUNTAIN, WOODS, RUINS };

// A train line, a river or the shore of the sea, from point to point. The height is
// that of the rails or of the water. The sea is to the right of its shore.
struct Path {
    struct Point {
        Vec2 pos;
        double height;
    };
    enum Kind { TRAIN, RIVER, SEA } kind;
    std::vector<Point> points;
};

// A road without a break in it: the main road, or a branch that leaves it and joins it
// again further on.
struct Way {
    int first, last;            // its points in the line
    int from, to;               // the points of the main road where a branch begins and ends
    double narrower;            // than the main road, on each side
    bool dirt;                  // loose ground, which is slower
};

struct Track {
    double halfWidth = 0;       // of the main road, not counting kerbs
    std::vector<Vec2> line;     // centreline of the main road including run-off at both ends, then those of the branches
    std::vector<double> height; // of the road at each of those points
    std::vector<bool> bridge;   // whether it stands on pillars there. Elsewhere the ground rises with it
    std::vector<bool> tunnel;
    std::vector<Scenery> scenery;
    std::vector<double> rail[2];    // how far to the left and to the right a guard rail or a wall stands, or 0
    std::vector<Way> ways;      // the main road first
    std::vector<uint8_t> way;   // which of them each point belongs to
    double longestPiece = 0;    // of the line, not counting the run-off
    std::vector<Gate> gates;    // checkpoints in order, the finish last
    Vec2 start, startDir;
    std::vector<Path> paths;
    bool snow = false;          // lies everywhere but on the road and goes on falling. Only for show too

    // Reads the text format described in the README. Returns null if the track
    // is good, otherwise what is wrong with it.
    const char* load(const char* text);

    const Way& wayOf(int point) const { return ways[way[point]]; }
    // The point that comes after this one, where a branch leads back to the main road.
    int next(int point) const;
    // Bridges and tunnels have rails on both sides. They can only be driven onto and off
    // again at the ends, which is what keeps crossing roads apart.
    bool railed(int segment, int side) const { return rail[side][segment] > 0 && rail[side][segment + 1] > 0; }
    bool railed(int segment) const { return railed(segment, 0) && railed(segment, 1); }
    // How far p is to the right of the centreline there.
    double beside(Vec2 p, int segment) const;
    // Where p is, for a car on that segment.
    Place place(Vec2 p, int segment) const;
};

constexpr double KERB_WIDTH = 0.8;      // drivable, outside the road edge
constexpr double GATE_MARGIN = 6.0;     // how far past the kerbs the posts of a gate stand
constexpr double GATE_SLACK = 4.0;      // and how far past those it still counts
constexpr double RAIL_GAP = 0.7;        // between the kerb and a rail

// Distance from p to the middle of the nearest road, whichever that is and however high.
// A narrower road counts as that much further away, so that the edge is as far from every one.
// `nearest` gets the segment that is.
double distanceToRoad(const Track& track, Vec2 p, int* nearest = nullptr);

struct Car {
    Vec2 pos, vel;
    double heading = 0;     // radians, growing to the right
    double steer = 0;       // -1 full left to 1 full right
    double turning = 0;     // steer over the last moment, which tells a turn from a tap
    int side = 0;           // which way it drifts: -1 left, 1 right, 0 not at all
    double drift = 0;       // 0 gripping to 1 drifting, eased in and out
    int driftKey = 0;       // for how many ticks the drift key has been down
    int slideFor = 0;       // which way the drift goes that it has slid over for: -1, 1 or 0
    double slide = 0;       // how far along that slide is: 1 is done
    Vec2 slid;              // where all of its slides together have moved it
    double offRoad = 0;     // 0 on the road to 1 well off it
    double charge = 0;      // how far round this drift has gone: 1 fills the mini turbo
    double back = 0;        // radians it has turned back since, below 0
    double idle = 0;        // how long it has hardly got any further round: at 1 the drift is over
    double turbo = 0;       // mini turbo pushing right now: 1 at most, dying away to 0
    double launch = 0;      // the same for the boost of a well-timed start
    double nitroUsed = 0;   // how much is missing from the nitrous tank, in ticks of burning it
    int nitroRest = 0;      // for how many ticks the nitrous key has been up
    bool boosting = false;  // on nitrous right now

    double turboSaved(const Tuning& tuning) const;  // what letting go of the drift now would give, 0 to 1
};

// Three, two, one, go. Until then the car stands still, but whoever steps on the gas
// at the right moment and stays on it gets a boost.
constexpr int COUNTDOWN = 3 * TICKS_PER_SECOND;
constexpr double START_BEST = 1.8;      // seconds before the start
constexpr double START_SHARP = 0.12;    // up to this far off still counts as perfect
constexpr double START_LOOSE = 0.45;    // and beyond this it earns nothing

// One attempt at a track.
struct Run {
    Car car, prev;              // now and one tick ago, for smooth drawing
    int countdown = COUNTDOWN;  // ticks left of it
    int revving = 0;            // ticks for which the throttle has been down in it, without a break
    bool started = false;       // the clock starts when it is over
    bool finished = false;
    bool missedGate = false;    // is on the road beyond the next gate
    int ticks = 0;              // on the clock
    int timeMs = 0;             // final time, once finished
    std::vector<int> splits;    // time at each gate passed so far

    void reset(const Track& track);
    void step(const Track& track, const Tuning& tuning, uint8_t input);
    double nitroLeft(const Tuning& tuning) const;   // in the tank: 1 is full
    double startBoost() const;  // what staying on the gas from now on earns, 0 to 1
    int nearest = 0;            // the centreline segment it is on, or was last
};
