#include "sim.h"

#include <cmath>
#include <cstdio>
#include <cstring>

const std::vector<TuningField> TUNING_FIELDS = {
    {"topSpeed", &Tuning::topSpeed, 30, 90},
    {"accel", &Tuning::accel, 5, 40},
    {"accelFade", &Tuning::accelFade, 1, 8},
    {"brake", &Tuning::brake, 10, 80},
    {"coast", &Tuning::coast, 0, 20},
    {"steerAttack", &Tuning::steerAttack, 2, 30},
    {"steerRelease", &Tuning::steerRelease, 2, 40},
    {"steerCurve", &Tuning::steerCurve, 1, 3},
    {"turnRate", &Tuning::turnRate, 0.8, 4},
    {"cornering", &Tuning::cornering, 20, 120},
    {"grip", &Tuning::grip, 4, 60},
    {"driftSteer", &Tuning::driftSteer, 0, 0.95},
    {"driftTurn", &Tuning::driftTurn, 1, 2},
    {"driftGrip", &Tuning::driftGrip, 0.1, 1},
    {"driftKeep", &Tuning::driftKeep, 0, 1},
    {"driftPower", &Tuning::driftPower, 0, 1},
    {"turboAngle", &Tuning::turboAngle, 0.5, 6},
    {"turboMin", &Tuning::turboMin, 0, 0.9},
    {"turboPower", &Tuning::turboPower, 0, 150},
    {"turboTime", &Tuning::turboTime, 0.1, 2},
    {"turboSpeed", &Tuning::turboSpeed, 56, 110},
    {"nitroTime", &Tuning::nitroTime, 0, 10},
    {"nitroPower", &Tuning::nitroPower, 0, 60},
    {"nitroSpeed", &Tuning::nitroSpeed, 56, 110},
    {"nitroFade", &Tuning::nitroFade, 0, 4},
    {"offRoadSpeed", &Tuning::offRoadSpeed, 5, 40},
    {"offRoadDrag", &Tuning::offRoadDrag, 0, 6},
    {"offRoadGrip", &Tuning::offRoadGrip, 0.2, 1},
    {"offRoadEdge", &Tuning::offRoadEdge, 0.5, 10},
};

// ---------------------------------------------------------------- small maths

static Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.z + b.z}; }
static Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.z - b.z}; }
static Vec2 operator*(Vec2 a, double k) { return {a.x * k, a.z * k}; }
static double dot(Vec2 a, Vec2 b) { return a.x * b.x + a.z * b.z; }
static double length(Vec2 a) { return std::sqrt(dot(a, a)); }
static Vec2 rightOf(Vec2 dir) { return {-dir.z, dir.x}; }

static double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
static double lerp(double a, double b, double t) { return a + (b - a) * t; }

static double approach(double value, double target, double maxStep) {
    return value + clamp(target - value, -maxStep, maxStep);
}

// ---------------------------------------------------------------------- track

constexpr double SAMPLE_SPACING = 2.0;  // metres between centreline samples
constexpr double RUNOFF_BEFORE = 20.0;  // straight road added behind the start
constexpr double RUNOFF_AFTER = 90.0;   // and past the finish
constexpr size_t MAX_POINTS = 1000;

// Centripetal Catmull-Rom: a curve from b to c that passes through every point
// and does not overshoot when the points are unevenly spaced.
static Vec2 curve(Vec2 a, Vec2 b, Vec2 c, Vec2 d, double u) {
    const double tb = std::sqrt(length(b - a));
    const double tc = tb + std::sqrt(length(c - b));
    const double td = tc + std::sqrt(length(d - c));
    const double t = lerp(tb, tc, u);
    const auto mix = [t](Vec2 p, Vec2 q, double from, double to) {
        return p * ((to - t) / (to - from)) + q * ((t - from) / (to - from));
    };
    const Vec2 ab = mix(a, b, 0, tb), bc = mix(b, c, tb, tc), cd = mix(c, d, tc, td);
    return mix(mix(ab, bc, 0, tc), mix(bc, cd, tb, td), tb, tc);
}

