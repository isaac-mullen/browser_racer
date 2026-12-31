#include "sim.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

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
    {"dirt", &Tuning::dirt, 0, 1},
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
constexpr size_t MAX_WAYS = 8;
constexpr double BRANCH_APART = 12;     // metres between two roads from which each goes its own way up or down
constexpr int LOOK = 5;                 // segments of road looked at each way from the last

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

// A point of a road in a track file.
struct Point {
    Vec2 pos;
    double height = 0;
    bool bridge = false, tunnel = false, checkpoint = false;
    uint8_t rails = 0;      // 1 for one on the left, 2 on the right
    double gap = RAIL_GAP;  // between the kerb and those
    Scenery scenery = Scenery::CITY;
    double slope = 0;       // how fast the height changes here
};

// A road in a track file.
struct Route {
    double width = 0;
    bool dirt = false;
    std::vector<Point> points;
    Vec2 before, after;     // where it comes from and goes on to
};

// Heights rise and fall smoothly from point to point, without ever overshooting one.
static double slopeAt(const std::vector<Point>& points, size_t i) {
    const double in = (points[i].height - points[i - 1].height) / length(points[i].pos - points[i - 1].pos);
    const double out = (points[i + 1].height - points[i].height) / length(points[i + 1].pos - points[i].pos);
    return in * out > 0 ? 2 * in * out / (in + out) : 0;
}

static void addPoint(Track& track, const Point& point, Vec2 pos) {
    track.line.push_back(pos), track.height.push_back(point.height);
    track.bridge.push_back(false), track.tunnel.push_back(false);
    track.scenery.push_back(point.scenery), track.way.push_back((uint8_t)track.ways.size());
}

// Where rails are wanted, for each point of the line.
struct Wanted {
    uint8_t sides = 0;      // as in Point
    double gap = RAIL_GAP;
};

// Lays the road from one point to the next, up to but not including the second.
static void layRoad(Track& track, const Route& route, size_t i, std::vector<Wanted>& rails) {
    const auto& points = route.points;
    const Point &from = points[i], &to = points[i + 1];
    const Vec2 a = i ? points[i - 1].pos : route.before, d = i + 2 < points.size() ? points[i + 2].pos : route.after;
    const double gap = length(to.pos - from.pos);
    const int pieces = (int)std::ceil(gap / SAMPLE_SPACING);
    for (int k = 0; k < pieces; k++) {
        const double t = (double)k / pieces, u = 1 - t;
        addPoint(track, from, k ? curve(a, from.pos, to.pos, d, t) : from.pos);
        track.height.back() = from.height * u * u * (1 + 2 * t) + to.height * t * t * (3 - 2 * t) + gap * t * u * (from.slope * u - to.slope * t);
        track.bridge.back() = from.bridge && (to.bridge || !k);
        track.tunnel.back() = from.tunnel && (to.tunnel || !k);
        rails.push_back(track.bridge.back() || track.tunnel.back() ? Wanted{3} : Wanted{from.rails, from.gap});
    }
}

