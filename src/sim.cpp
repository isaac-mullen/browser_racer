#include "sim.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

const std::vector<TuningField> TUNING_FIELDS = {
    {"topSpeed", &Tuning::topSpeed, 30, 90},
    {"accel", &Tuning::accel, 5, 40},
    {"accelFade", &Tuning::accelFade, 1, 8},
    {"brake", &Tuning::brake, 10, 80},
    {"coast", &Tuning::coast, 0, 60},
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
    {"driftCounter", &Tuning::driftCounter, 0.2, 1},
    {"driftCross", &Tuning::driftCross, 0.1, 1},
    {"driftBack", &Tuning::driftBack, 0, 1.5},
    {"driftHold", &Tuning::driftHold, 0.1, 3},
    {"driftSlide", &Tuning::driftSlide, 0, 3},
    {"driftSlideTime", &Tuning::driftSlideTime, 0.05, 0.6},
    {"turboAngle", &Tuning::turboAngle, 0.5, 6},
    {"turboMin", &Tuning::turboMin, 0, 0.9},
    {"turboCurve", &Tuning::turboCurve, 0.4, 1.6},
    {"turboBlue", &Tuning::turboBlue, 0, 1},
    {"turboPurple", &Tuning::turboPurple, 0, 1},
    {"turboPower", &Tuning::turboPower, 0, 150},
    {"turboTime", &Tuning::turboTime, 0.1, 2},
    {"turboSpeed", &Tuning::turboSpeed, 63, 120},
    {"startPower", &Tuning::startPower, 0, 200},
    {"nitroTime", &Tuning::nitroTime, 0, 10},
    {"nitroPower", &Tuning::nitroPower, 0, 60},
    {"nitroSpeed", &Tuning::nitroSpeed, 63, 120},
    {"nitroFade", &Tuning::nitroFade, 0, 4},
    {"nitroWait", &Tuning::nitroWait, 0, 10},
    {"nitroFill", &Tuning::nitroFill, 0, 1},
    {"nitroBlue", &Tuning::nitroBlue, 0, 1},
    {"nitroPurple", &Tuning::nitroPurple, 0, 1},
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
constexpr double RAIL_LEAD = 30;        // the rails begin this many metres early
constexpr double RAIL_OPEN = 6;         // and that much further apart, like a funnel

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

// A point of the road in a track file.
struct Point {
    Vec2 pos;
    double height = 0;
    bool bridge = false, checkpoint = false;
    Scenery scenery = Scenery::CITY;
    double slope = 0;       // how fast the height changes here
};

// Lays the road from one point to the next, up to but not including the second.
static void layRoad(Track& track, const std::vector<Point>& points, size_t i) {
    const Point &from = points[i], &to = points[i + 1];
    const Vec2 a = i ? points[i - 1].pos : from.pos * 2 - to.pos;
    const Vec2 d = i + 2 < points.size() ? points[i + 2].pos : to.pos * 2 - from.pos;
    const double gap = length(to.pos - from.pos);
    const int pieces = (int)std::ceil(gap / SAMPLE_SPACING);
    for (int k = 0; k < pieces; k++) {
        const double t = (double)k / pieces, u = 1 - t;
        track.line.push_back(k ? curve(a, from.pos, to.pos, d, t) : from.pos);
        track.height.push_back(from.height * u * u * (1 + 2 * t) + to.height * t * t * (3 - 2 * t) +
                               gap * t * u * (from.slope * u - to.slope * t));
        track.bridge.push_back(from.bridge && (to.bridge || !k));
        track.scenery.push_back(from.scenery);
    }
}

const char* Track::load(const char* text) {
    *this = Track{};
    std::vector<Point> points;
    double width = 0;
    Scenery area = Scenery::CITY;
    bool samePath = false;      // whether the line before was a point of the last path

    while (*text) {
        char row[128];
        const size_t rowLength = std::strcspn(text, "\n");
        if (rowLength >= sizeof row) return "a line is too long";
        std::memcpy(row, text, rowLength);
        row[rowLength] = 0;
        text += rowLength + (text[rowLength] == '\n');

        char extra[2] = "";
        if (row[0] == '#' || std::strspn(row, " \t\r") == std::strlen(row)) { samePath = false; continue; }
        if (std::sscanf(row, "width %lf %1s", &width, extra) == 1) continue;

        char word[8] = "";
        double x, z, height;
        if (std::sscanf(row, "scenery %7s %1s", word, extra) == 1) {
            if (!std::strcmp(word, "city")) area = Scenery::CITY;
            else if (!std::strcmp(word, "forest")) area = Scenery::FOREST;
            else if (!std::strcmp(word, "plaza")) area = Scenery::PLAZA;
            else return "scenery must be city, forest or plaza";
            samePath = false;
            continue;
        }
        const bool train = std::sscanf(row, "train %lf %lf %lf %1s", &x, &z, &height, extra) == 3;
        if (train || std::sscanf(row, "river %lf %lf %lf %1s", &x, &z, &height, extra) == 3) {
            if (!(std::fabs(x) < 1e5 && std::fabs(z) < 1e5 && std::fabs(height) < 200)) return "a point is out of range";
            const Path::Kind kind = train ? Path::TRAIN : Path::RIVER;
            if (!samePath || paths.back().kind != kind) paths.push_back({kind, {}});
            else if (length(Vec2{x, z} - paths.back().points.back().pos) < 1) return "two points are too close";
            paths.back().points.push_back({{x, z}, height});
            if (paths.back().points.size() > MAX_POINTS) return "too many points";
            samePath = true;
            continue;
        }
        samePath = false;

        Point point;
        point.scenery = area;
        int read = 0;
        if (std::sscanf(row, "%lf %lf%n", &point.pos.x, &point.pos.z, &read) != 2)
            return "expected 'width W', 'X Z', 'X Z HEIGHT', 'scenery NAME', 'train X Z HEIGHT' or 'river X Z HEIGHT'";
        const char* rest = row + read;
        if (std::sscanf(rest, "%lf%n", &point.height, &read) == 1) rest += read;
        while (std::sscanf(rest, "%7s%n", word, &read) == 1) {
            if (!std::strcmp(word, "bridge") && !point.bridge) point.bridge = true;
            else if (!std::strcmp(word, "cp") && !point.checkpoint) point.checkpoint = true;
            else return "expected nothing but 'bridge' and 'cp' after a point";
            rest += read;
        }
        if (!(std::fabs(point.pos.x) < 1e5 && std::fabs(point.pos.z) < 1e5 && std::fabs(point.height) < 200)) return "a point is out of range";
        if (!points.empty() && length(point.pos - points.back().pos) < 1) return "two points are too close";
        points.push_back(point);
    }
    if (!(width >= 6 && width <= 40)) return "width must be between 6 and 40";
    if (points.size() < 2) return "at least two points are needed";
    if (points.size() > MAX_POINTS) return "too many points";
    if (points.front().checkpoint || points.back().checkpoint) return "the start and finish cannot be checkpoints";
    if (points.front().bridge || points.back().bridge) return "the start and finish cannot be on a bridge";
    for (const Path& path : paths) if (path.points.size() < 2) return "a train line or river needs at least two points";
    halfWidth = width / 2;
    const double railed = halfWidth + KERB_WIDTH + RAIL_GAP;

    // Heights rise and fall smoothly in between, without ever overshooting a point.
    for (size_t i = 1; i + 1 < points.size(); i++) {
        const double in = (points[i].height - points[i - 1].height) / length(points[i].pos - points[i - 1].pos);
        const double out = (points[i + 1].height - points[i].height) / length(points[i + 1].pos - points[i].pos);
        points[i].slope = in * out > 0 ? 2 * in * out / (in + out) : 0;
    }

    const auto addPoint = [&](const Point& point, Vec2 pos) {
        line.push_back(pos), height.push_back(point.height), bridge.push_back(false), this->scenery.push_back(point.scenery);
    };
    addPoint(points[0], {});    // the run-off, once its direction is known
    for (size_t i = 0; i < points.size(); i++) {
        if (points[i].checkpoint || i + 1 == points.size()) gates.push_back({points[i].pos, {}, 0, (int)line.size()});
        if (i + 1 < points.size()) layRoad(*this, points, i);
    }
    addPoint(points.back(), points.back().pos);

    const auto directionAt = [&](size_t i) {
        const Vec2 along = line[i + 1 < line.size() ? i + 1 : i] - line[i > 1 ? i - 1 : i];
        return along * (1 / length(along));
    };
    start = points[0].pos;
    startDir = directionAt(1);
    const Vec2 endDir = directionAt(line.size() - 1);
    line[0] = start - startDir * RUNOFF_BEFORE;
    for (size_t i = 2; i < line.size(); i++) longestPiece = std::fmax(longestPiece, length(line[i] - line[i - 1]));

    // Rails along every bridge, and a little before it.
    const int count = (int)line.size();
    rail.assign(count + 1, 0);
    for (int i = 0; i < count; i++) {
        if (!bridge[i]) continue;
        const int first = i;
        while (bridge[i + 1]) i++;
        for (int k = std::max(first - 1, 1); k <= i + 1; k++) rail[k] = railed;
        double before = 0;
        for (int k = first - 1; k > 1 && before < RAIL_LEAD; k--) {
            before += length(line[k] - line[k - 1]);
            const double open = railed + RAIL_OPEN * before / RAIL_LEAD;
            rail[k - 1] = rail[k - 1] > 0 ? std::fmin(rail[k - 1], open) : open;
        }
        bool counted = false;
        for (const Gate& gate : gates) counted |= gate.segment >= first && gate.segment <= i;
        if (!counted) return "every bridge needs a checkpoint";
    }

    for (Gate& gate : gates) {
        gate.dir = directionAt(gate.segment);
        gate.halfWidth = rail[gate.segment] > 0 ? rail[gate.segment] : halfWidth + KERB_WIDTH + GATE_MARGIN;
    }
    addPoint(points.back(), points.back().pos + endDir * RUNOFF_AFTER);
    return nullptr;
}

double Track::beside(Vec2 p, int segment) const {
    const Vec2 a = line[segment], ab = line[segment + 1] - a;
    return dot(p - a, rightOf(ab)) / length(ab);
}

Place Track::place(Vec2 p, int segment) const {
    const Vec2 a = line[segment], ab = line[segment + 1] - a;
    const double long_ = length(ab), t = clamp(dot(p - a, ab) / (long_ * long_), 0, 1);
    const Vec2 dir = ab * (1 / long_);
    const auto slopeAt = [&](int i) {
        return i > 1 && i + 2 < (int)line.size() ? (height[i + 1] - height[i - 1]) / length(line[i + 1] - line[i - 1]) : 0;
    };
    return {p.x, lerp(height[segment], height[segment + 1], t), p.z, dir, std::atan(lerp(slopeAt(segment), slopeAt(segment + 1), t))};
}

static double distanceToSegment(Vec2 p, Vec2 a, Vec2 b) {
    const Vec2 ab = b - a;
    const double t = clamp(dot(p - a, ab) / dot(ab, ab), 0, 1);
    return length(p - (a + ab * t));
}

double distanceToRoad(const Track& track, Vec2 p) {
    double best = INFINITY;
    for (size_t i = 0; i + 1 < track.line.size(); i++) best = std::fmin(best, distanceToSegment(p, track.line[i], track.line[i + 1]));
    return best;
}

// ----------------------------------------------------------------------- road

constexpr int LOOK = 5;                 // segments looked at each way from the last
constexpr double RAIL_CATCH = 8;        // metres a car may miss the rails by and still be led in
constexpr double RAIL_PUSH = 30;        // m/s at which it then is
constexpr double RAIL_RUB = 0.5;        // speed lost along a rail for each m/s into it
constexpr double RAIL_TURN = 3;         // rad/s at which a rail turns the nose along it
constexpr double CAR_SIDE = 0.95;       // metres from the middle of the car to its side

// Finds the segment that a car is on now, and returns how far it is from the
// centreline. On the road, and between rails always, only segments close to the last
// one count. Elsewhere any might, since the car may be rejoining somewhere else.
static double findRoad(const Track& track, Vec2 p, int& segment) {
    const int segments = (int)track.line.size() - 1, last = segment;
    const bool railed = track.railed(last);
    const int from = std::max(last - LOOK, 0), to = std::min(last + LOOK, segments - 1);
    double best = INFINITY;
    const auto check = [&](int i) {
        const double d = distanceToSegment(p, track.line[i], track.line[i + 1]);
        const bool open = railed || !track.railed(i) || (std::abs(i - last) <= LOOK && d < track.rail[i] + RAIL_CATCH);
        if (open && d < best) best = d, segment = i;
        return d;
    };
    for (int i = from; i <= to; i++) check(i);
    if (railed || best <= track.halfWidth + KERB_WIDTH) return best;

    // Road that is 100 m further off than the best so far needs at least 100 m of
    // its own length to get closer, so the search can leap over that much of it.
    for (int i = 0; i < segments - 1;) {
        const int leap = (int)((check(i) - best) / track.longestPiece);
        i += leap > 1 ? leap : 1;
    }
    check(segments - 1);    // the run-off is one long piece, so it always gets a look
    return best;
}

// A rail stops the car from going over the side. Scraping along it costs speed, and
// more the harder the car leans on it, so steering round is always quicker.
static void hitRails(const Track& track, Car& car, int segment) {
    if (!track.railed(segment)) return;
    const Vec2 a = track.line[segment], ab = track.line[segment + 1] - a;
    const Vec2 dir = ab * (1 / length(ab));
    const double limit = lerp(track.rail[segment], track.rail[segment + 1], clamp(dot(car.pos - a, dir) / length(ab), 0, 1));
    const double beside = track.beside(car.pos, segment);
    const double over = std::fabs(beside) - (limit - CAR_SIDE), side = beside > 0 ? 1 : -1;
    if (over <= 0) return;
    const Vec2 out = rightOf(dir) * side;
    car.pos = car.pos - out * std::fmin(over, RAIL_PUSH * DT);

    const double into = dot(car.vel, out);
    if (into <= 0) return;
    car.vel = car.vel - out * into;
    const double speed = length(car.vel);
    if (speed > 0) car.vel = car.vel * (std::fmax(0, speed - RAIL_RUB * into) / speed);
    // It turns the nose along the road, unless the car is clearly going back.
    const Vec2 nose = {std::cos(car.heading), std::sin(car.heading)};
    const double ahead = dot(nose, dir);
    if (ahead > -0.7) car.heading -= side * clamp(std::atan2(dot(nose, out), ahead), 0, RAIL_TURN * DT);
    else car.heading += side * clamp(std::atan2(dot(nose, out), -ahead), 0, RAIL_TURN * DT);
}

// ------------------------------------------------------------------------ car

constexpr double FULL_STEER_SPEED = 7;  // m/s below which turning fades to nothing
constexpr double DRIFT_MIN_SPEED = 10;  // m/s to begin a drift
constexpr double DRIFT_LOW_SPEED = 5;   // m/s to keep it going
constexpr double DRIFT_JUDGE = 0.15;    // seconds over which a turn is judged
constexpr double DRIFT_FURTHER = 0.09;  // radians that count as getting further round
constexpr double DRIFT_IN = 10, DRIFT_OUT = 5;  // per second
constexpr double DRIFT_ASK = 0.3;       // seconds in which the drift key and a direction belong together
constexpr double REVERSE_ACCEL = 12, REVERSE_SPEED = 8;

double Car::turboSaved(const Tuning& t) const {
    return std::pow(clamp((charge - t.turboMin) / (1 - t.turboMin), 0, 1), t.turboCurve);
}

TurboLevel turboLevel(double saved, const Tuning& t) {
    return saved <= 0 ? NO_TURBO : saved < t.turboBlue ? YELLOW_TURBO : saved < t.turboPurple ? BLUE_TURBO : PURPLE_TURBO;
}

// Sets off the mini turbo. A blue or purple one also gives back some of the nitrous.
static void endDrift(Car& car, const Tuning& t) {
    const double saved = car.turboSaved(t);
    const TurboLevel level = turboLevel(saved, t);
    car.nitroUsed *= 1 - (level == PURPLE_TURBO ? t.nitroPurple : level == BLUE_TURBO ? t.nitroBlue : 0);
    car.turbo = std::fmax(car.turbo, saved);
    car.charge = car.back = car.idle = 0;
}

// Before a drift swings in, the car slides over a little the other way, like a kart that
// hops into one. It does so as soon as the player asks for a drift, by pressing the
// key and a direction together, or else when one begins. Every drift gets one slide. It
// moves the car without changing its speed, so there is nothing to gain from it.
static void slideOver(Car& car, const Tuning& t, int asked) {
    if (!car.side && !asked) car.slideFor = 0;
    const int way = car.side ? car.side : car.driftKey <= DRIFT_ASK * TICKS_PER_SECOND ? asked : 0;
    if (way && way != car.slideFor) car.slideFor = way, car.slide = 0;
    if (!car.slideFor || car.slide >= 1) return;

    const auto eased = [](double s) { return s * s * (3 - 2 * s); };
    const double before = eased(car.slide);
    car.slide = std::fmin(car.slide + DT / t.driftSlideTime, 1);
    const Vec2 over = rightOf(car.vel * (1 / length(car.vel))) * (-car.slideFor * t.driftSlide * (eased(car.slide) - before));
    car.pos = car.pos + over;
    car.slid = car.slid + over;
}

static void drive(Car& car, const Tuning& t, uint8_t input, bool canReverse) {
    const int turn = ((input & RIGHT) ? 1 : 0) - ((input & LEFT) ? 1 : 0);
    const bool brake = input & BRAKE, throttle = (input & THROTTLE) && !brake;

    // Steering is quick to build and quicker to let go, so a tap is a nudge. A drift
    // holds on to its turn: letting go or steering the other way opens it up more slowly,
    // and takes the car over to the other side more slowly still.
    const bool releasing = turn == 0 || turn * car.steer < 0, against = car.side && (input & DRIFT) && turn != car.side;
    const double ease = !against ? 1 : releasing ? t.driftCounter : t.driftCross;
    car.steer = approach(car.steer, turn, (releasing ? t.steerRelease : t.steerAttack) * ease * DT);

    double speed = length(car.vel);
    Vec2 dir = {std::cos(car.heading), std::sin(car.heading)};
    double forward = dot(car.vel, dir);

    // Full lock always means the same radius at the same speed.
    const double lock = car.steer * std::pow(std::fabs(car.steer), t.steerCurve - 1);

    // The tyres only ever let go when asked to, and only in a turn that is steep enough:
    // the drift key does nothing on a straight. From then on the drift holds, however
    // shallow it gets by steering against it. It is over once the car has clearly turned
    // back, or has gone straight on for a while.
    car.turning += (lock - car.turning) * (1 - std::exp(-DT / DRIFT_JUDGE));
    const bool holds = forward > DRIFT_LOW_SPEED && car.back > -t.driftBack && car.idle < 1;
    const bool begins = forward > DRIFT_MIN_SPEED && std::fabs(car.turning) > t.driftSteer;
    const int side = !(input & DRIFT) ? 0 : car.side && holds ? car.side : !begins ? 0 : car.turning > 0 ? 1 : -1;
    const bool drifting = side != 0;
    if (side != car.side) endDrift(car, t);
    car.side = side;
    car.drift = approach(car.drift, drifting, (drifting ? DRIFT_IN : DRIFT_OUT) * DT);
    car.driftKey = (input & DRIFT) ? car.driftKey + 1 : 0;
    slideOver(car, t, car.driftKey && forward > DRIFT_MIN_SPEED ? turn : 0);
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
        car.idle = std::fmin(car.idle + DT / t.driftHold, 1);
        if (car.back > 0) {
            car.charge = std::fmin(car.charge + car.back / t.turboAngle * (1 - car.offRoad), 1);
            car.idle = std::fmax(car.idle - car.back / DRIFT_FURTHER, 0);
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
    // The boost of a good start has to work from a standstill.
    if (!brake) push(t.startPower * car.launch, t.turboSpeed);
    for (double* boost : {&car.turbo, &car.launch}) *boost = *boost < 0.02 ? 0 : *boost * std::exp(-DT / t.turboTime);
    // Nitrous works with or without the throttle, until the tank is empty. It grows with
    // speed too, or the start would always be the best place to spend it.
    const double tank = t.nitroTime * TICKS_PER_SECOND;
    car.boosting = (input & NITRO) && !brake && car.nitroUsed < tank;
    if (car.boosting) push(t.nitroPower * pace, t.nitroSpeed), car.nitroUsed = std::fmin(car.nitroUsed + 1, tank);
    // Once the key has been let go for a while the tank fills up. Holding it on an empty
    // tank does not count, or the nitrous would splutter on and off.
    car.nitroRest = (input & NITRO) ? 0 : car.nitroRest + 1;
    if (car.nitroRest > t.nitroWait * TICKS_PER_SECOND) car.nitroUsed = std::fmax(car.nitroUsed - t.nitroFill * t.nitroTime, 0);
    car.vel = dir * forward + rightOf(dir) * sideways;

    // Everything that slows the car acts against its motion, whichever way it
    // points, so braking never changes the direction of travel by itself.
    speed = length(car.vel);
    double loss = car.offRoad * t.offRoadDrag * std::fmax(0, speed - t.offRoadSpeed);
    if (!car.boosting) loss += t.nitroFade * std::fmax(0, speed - t.topSpeed);
    if (brake && (forward >= 0.5 || !canReverse)) loss += t.brake;
    else if (!brake && !throttle && !car.boosting) loss += t.coast;
    if (speed > 0) car.vel = car.vel * (std::fmax(0, speed - loss * DT) / speed);
}

// ------------------------------------------------------------------------ run

void Run::reset(const Track& track) {
    *this = Run{};
    car.pos = track.start;
    car.heading = std::atan2(track.startDir.z, track.startDir.x);
    prev = car;
}

double Run::nitroLeft(const Tuning& tuning) const {
    const double tank = tuning.nitroTime * TICKS_PER_SECOND;
    return tank > 0 ? clamp(1 - car.nitroUsed / tank, 0, 1) : 0;
}

double Run::startBoost() const {
    if (!revving) return 0;
    const double off = std::fabs((double)(countdown + revving) / TICKS_PER_SECOND - START_BEST);
    if (off > START_LOOSE) return 0;
    return clamp(1 - 0.7 * (off - START_SHARP) / (START_LOOSE - START_SHARP), 0, 1);
}

// If the move from a to b crosses the gate forwards, returns how far along the
// move that happened (0 to 1). Otherwise returns -1.
static double crossing(const Gate& gate, Vec2 a, Vec2 b) {
    const double before = dot(a - gate.centre, gate.dir), after = dot(b - gate.centre, gate.dir);
    if (!(before < 0 && after >= 0)) return -1;
    const double t = before / (before - after);
    const Vec2 at = a + (b - a) * t;
    return std::fabs(dot(at - gate.centre, rightOf(gate.dir))) <= gate.halfWidth + GATE_SLACK ? t : -1;
}

void Run::step(const Track& track, const Tuning& tuning, uint8_t input) {
    prev = car;
    if (!started) {
        revving = (input & THROTTLE) && !(input & BRAKE) ? revving + 1 : 0;
        if (--countdown > 0) return;
        started = true;
        car.launch = startBoost();
        return;
    }
    if (finished) input = BRAKE;    // roll to a stop past the line
    else ticks++;

    drive(car, tuning, input, !finished);
    car.pos = car.pos + car.vel * DT;
    const double outside = findRoad(track, car.pos, nearest) - track.halfWidth - KERB_WIDTH;
    hitRails(track, car, nearest);
    car.offRoad = clamp(outside / tuning.offRoadEdge, 0, 1);
    if (finished) return;

    // A gate up on a bridge does not count for a car underneath, or the other way round.
    const Gate& gate = track.gates[splits.size()];
    const bool sameRoad = track.railed(gate.segment) ? std::abs(nearest - gate.segment) <= 2 * LOOK : !track.railed(nearest);
    const double at = sameRoad ? crossing(gate, prev.pos, car.pos) : -1;
    if (at >= 0) {
        // Placing the crossing inside the tick gives millisecond times rather
        // than steps of a whole tick.
        const int ms = (int)((ticks - 1 + at) * 1000 / TICKS_PER_SECOND);
        splits.push_back(ms);
        missedGate = false;
        if (splits.size() == track.gates.size()) finished = true, timeMs = ms;
        return;
    }
    // Say so as soon as the car is on the road beyond it, however it got there.
    missedGate = nearest > gate.segment + LOOK;
}