const char* Track::load(const char* text) {
    *this = Track{};
    std::vector<Vec2> points;
    std::vector<size_t> checkpoints;    // indices into points
    double width = 0;

    while (*text) {
        char row[128];
        const size_t rowLength = std::strcspn(text, "\n");
        if (rowLength >= sizeof row) return "a line is too long";
        std::memcpy(row, text, rowLength);
        row[rowLength] = 0;
        text += rowLength + (text[rowLength] == '\n');

        double x, z;
        char mark[8] = "", extra[2] = "";
        if (row[0] == '#' || std::strspn(row, " \t\r") == std::strlen(row)) continue;
        if (std::sscanf(row, "width %lf %1s", &width, extra) == 1) continue;
        const int fields = std::sscanf(row, "%lf %lf %7s %1s", &x, &z, mark, extra);
        if (fields != 2 && !(fields == 3 && std::strcmp(mark, "cp") == 0))
            return "expected 'width W', 'X Z' or 'X Z cp'";
        if (!(std::fabs(x) < 1e5 && std::fabs(z) < 1e5)) return "a point is out of range";
        if (!points.empty() && length(Vec2{x, z} - points.back()) < 1) return "two points are too close";
        if (fields == 3) checkpoints.push_back(points.size());
        points.push_back({x, z});
    }
    if (!(width >= 6 && width <= 40)) return "width must be between 6 and 40";
    if (points.size() < 2) return "at least two points are needed";
    if (points.size() > MAX_POINTS) return "too many points";
    for (size_t i : checkpoints)
        if (i == 0 || i == points.size() - 1) return "the start and finish cannot be checkpoints";

    halfWidth = width / 2;
    const size_t last = points.size() - 1;
    const Vec2 before = points[0] * 2 - points[1], after = points[last] * 2 - points[last - 1];

    std::vector<size_t> sampleAt(points.size());    // where each point landed in `line`
    for (size_t i = 0; i < last; i++) {
        const Vec2 a = i ? points[i - 1] : before, b = points[i], c = points[i + 1];
        const Vec2 d = i + 2 <= last ? points[i + 2] : after;
        const int pieces = (int)std::ceil(length(c - b) / SAMPLE_SPACING);
        sampleAt[i] = line.size();
        for (int k = 0; k < pieces; k++) line.push_back(k ? curve(a, b, c, d, (double)k / pieces) : b);
    }
    sampleAt[last] = line.size();
    line.push_back(points[last]);

    const auto directionAt = [&](size_t i) {
        const Vec2 along = line[i + 1 < line.size() ? i + 1 : i] - line[i ? i - 1 : i];
        return along * (1 / length(along));
    };
    const double reach = halfWidth + KERB_WIDTH + GATE_MARGIN;
    checkpoints.push_back(last);
    for (size_t i : checkpoints) gates.push_back({points[i], directionAt(sampleAt[i]), reach});
    start = points[0];
    startDir = directionAt(0);
    for (size_t i = 1; i < line.size(); i++) longestPiece = std::fmax(longestPiece, length(line[i] - line[i - 1]));

    line.insert(line.begin(), start - startDir * RUNOFF_BEFORE);
    line.push_back(points[last] + gates.back().dir * RUNOFF_AFTER);
    return nullptr;
}

static double distanceToSegment(Vec2 p, Vec2 a, Vec2 b) {
    const Vec2 ab = b - a;
    const double t = clamp(dot(p - a, ab) / dot(ab, ab), 0, 1);
    return length(p - (a + ab * t));
}

// On the road only nearby segments are checked. Off it everything is, since the
// car may be rejoining somewhere else.
double distanceFromCentre(const Track& track, Vec2 p, int& nearest) {
    const int segments = (int)track.line.size() - 1;
    double best = INFINITY;
    const auto check = [&](int i) {
        const double d = distanceToSegment(p, track.line[i], track.line[i + 1]);
        if (d < best) best = d, nearest = i;
        return d;
    };
    const int from = nearest < 4 ? 0 : nearest - 4, to = nearest + 5;
    for (int i = from; i < to && i < segments; i++) check(i);
    if (best <= track.halfWidth + KERB_WIDTH) return best;

    // Road that is 100 m further off than the best so far needs at least 100 m of
    // its own length to get closer, so the search can leap over that much of it.
    for (int i = 0; i < segments - 1;) {
        const int leap = (int)((check(i) - best) / track.longestPiece);
        i += leap > 1 ? leap : 1;
    }
    check(segments - 1);    // the run-off is one long piece, so it always gets a look
    return best;
}