// Puts up rails on one side of a road, along the points that want them and a little before.
static void putRails(Track& track, const Way& way, int side, const std::vector<Wanted>& wanted) {
    const double kerb = track.halfWidth - way.narrower + KERB_WIDTH;
    const int begin = std::max(way.first, 1);   // none beside the run-off
    std::vector<double>& rail = track.rail[side];
    const auto wants = [&](int i) { return i < way.last && (wanted[i].sides >> side & 1); };
    bool even = true;
    for (int i = way.first; i < way.last; i++) {
        if (!wants(i)) continue;
        const int first = i;
        while (wants(i + 1)) i++;
        const double close = kerb + wanted[first].gap;
        for (int k = std::max(first - 1, begin); k <= i + 1; k++) {
            const double gap = wanted[std::clamp(k, first, i)].gap;
            rail[k] = kerb + gap, even &= gap == wanted[first].gap;
        }
        double before = 0;
        for (int k = first - 1; k > begin && before < RAIL_LEAD; k--) {
            before += length(track.line[k] - track.line[k - 1]);
            const double open = close + RAIL_OPEN * before / RAIL_LEAD;
            rail[k - 1] = rail[k - 1] > 0 ? std::fmin(rail[k - 1], open) : open;
        }
    }
    if (even) return;
    // Where the gap changes, a rail moves over as gently as it begins.
    const auto ease = [&](int i, int from) {
        if (rail[i] > 0 && rail[from] > 0) rail[i] = std::fmin(rail[i], rail[from] + RAIL_OPEN / RAIL_LEAD * length(track.line[i] - track.line[from]));
    };
    for (int i = begin + 1; i <= way.last; i++) ease(i, i - 1);
    for (int i = way.last - 1; i >= begin; i--) ease(i, i + 1);
}

static double distanceToSegment(Vec2 p, Vec2 a, Vec2 b) {
    const Vec2 ab = b - a;
    const double t = clamp(dot(p - a, ab) / dot(ab, ab), 0, 1);
    return length(p - (a + ab * t));
}

// The main road beside a spot on a branch.
struct Beside {
    int segment;
    double away;
};
static Beside besideBranch(const Track& track, const Way& branch, Vec2 p) {
    Beside best = {branch.from, INFINITY};
    for (int i = branch.from - LOOK; i < branch.to + LOOK; i++) {
        const double away = distanceToSegment(p, track.line[i], track.line[i + 1]);
        if (away < best.away) best = {i, away};
    }
    return best;
}

// Lays a branch, which has to begin and end on points of the main road. Those stand at
// `places` in the line.
static const char* layBranch(Track& track, const Route& main, const std::vector<int>& places, Route& route, std::vector<Wanted>& rails) {
    auto& points = route.points;
    const double half = route.width / 2;
    if (!(route.width >= 6 && half <= track.halfWidth)) return "a branch must be at least 6 wide, and no wider than the main road";
    if (points.size() < 3) return "a branch needs at least three points";
    const auto find = [&](Vec2 p) {
        size_t i = 0;
        while (i < main.points.size() && length(main.points[i].pos - p) > 0.01) i++;
        return i;
    };
    const size_t from = find(points.front().pos), to = find(points.back().pos);
    if (from < 1 || to >= main.points.size() - 1 || from >= to) return "a branch must begin on a point of the main road and end on a later one";
    if (places[from] < track.ways.back().to) return "one branch must end before the next begins";
    for (size_t i = from; i <= to; i++) if (main.points[i].checkpoint) return "there can be no checkpoint beside a branch";
    for (const Point& point : points) if (point.checkpoint) return "there can be no checkpoint on a branch";

    route.before = main.points[from - 1].pos, route.after = main.points[to + 1].pos;
    points.front().height = main.points[from].height, points.front().slope = main.points[from].slope;
    points.back().height = main.points[to].height, points.back().slope = main.points[to].slope;
    for (size_t i = 1; i + 1 < points.size(); i++) points[i].slope = slopeAt(points, i);
    const int first = (int)track.line.size();
    for (size_t i = 0; i + 1 < points.size(); i++) layRoad(track, route, i, rails);
    addPoint(track, points.back(), points.back().pos);
    rails.push_back({});
    const Way way = {first, (int)track.line.size() - 1, places[from], places[to], track.halfWidth - half, route.dirt};

    // Close to the main road it is exactly as high.
    for (int i = first; i <= way.last; i++) {
        const Beside main = besideBranch(track, way, track.line[i]);
        const double t = clamp((main.away - track.halfWidth - half - 2 * KERB_WIDTH) / BRANCH_APART, 0, 1);
        track.height[i] = lerp(track.place(track.line[i], main.segment).y, track.height[i], t * t * (3 - 2 * t));
    }
    track.ways.push_back(way);
    return nullptr;
}

// Whether one of the two roads has a rail that stands on the other.
static bool railInTheWay(const Track& track, const Way& branch) {
    // A road that runs so far to the right of this point covers a rail there.
    const auto covers = [&](int point, double right, double half) {
        for (const int side : {0, 1}) {
            const double rail = track.rail[side][point];
            if (rail > 0 && std::fabs(right - (side ? rail : -rail)) < half + KERB_WIDTH) return true;
        }
        return false;
    };
    for (int i = branch.first; i < branch.last; i++) {
        const Vec2 p = track.line[i];
        const Beside main = besideBranch(track, branch, p);
        const double right = track.beside(p, main.segment);
        if (covers(main.segment, right, track.halfWidth - branch.narrower)) return true;
        if (covers(i, right > 0 ? -main.away : main.away, track.halfWidth)) return true;
    }
    return false;
}

const char* Track::load(const char* text) {
    *this = Track{};
    std::vector<Route> routes(1);       // the main road, then the branches
    Scenery area = Scenery::CITY;
    Wanted sides;               // which of them have a rail
    bool samePath = false;      // whether the line before was a point of the last path

    while (*text) {
        char row[128];
        const size_t rowLength = std::strcspn(text, "\n");
        if (rowLength >= sizeof row) return "a line is too long";
        std::memcpy(row, text, rowLength);
        row[rowLength] = 0;
        text += rowLength + (text[rowLength] == '\n');

        char word[16] = "", extra[2] = "";
        double x, z, height, width;
        if (row[0] == '#' || std::strspn(row, " \t\r") == std::strlen(row)) { samePath = false; continue; }
        if (std::sscanf(row, "width %lf %1s", &width, extra) == 1) { routes[0].width = width; continue; }

        const Path::Kind kind = !std::strncmp(row, "train", 5) ? Path::TRAIN : !std::strncmp(row, "river", 5) ? Path::RIVER : Path::SEA;
        if (std::sscanf(row, "train %lf %lf %lf %1s", &x, &z, &height, extra) == 3 || std::sscanf(row, "river %lf %lf %lf %1s", &x, &z, &height, extra) == 3 ||
            std::sscanf(row, "sea %lf %lf %lf %1s", &x, &z, &height, extra) == 3) {
            if (!(std::fabs(x) < 1e5 && std::fabs(z) < 1e5 && std::fabs(height) < 200)) return "a point is out of range";
            if (!samePath || paths.back().kind != kind) paths.push_back({kind, {}});
            else if (length(Vec2{x, z} - paths.back().points.back().pos) < 1) return "two points are too close";
            paths.back().points.push_back({{x, z}, height});
            if (paths.back().points.size() > MAX_POINTS) return "too many points";
            samePath = true;
            continue;
        }
        samePath = false;
        if (std::sscanf(row, "%15s %1s", word, extra) == 1 && !std::strcmp(word, "snow")) { snow = true; continue; }
        if (std::sscanf(row, "scenery %15s %1s", word, extra) == 1) {
            constexpr const char* NAMES[] = {"city", "forest", "plaza", "mountain", "woods", "ruins"};
            const auto name = std::find_if(std::begin(NAMES), std::end(NAMES), [&](const char* n) { return !std::strcmp(n, word); });
            if (name == std::end(NAMES)) return "scenery must be city, forest, plaza, mountain, woods or ruins";
            area = (Scenery)(name - NAMES);
            continue;
        }
        double gap = RAIL_GAP;
        if (const int given = std::sscanf(row, "rails %15s %lf %1s", word, &gap, extra); given == 1 || given == 2) {
            constexpr const char* NAMES[] = {"none", "left", "right", "both"};
            const auto name = std::find_if(std::begin(NAMES), std::end(NAMES), [&](const char* n) { return !std::strcmp(n, word); });
            if (name == std::end(NAMES)) return "rails must be none, left, right or both";
            if (!(gap >= RAIL_GAP && gap <= 20)) return "a rail must stand between 0.7 and 20 from the kerb";
            sides = {(uint8_t)(name - NAMES), gap};
            continue;
        }
        if (const int given = std::sscanf(row, "branch %lf %15s %1s", &width, word, extra); given == 1 || (given == 2 && !std::strcmp(word, "dirt"))) {
            routes.push_back({width, given == 2, {}, {}, {}});
            if (routes.size() > MAX_WAYS) return "too many branches";
            sides = {};
            continue;
        }

        Point point;
        point.scenery = area, point.rails = sides.sides, point.gap = sides.gap;
        int read = 0;
        if (std::sscanf(row, "%lf %lf%n", &point.pos.x, &point.pos.z, &read) != 2)
            return "expected 'width W', 'snow', 'X Z', 'X Z HEIGHT', 'scenery NAME', 'rails SIDE', 'branch W', or 'train', 'river' or 'sea' with X Z HEIGHT";
        const char* rest = row + read;
        if (std::sscanf(rest, "%lf%n", &point.height, &read) == 1) rest += read;
        while (std::sscanf(rest, "%15s%n", word, &read) == 1) {
            bool& mark = !std::strcmp(word, "bridge") ? point.bridge : !std::strcmp(word, "tunnel") ? point.tunnel : point.checkpoint;
            if (mark || (&mark == &point.checkpoint && std::strcmp(word, "cp"))) return "expected nothing but 'bridge', 'tunnel' and 'cp' after a point";
            mark = true;
            rest += read;
        }
        if (!(std::fabs(point.pos.x) < 1e5 && std::fabs(point.pos.z) < 1e5 && std::fabs(point.height) < 200)) return "a point is out of range";
        auto& points = routes.back().points;
        if (!points.empty() && length(point.pos - points.back().pos) < 1) return "two points are too close";
        if (points.size() == MAX_POINTS) return "too many points";
        points.push_back(point);
    }
    Route& main = routes[0];
    auto& points = main.points;
    if (!(main.width >= 6 && main.width <= 40)) return "width must be between 6 and 40";
    if (points.size() < 2) return "at least two points are needed";
    for (const Point& end : {points.front(), points.back()}) {
        if (end.checkpoint) return "the start and finish cannot be checkpoints";
        if (end.bridge || end.tunnel) return "the start and finish cannot be on a bridge or in a tunnel";
    }
    for (const Path& path : paths) if (path.points.size() < 2) return "a train line, a river or the sea needs at least two points";
    halfWidth = main.width / 2;

    for (size_t i = 1; i + 1 < points.size(); i++) points[i].slope = slopeAt(points, i);
    main.before = points[0].pos * 2 - points[1].pos, main.after = points.back().pos * 2 - points[points.size() - 2].pos;
    std::vector<int> places;            // of each point in the line
    std::vector<Wanted> rails(1);       // all along the line
    addPoint(*this, points[0], {});     // the run-off, once its direction is known
    for (size_t i = 0; i < points.size(); i++) {
        places.push_back((int)line.size());
        if (points[i].checkpoint || i + 1 == points.size()) gates.push_back({points[i].pos, {}, 0, places[i]});
        if (i + 1 < points.size()) layRoad(*this, main, i, rails);
    }
    addPoint(*this, points.back(), points.back().pos);

    const auto directionAt = [&](size_t i) {
        const Vec2 along = line[i + 1 < line.size() ? i + 1 : i] - line[i > 1 ? i - 1 : i];
        return along * (1 / length(along));
    };
    start = points[0].pos;
    startDir = directionAt(1);
    line[0] = start - startDir * RUNOFF_BEFORE;
    for (Gate& gate : gates) gate.dir = directionAt(gate.segment);
    addPoint(*this, points.back(), points.back().pos + gates.back().dir * RUNOFF_AFTER);
    rails.resize(line.size());
    ways.push_back({0, (int)line.size() - 1, 0, 0, 0, false});
    for (size_t i = 1; i < routes.size(); i++)
        if (const char* wrong = layBranch(*this, main, places, routes[i], rails)) return wrong;

    for (const Way& each : ways)
        for (int i = std::max(each.first, 1) + 1; i <= each.last - !each.first; i++) longestPiece = std::fmax(longestPiece, length(line[i] - line[i - 1]));
    for (std::vector<double>& side : rail) side.assign(line.size(), 0);
    for (const Way& each : ways) for (const int side : {0, 1}) putRails(*this, each, side, rails);
    for (const Way& each : ways) if (each.first && railInTheWay(*this, each)) return "rails are in the way where a branch begins or ends";
    for (int i = 0; i < ways[0].last; i++) {
        const auto closed = [&](int k) { return bridge[k] || tunnel[k]; };
        if (!closed(i)) continue;
        const int first = i;
        while (closed(i + 1)) i++;
        const auto counted = [&](const Gate& gate) { return gate.segment >= first && gate.segment <= i; };
        if (std::none_of(gates.begin(), gates.end(), counted)) return "every bridge and tunnel needs a checkpoint";
    }
    for (Gate& gate : gates) {
        const double left = rail[0][gate.segment], right = rail[1][gate.segment];
        gate.halfWidth = left > 0 && right > 0 ? std::fmax(left, right) : halfWidth + KERB_WIDTH + GATE_MARGIN;
    }
    return nullptr;
}