// ------------------------------------------------------------------------ car

constexpr double FULL_STEER_SPEED = 7;  // m/s below which turning fades to nothing
constexpr double DRIFT_MIN_SPEED = 10;  // m/s
constexpr double DRIFT_JUDGE = 0.15;    // seconds over which a turn is judged
constexpr double DRIFT_HOLD = 0.7;      // share of driftSteer that keeps a drift going
constexpr double DRIFT_IN = 10, DRIFT_OUT = 5;  // per second
constexpr double REVERSE_ACCEL = 12, REVERSE_SPEED = 8;

double Car::turboSaved(const Tuning& t) const {
    return clamp((charge - t.turboMin) / (1 - t.turboMin), 0, 1);
}

static void endDrift(Car& car, const Tuning& t) {
    car.turbo = std::fmax(car.turbo, car.turboSaved(t));
    car.charge = car.back = 0;
}

static void moveCar(Car& car, const Tuning& t, uint8_t input, bool canReverse) {
    const int turn = ((input & RIGHT) ? 1 : 0) - ((input & LEFT) ? 1 : 0);
    const bool brake = input & BRAKE, throttle = (input & THROTTLE) && !brake;

    // Steering is quick to build and quicker to let go, so a tap is a nudge.
    const bool releasing = turn == 0 || turn * car.steer < 0;
    car.steer = approach(car.steer, turn, (releasing ? t.steerRelease : t.steerAttack) * DT);

    double speed = length(car.vel);
    Vec2 dir = {std::cos(car.heading), std::sin(car.heading)};
    double forward = dot(car.vel, dir);

    // Full lock always means the same radius at the same speed.
    const double lock = car.steer * std::pow(std::fabs(car.steer), t.steerCurve - 1);

    // The tyres only ever let go when asked to, and only in a turn that is steep
    // enough: the drift key does nothing on a straight, and a drift that straightens
    // out or swings the other way is over.
    car.turning += (lock - car.turning) * (1 - std::exp(-DT / DRIFT_JUDGE));
    const bool drifting = (input & DRIFT) && forward > DRIFT_MIN_SPEED &&
                          std::fabs(car.turning) > t.driftSteer * (car.side ? DRIFT_HOLD : 1);
    const int side = drifting ? (car.turning > 0 ? 1 : -1) : 0;
    if (side != car.side) endDrift(car, t);
    car.side = side;
    car.drift = approach(car.drift, drifting, (drifting ? DRIFT_IN : DRIFT_OUT) * DT);
    const double surface = lerp(1, t.offRoadGrip, car.offRoad);
    const double turnRate = std::fmin(t.turnRate, t.cornering / std::fmax(speed, 1)) *
                            surface * lerp(1, t.driftTurn, car.drift) *
                            clamp(forward / FULL_STEER_SPEED, -1, 1);
    const double turned = lock * turnRate * DT;
    car.heading += turned;

    // The further round a drift goes, the more mini turbo it saves up: a tight one
    // gets there fast, a shallow one in time. Turning back a little costs nothing,
    // but going over the same ground again earns nothing either.
    if (drifting) {
        car.back += turned * side;
        if (car.back > 0) {
            car.charge = std::fmin(car.charge + car.back / t.turboAngle * (1 - car.offRoad), 1);
            car.back = 0;
        }
    }

    // Tyres kill sideways motion and leave forward motion alone. This is what
    // bends the car's path round to where it points.
    dir = {std::cos(car.heading), std::sin(car.heading)};
    forward = dot(car.vel, dir);
    const double skid = dot(car.vel, rightOf(dir));
    const double sideways = skid * std::exp(-t.grip * surface * lerp(1, t.driftGrip, car.drift) * DT);
    // That costs speed in every corner. A drift hands most of it back.
    if (forward > 0) forward = std::sqrt(forward * forward + t.driftKeep * car.drift * (skid * skid - sideways * sideways));

    // Every kind of push fades out as the car nears the speed it can take it to.
    const auto push = [&](double power, double limit) {
        const double strain = clamp(forward / lerp(limit, t.offRoadSpeed, car.offRoad), 0, 1);
        forward += power * (1 - std::pow(strain, t.accelFade)) * DT;
    };
    if (throttle) push(t.accel * lerp(1, t.driftPower, car.drift), t.topSpeed);
    else if (brake && forward < 0.5 && canReverse) forward = std::fmax(forward - REVERSE_ACCEL * DT, -REVERSE_SPEED);
    // The mini turbo kicks in at once and dies away. It pushes harder the faster the
    // car already goes. Otherwise wiggling off the start line would pay.
    const double pace = clamp(forward / t.topSpeed, 0, 1);
    if (!brake) push(t.turboPower * car.turbo * pace, t.turboSpeed);
    car.turbo = car.turbo < 0.02 ? 0 : car.turbo * std::exp(-DT / t.turboTime);
    // Nitrous works with or without the throttle, until it has run out. It grows with
    // speed too, or the start would always be the best place to spend it.
    car.boosting = (input & NITRO) && !brake && car.nitroTicks < t.nitroTime * TICKS_PER_SECOND;
    if (car.boosting) push(t.nitroPower * pace, t.nitroSpeed), car.nitroTicks++;
    car.vel = dir * forward + rightOf(dir) * sideways;

    // Everything that slows the car acts against its motion, whichever way it
    // points, so braking never changes the direction of travel by itself.
    speed = length(car.vel);
    double loss = car.offRoad * t.offRoadDrag * std::fmax(0, speed - t.offRoadSpeed);
    if (!car.boosting) loss += t.nitroFade * std::fmax(0, speed - t.topSpeed);
    if (brake && (forward >= 0.5 || !canReverse)) loss += t.brake;
    else if (!brake && !throttle) loss += t.coast;
    if (speed > 0) car.vel = car.vel * (std::fmax(0, speed - loss * DT) / speed);

    car.pos = car.pos + car.vel * DT;
}