int Track::next(int point) const {
    const Way& on = wayOf(point);
    return point < on.last ? point + 1 : on.first ? on.to + 1 : point;
}

double Track::beside(Vec2 p, int segment) const {
    const Vec2 a = line[segment], ab = line[segment + 1] - a;
    return dot(p - a, rightOf(ab)) / length(ab);
}

Place Track::place(Vec2 p, int segment) const {
    const Vec2 a = line[segment], ab = line[segment + 1] - a;
    const double long_ = length(ab), t = clamp(dot(p - a, ab) / (long_ * long_), 0, 1);
    const Vec2 dir = ab * (1 / long_);
    const Way& on = wayOf(segment);
    const auto slopeAt = [&](int i) {
        if (!on.first && (i < 2 || i > on.last - 2)) return 0.0;    // the run-off is level
        const int before = std::max(i - 1, on.first), after = std::min(i + 1, on.last);
        return (height[after] - height[before]) / length(line[after] - line[before]);
    };
    return {p.x, lerp(height[segment], height[segment + 1], t), p.z, dir, std::atan(lerp(slopeAt(segment), slopeAt(segment + 1), t))};
}

double distanceToRoad(const Track& track, Vec2 p, int* nearest) {
    // A point here and there first. What is further off than those can be leapt over.
    double best = INFINITY;
    for (const Way& way : track.ways)
        for (int i = way.first; i < way.last; i += 40) best = std::fmin(best, length(p - track.line[i]) + way.narrower + 1e-6);
    for (const Way& way : track.ways)
        for (int i = way.first; i < way.last;) {
            const double away = distanceToSegment(p, track.line[i], track.line[i + 1]) + way.narrower;
            if (away < best) {
                best = away;
                if (nearest) *nearest = i;
            }
            // Leaps on as findRoad() does below.
            const int leap = (int)std::fmax(1, (away - best) / track.longestPiece);
            i = i + leap < way.last || i + 1 == way.last ? i + leap : way.last - 1;
        }
    return best;
}

// ----------------------------------------------------------------------- road

constexpr double RAIL_CATCH = 8;        // metres a car may miss the rails by and still be led in
constexpr double RAIL_PUSH = 30;        // m/s at which it then is
constexpr double RAIL_RUB = 0.5;        // speed lost along a rail for each m/s into it
constexpr double RAIL_TURN = 3;         // rad/s at which a rail turns the nose along it
constexpr double CAR_SIDE = 0.95;       // metres from the middle of the car to its side

// Finds the segment that a car is on now, and returns how far it is from the
// centreline, as in distanceToRoad(). On the main road, and between rails always, only
// segments close to the last one count. Elsewhere any might, since the car may be
// rejoining somewhere else or taking a branch.
static double findRoad(const Track& track, Vec2 p, int& segment) {
    const int last = segment;
    const Way& on = track.wayOf(last);
    const bool railed = track.railed(last);
    double best = INFINITY;
    const auto check = [&](int i) {
        const double d = distanceToSegment(p, track.line[i], track.line[i + 1]), counts = d + track.wayOf(i).narrower;
        const bool open = railed || !track.railed(i) || (std::abs(i - last) <= LOOK && d < std::fmax(track.rail[0][i], track.rail[1][i]) + RAIL_CATCH);
        if (open && counts < best) best = counts, segment = i;
        return d;
    };
    const auto onRoad = [&] { return best <= track.halfWidth + KERB_WIDTH; };
    if (railed || !on.first) {
        for (int i = std::max(last - LOOK, on.first); i <= std::min(last + LOOK, on.last - 1); i++) check(i);
        if (railed || onRoad()) return best;
    }

    // Road that is 100 m further off than the best so far needs at least 100 m of
    // its own length to get closer, so the search can leap over that much of it.
    for (const Way& way : track.ways) {
        for (int i = way.first; i < way.last - 1;) {
            const double leap = (check(i) - best) / track.longestPiece;
            i += leap > 1 ? (int)leap : 1;
        }
        check(way.last - 1);        // the run-off is one long piece, so it always gets a look
        if (onRoad()) break;        // where two of them overlap, it is the main road that counts
    }
    return best;
}