// ------------------------------------------------------------------------ run

void Run::reset(const Track& track) {
    *this = Run{};
    car.pos = track.start;
    car.heading = std::atan2(track.startDir.z, track.startDir.x);
    prev = car;
}

double Run::nitroLeft(const Tuning& tuning) const {
    const double supply = tuning.nitroTime * TICKS_PER_SECOND;
    return supply > 0 ? clamp(1 - car.nitroTicks / supply, 0, 1) : 0;
}

// If the move from a to b crosses the gate forwards, returns how far along the
// move that happened (0 to 1). Otherwise returns -1.
static double crossing(const Gate& gate, Vec2 a, Vec2 b) {
    const double before = dot(a - gate.centre, gate.dir), after = dot(b - gate.centre, gate.dir);
    if (!(before < 0 && after >= 0)) return -1;
    const double t = before / (before - after);
    const Vec2 at = a + (b - a) * t;
    return std::fabs(dot(at - gate.centre, rightOf(gate.dir))) <= gate.halfWidth ? t : -1;
}

void Run::step(const Track& track, const Tuning& tuning, uint8_t input) {
    prev = car;
    if (!started) {
        if (!(input & THROTTLE)) return;
        started = true;
    }
    if (finished) input = BRAKE;    // roll to a stop past the line
    else ticks++;

    moveCar(car, tuning, input, !finished);
    const double outside = distanceFromCentre(track, car.pos, nearest) - track.halfWidth - KERB_WIDTH;
    car.offRoad = clamp(outside / tuning.offRoadEdge, 0, 1);
    if (finished) return;

    const size_t next = splits.size();
    const double at = crossing(track.gates[next], prev.pos, car.pos);
    if (at >= 0) {
        // Placing the crossing inside the tick gives millisecond times rather
        // than steps of a whole tick.
        const int ms = (int)((ticks - 1 + at) * 1000 / TICKS_PER_SECOND);
        splits.push_back(ms);
        missedGate = false;
        if (splits.size() == track.gates.size()) finished = true, timeMs = ms;
        return;
    }
    for (size_t i = next + 1; i < track.gates.size(); i++)
        if (crossing(track.gates[i], prev.pos, car.pos) >= 0) missedGate = true;
}