// A rail stops the car from going over the side. Scraping along it costs speed, and
// more the harder the car leans on it, so steering round is always quicker.
static void hitRails(const Track& track, Car& car, int segment) {
    const double beside = track.beside(car.pos, segment);
    if (!track.railed(segment, beside > 0)) return;
    const std::vector<double>& rail = track.rail[beside > 0];
    const Vec2 a = track.line[segment], ab = track.line[segment + 1] - a;
    const Vec2 dir = ab * (1 / length(ab));
    const double limit = lerp(rail[segment], rail[segment + 1], clamp(dot(car.pos - a, dir) / length(ab), 0, 1));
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

// Moves the car on by one tick. `nearest` is the segment that it is on.
static void move(const Track& track, const Tuning& tuning, Car& car, int& nearest, uint8_t input, bool canReverse) {
    drive(car, tuning, input, canReverse);
    car.pos = car.pos + car.vel * DT;
    const double outside = findRoad(track, car.pos, nearest) - track.halfWidth - KERB_WIDTH;
    hitRails(track, car, nearest);
    car.offRoad = std::fmax(clamp(outside / tuning.offRoadEdge, 0, 1), track.wayOf(nearest).dirt ? tuning.dirt : 0);
}

// Whether a car on that segment is up on the same road as the gate. One on a bridge
// does not count for a car underneath, or the other way round.
static bool sameRoad(const Track& track, const Gate& gate, int nearest) {
    return std::abs(nearest - gate.segment) <= 2 * LOOK || (!track.railed(gate.segment) && !track.railed(nearest));
}

// Whether the road leads there without passing the gate.
static bool isBeyond(const Track& track, const Gate& gate, int nearest) {
    const Way& way = track.wayOf(nearest);
    return (way.first ? way.from : nearest) > gate.segment + LOOK;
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

    move(track, tuning, car, nearest, input, !finished);
    if (finished) return;

    const Gate& gate = track.gates[splits.size()];
    const double at = sameRoad(track, gate, nearest) ? crossing(gate, prev.pos, car.pos) : -1;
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
    missedGate = isBeyond(track, gate, nearest);
}
