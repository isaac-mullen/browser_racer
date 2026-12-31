#include "world.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <tuple>

#include "maths.h"
#include "mesh.h"
#include "rock.h"
#include "tags.h"
#include "view.h"

using tag::concrete;

static Vector3 at(Vec2 p, float y = 0) { return {(float)p.x, y, (float)p.z}; }

// ---------------------------------------------------------------------- ground

static double distanceTo(Vec2 p, Vec2 a, Vec2 b) {    // the line between a and b
    const double x = b.x - a.x, z = b.z - a.z;
    const double t = std::fmax(0, std::fmin(1, ((p.x - a.x) * x + (p.z - a.z) * z) / (x * x + z * z)));
    return std::hypot(p.x - a.x - x * t, p.z - a.z - z * t);
}

// How far a spot is from the middle of the road between two of its points.
static double distanceTo(const Track& track, int from, int to, Vec2 p) {
    double best = 1e9;
    for (int i = from; i < to; i++) best = std::fmin(best, distanceTo(p, track.line[i], track.line[i + 1]));
    return best;
}

// One corner of a strip of road: so far to the right of the middle, and so far below the surface.
struct Rim {
    double right, under = 0;
};

// A strip of road between two points. `shift` is how much further to the right the shader
// takes it to be than it is.
static void layLane(MeshBuilder& mesh, const RoadPoint& a, Rim a0, Rim a1, const RoadPoint& b, Rim b0, Rim b1, double shift = 0) {
    for (const auto& [p, rim] : {std::pair{&a, a0}, {&a, a1}, {&b, b1}, {&a, a0}, {&b, b1}, {&b, b0}})
        mesh.vertex(at(p->beside(rim.right), (float)(p->height - rim.under)), tag::road(a), {(float)(rim.right + shift), (float)p->along});
}

// The main road, without a kerb where a branch leaves or joins it.
static void layMainRoad(MeshBuilder& mesh, const Track& track, const Road& road) {
    const auto isOpen = [&](const RoadPoint& p, int side) {
        for (const Way& way : track.ways)
            if (way.first && p.index > way.from - 5 && p.index < way.to + 5 && distanceTo(track, way.first, way.last, p.beside(side * p.edge)) < p.edge - way.narrower - 0.1) return true;
        return false;
    };
    const double half = track.halfWidth;
    for (size_t i = 0; i + 1 < road.size(); i++) {
        const RoadPoint &a = road[i], &b = road[i + 1];
        if (a.bridge && b.bridge) continue;
        layLane(mesh, a, {-half}, {half}, b, {-half}, {half});
        for (const int side : {-1, 1}) layLane(mesh, a, {side * half}, {side * a.edge}, b, {side * half}, {side * b.edge}, isOpen(a, side) && isOpen(b, side) ? side * -1.2 : 0);
    }
}

// A branch. Where it leaves and joins the main road, only what lies outside of that is laid.
static void layBranch(MeshBuilder& mesh, const Track& track, const Road& road) {
    const Way& way = track.wayOf(road[0].index);
    const double width = road[0].edge;
    std::vector<std::pair<Rim, Rim>> lanes;
    for (const RoadPoint& p : road) {
        const auto clear = [&](double right) { return distanceTo(track, way.from - 5, way.to + 5, p.beside(right)) > track.halfWidth + KERB_WIDTH; };
        if (clear(-width) && clear(width)) { lanes.push_back({{-width}, {width}}); continue; }
        const int side = clear(-width) ? -1 : 1;
        double shown = side * width, hidden = -shown;
        for (int i = 0; i < 20 && clear(shown); i++) (clear((shown + hidden) / 2) ? shown : hidden) = (shown + hidden) / 2;
        // It ends a little way underneath, so that no gap shows.
        const Rim out = {side * width}, in = {clear(side * width) ? shown - side * 0.3 : side * width, 0.04};
        lanes.push_back(side < 0 ? std::pair{out, in} : std::pair{in, out});
    }
    for (size_t i = 0; i + 1 < road.size(); i++) {
        const auto [a0, a1] = lanes[i];
        const auto [b0, b1] = lanes[i + 1];
        if (a0.right >= a1.right && b0.right >= b1.right) continue;
        // The shader draws kerbs where the main road has them, so each half counts as that far out.
        const auto least = [](Rim r) { return r.right < 0 ? r : Rim{0}; };
        const auto most = [](Rim r) { return r.right > 0 ? r : Rim{0}; };
        layLane(mesh, road[i], least(a0), least(a1), road[i + 1], least(b0), least(b1), -way.narrower);
        layLane(mesh, road[i], most(a0), most(a1), road[i + 1], most(b0), most(b1), way.narrower);
    }
}

// The pavement of a street or the floor of a forest, level at first and then sloping down
// to the ground around it.
static void layPavement(MeshBuilder& town, MeshBuilder& wild, const Land& land, const Track& track, const Road& road) {
    // How far the level pavement and the slope beyond it reach on each side. On the
    // inside of a tight bend they narrow so they cannot fold over, and where another
    // road is close they stop short of it.
    struct Reach {
        double flat, end;
    };
    const double main = track.halfWidth + KERB_WIDTH;
    std::vector<Reach> reach[2];
    for (const int side : {-1, 1})
        for (const RoadPoint& p : road) {
            const double inward = p.bend * side, most = inward > 0 ? 0.85 / inward - p.edge : 1e9;
            if (distanceToRoad(track, p.beside(side * p.edge)) < main - 0.6) { reach[side > 0].push_back({0, 0}); continue; }    // on the other road
            double end = PAVEMENT_END;
            while (end > 1 && distanceToRoad(track, p.beside(side * (p.edge + end))) < main + end - 0.6) end -= 1.5;
            end = std::fmax(std::fmin(end, most), 0.6);
            reach[side > 0].push_back({std::fmin(PAVEMENT_FLAT, end * 0.7), end});
        }
    for (size_t i = 0; i + 1 < road.size(); i++) {
        const RoadPoint &a = road[i], &b = road[i + 1];
        if ((a.bridge && b.bridge) || a.tunnel || a.scenery == Scenery::MOUNTAIN) continue;
        MeshBuilder& mesh = a.wild() ? wild : town;
        Vector3 normal = {0, 1, 0};
        const auto put = [&](const RoadPoint& p, double right, double height) { mesh.vertex(at(p.beside(right), (float)height), tag::pavement(p), {(float)right, (float)p.along}, normal); };
        const auto lay = [&](double a0, double ay0, double a1, double ay1, double b0, double by0, double b1, double by1) {
            put(a, a0, ay0), put(a, a1, ay1), put(b, b1, by1);
            put(a, a0, ay0), put(b, b1, by1), put(b, b0, by0);
        };
        for (const int side : {-1, 1}) {
            const Reach &p = reach[side > 0][i], &q = reach[side > 0][i + 1];
            if (p.end <= 0 || q.end <= 0) continue;
            const auto foot = [&](const RoadPoint& point, double end) { return std::fmin(land.heightAt(point.beside(side * (point.edge + end))), point.height) - 0.15; };
            normal = {0, 1, 0};
            lay(side * a.edge, a.height, side * (a.edge + p.flat), a.height, side * b.edge, b.height, side * (b.edge + q.flat), b.height);
            const Vector3 out = Vector3Subtract(at(a.beside(side * (a.edge + p.end)), (float)foot(a, p.end)), at(a.beside(side * (a.edge + p.flat)), (float)a.height));
            const float level = std::hypot(out.x, out.z), slope = std::hypot(level, out.y);
            normal = {-out.x / level * out.y / slope, level / slope, -out.z / level * out.y / slope};
            lay(side * (a.edge + p.flat), a.height, side * (a.edge + p.end), foot(a, p.end), side * (b.edge + q.flat), b.height, side * (b.edge + q.end), foot(b, q.end));
        }
    }
}

double World::floorAt(const Track& track, Vec2 p, int segment) const {
    const double road = track.place(p, segment).y;
    if (track.railed(segment, track.beside(p, segment) > 0)) return road;
    const double out = std::fabs(track.beside(p, segment)) - track.halfWidth + track.wayOf(segment).narrower - KERB_WIDTH;
    const double t = clamp((out - PAVEMENT_FLAT) / (PAVEMENT_END - PAVEMENT_FLAT), 0, 1);
    return t > 0 ? road + (land.heightAt(p) - road) * t : road;
}

static void layRiver(MeshBuilder& mesh, const Path& river) {
    constexpr double HALF = RIVER_WIDTH + 10;
    const auto& points = river.points;
    const auto bank = [&](size_t i, int side) {
        const Vec2 a = points[i ? i - 1 : 0].pos, b = points[std::min(i + 1, points.size() - 1)].pos;
        const double x = b.x - a.x, z = b.z - a.z, length = std::hypot(x, z);
        mesh.vertex(at({points[i].pos.x - z / length * HALF * side, points[i].pos.z + x / length * HALF * side}, (float)points[i].height), tag::WATER);
    };
    for (size_t i = 0; i + 1 < points.size(); i++) {
        bank(i, -1), bank(i, 1), bank(i + 1, 1);
        bank(i, -1), bank(i + 1, 1), bank(i + 1, -1);
    }
}

static bool isIsland(const Path& shore) {
    const Vec2 a = shore.points.front().pos, b = shore.points.back().pos;
    return shore.kind == Path::SEA && std::hypot(a.x - b.x, a.z - b.z) < 1;
}

// The sea, from under the land by its shore to the horizon. An island lies in the water of
// another shore.
static void laySea(MeshBuilder& mesh, const Path& shore) {
    constexpr double UNDER = 30, OUT = 5000;
    const auto& points = shore.points;
    if (isIsland(shore)) return;
    std::vector<Vec2> away;
    std::vector<double> along = {0};
    for (size_t i = 1; i < points.size(); i++) along.push_back(along.back() + std::hypot(points[i].pos.x - points[i - 1].pos.x, points[i].pos.z - points[i - 1].pos.z));
    for (size_t i = 0; i < points.size(); i++) {
        // Straightened over a few points, or it would fold in on itself in every bay.
        const Vec2 a = points[i > 4 ? i - 4 : 0].pos, b = points[std::min(i + 4, points.size() - 1)].pos;
        const double x = b.x - a.x, z = b.z - a.z, length = std::hypot(x, z);
        away.push_back({-z / length, x / length});
    }
    for (size_t i = 0; i + 1 < points.size(); i++) {
        double from = -UNDER;
        for (const double to : {60.0, 260.0, 1000.0, OUT}) {
            const auto put = [&](size_t k, double out) {
                mesh.vertex(at({points[k].pos.x + away[k].x * out, points[k].pos.z + away[k].z * out}, (float)points[0].height), tag::WATER, {(float)out, (float)along[k]});
            };
            put(i, from), put(i, to), put(i + 1, to);
            put(i, from), put(i + 1, to), put(i + 1, from);
            from = to;
        }
    }
}

// A cut across a bridge or a railed street.
struct Slice {
    Frame road;
    double along;
    double rail[2] = {0, 0};    // how far to the left and right one stands, or 0
    bool raised = true;
    Color tag = {};             // of its road
    int pale = 0;               // how much lighter its rails are: they are easy to miss in front of rock
};

// A strip between two cuts, from one line that runs along them to another. Each is so
// far to the right and so far up.
static void layStrip(MeshBuilder& mesh, const Slice& a, const Slice& b, Vector2 from, Vector2 to, Color color, bool flat) {
    const auto put = [&](const Slice& s, Vector2 p) { mesh.vertex(s.road.at(0, p.x, p.y), color, {p.x, (float)s.along}, flat ? s.road.up : s.road.right); };
    put(a, from), put(a, to), put(b, to);
    put(a, from), put(b, to), put(b, from);
}

constexpr float THICK = 0.9f, RAIL_HEIGHT = 0.9f, RAIL_WIDTH = 0.35f;

static void buildBridge(MeshBuilder& stone, MeshBuilder& surface, const Slice& a, const Slice& b, double edge) {
    // Whatever is past the kerb is measured from the rail, which is not the same at both cuts.
    const auto beyond = [&](const Slice& s, double x) { return (float)(std::fabs(x) > edge ? x + (x > 0 ? 1 : -1) * (s.rail[x > 0] - edge) : x); };
    const auto lay = [&](MeshBuilder& mesh, double x0, float y0, double x1, float y1, Color color, bool flat) {
        const auto put = [&](const Slice& s, double x, float y) { mesh.vertex(s.road.at(0, beyond(s, x), y), color, {(float)x, (float)s.along}, flat ? s.road.up : s.road.right); };
        put(a, x0, y0), put(a, x1, y1), put(b, x1, y1);
        put(a, x0, y0), put(b, x1, y1), put(b, x0, y0);
    };
    const double in = edge + 1e-3, out = in + RAIL_WIDTH;
    if (a.raised && b.raised) {
        lay(stone, -out, -THICK, out, -THICK, concrete(45), true);
        lay(stone, -in, 0, in, 0, concrete(90), true);
        lay(surface, -edge, 0.02f, edge, 0.02f, a.tag, true);
    }
    for (const int side : {-1, 1}) {
        if (a.rail[side > 0] <= 0 || b.rail[side > 0] <= 0) continue;
        lay(stone, side * out, a.raised && b.raised ? -THICK : 0, side * out, RAIL_HEIGHT, concrete(75), false);
        lay(stone, side * in, 0, side * in, RAIL_HEIGHT, concrete(120 + a.pale), false);
        lay(stone, side * in, RAIL_HEIGHT, side * out, RAIL_HEIGHT, concrete(210 + a.pale / 2), true);
    }
}

static void buildPillar(MeshBuilder& mesh, Vec2 foot, double bottom, double top, double half) {
    const Vector2 corners[] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (int i = 0; i < 4; i++) {
        const Vector2 p = corners[i], q = corners[(i + 1) % 4], out = {(p.x + q.x) / 2, (p.y + q.y) / 2};
        const auto put = [&](Vector2 c, double y) {
            mesh.vertex({(float)(foot.x + c.x * half), (float)y, (float)(foot.z + c.y * half)}, concrete(out.x ? 60 : 85), {0, (float)y + 2}, {out.x, 0, out.y});
        };
        put(p, bottom), put(q, bottom), put(q, top);
        put(p, bottom), put(q, top), put(p, top);
    }
}

// Bridges and rails, with pillars to hold them up.
static void buildBridges(MeshBuilder& stone, MeshBuilder& surface, const Land& land, const Track& track, const Road& road) {
    const auto slice = [&](const RoadPoint& p) {
        Place place = track.place(p.centre, std::min(p.index, track.wayOf(p.index).last - 1));
        place.dir = p.dir;
        return Slice{frameOf(place, std::atan2(p.dir.z, p.dir.x)), p.along, {p.rail[0], p.rail[1]}, p.bridge, tag::road(p), p.wild() ? 90 : 0};
    };
    double nextPillar = 0;
    for (size_t i = 1; i + 1 < road.size(); i++) {
        const RoadPoint& p = road[i];
        if (p.tunnel || (p.rail[0] <= 0 && p.rail[1] <= 0)) continue;
        const Slice here = slice(p);
        buildBridge(stone, surface, here, slice(road[i + 1]), p.edge);
        if (!p.bridge || p.along < nextPillar) continue;
        nextPillar = p.along + 26;
        for (const int side : {-1, 1}) {
            if (p.bend * side >= tag::SWEEP) continue;     // not inside a bend, where they would hide the way ahead
            const Vector3 top = here.road.at(0, side * (here.rail[side > 0] + 0.9), -0.3);
            const Vec2 foot = {top.x, top.z};
            const double ground = land.heightAt(foot);
            // Never on a road, nor where the lowest turn of a spiral already has one.
            if (top.y - ground > 3 && distanceToRoad(track, foot) > track.halfWidth + KERB_WIDTH + 1.4) buildPillar(stone, foot, ground - 1, top.y, 0.7);
        }
    }
}

Vector3 TrainLine::at(double metres) const {
    size_t i = 1;
    while (i + 1 < along.size() && along[i] < metres) i++;
    return Vector3Lerp(points[i - 1], points[i], (float)((metres - along[i - 1]) / (along[i] - along[i - 1])));
}

// The viaduct that a train line runs on, or a low bank where the ground is close.
static void buildTrainLine(MeshBuilder& mesh, const World& world, const Track& track, const TrainLine& line) {
    constexpr float HALF = 2.7f, DEEP = 1.3f, WALL = 0.5f;
    const auto slice = [&](double along) {
        const Vector3 p = line.at(along), q = Vector3Subtract(line.at(along + 1), line.at(along - 1));
        const Vec2 dir = {q.x / std::hypot(q.x, q.z), q.z / std::hypot(q.x, q.z)};
        return Slice{frameOf({p.x, p.y, p.z, dir}, std::atan2(dir.z, dir.x)), along};
    };
    double nextPillar = 12;
    for (double along = 0; along < line.length(); along += 8) {
        const Slice a = slice(along), b = slice(std::fmin(along + 8, line.length()));
        const double under = a.road.pos.y - world.land.heightAt({a.road.pos.x, a.road.pos.z});
        const float deep = under < 5 ? (float)std::fmax(under + 2, DEEP) : DEEP;
        layStrip(mesh, a, b, {-HALF, 0}, {HALF, 0}, concrete(40), true);
        layStrip(mesh, a, b, {-HALF, -DEEP}, {HALF, -DEEP}, concrete(35), true);
        for (const float side : {-1.0f, 1.0f}) {
            layStrip(mesh, a, b, {side * HALF, -deep}, {side * HALF, WALL}, concrete(95), false);
            layStrip(mesh, a, b, {side * HALF, WALL}, {side * (HALF - 0.3f), WALL}, concrete(190), true);
        }
        if (along < nextPillar || under < 5) continue;
        const Vec2 foot = {a.road.pos.x, a.road.pos.z};
        if (distanceToRoad(track, foot) < track.halfWidth + KERB_WIDTH + 2) continue;   // the next cut will do
        buildPillar(mesh, foot, a.road.pos.y - under - 3, a.road.pos.y - 1, 1);
        nextPillar = along + 24;
    }
}

// A chequered line along z, built at the origin.
static void buildLine(Mesh& line, double half, int rows, Color a, Color b) {
    MeshBuilder mesh;
    const int squares = 2 * (int)half;
    const float size = (float)(2 * half / squares), front = -rows / 2.0f;
    for (int i = 0; i < squares; i++)
        for (int row = 0; row < rows; row++) {
            const float x = front + row, z = (float)-half + i * size;
            mesh.face({{x, 0, z}, {x + 1, 0, z}, {x + 1, 0, z + size}, {x, 0, z + size}}, (i + row) % 2 ? a : b);
        }
    mesh.upload(line);
}

// --------------------------------------------------------------------- scenery

// Whether something this wide would hide any of the next hundred metres of road
// from a driver. Nothing tall may, so every corner can be read early.
static bool blocksView(const std::vector<Road>& roads, Vec2 spot, double radius) {
    for (const Road& road : roads)
        for (size_t i = 0; i < road.size(); i += 3) {
            const Vec2 from = road[i].centre;
            if (std::hypot(spot.x - from.x, spot.z - from.z) > 110) continue;
            size_t ahead = i;
            for (const double metres : {25, 50, 75, 100}) {
                while (ahead + 1 < road.size() && road[ahead].along < road[i].along + metres) ahead++;
                if (ahead > i && distanceTo(spot, from, road[ahead].centre) < radius) return true;
            }
        }
    return false;
}

// Whether every road leaves so many metres of room between its kerb and this spot.
static bool clearOfRoads(const Track& track, Vec2 p, double metres) {
    return distanceToRoad(track, p) >= track.halfWidth + KERB_WIDTH + metres;
}

// Whether this spot is so far from every river and train line.
static bool clearOfPaths(const Track& track, Vec2 p, double train, double river) {
    for (const Path& path : track.paths)
        if (nearestOn(path, p).away < (path.kind == Path::TRAIN ? train : river)) return false;
    return true;
}

// What stands about on the pavement.
constexpr const Art* THINGS[] = {&art::CONE, &art::VENDING_RED, &art::BIN, &art::BIKE, &art::HOLO_GEM, &art::CRATES,
                                 &art::BARRIER, &art::STALL, &art::CONE, &art::VENDING_BLUE, &art::BIKE, &art::HOLO_HEART};
constexpr const Art* LITTER[] = {&art::CONE, &art::RUBBLE[0], &art::BARREL[0], &art::BIN, &art::BARRIER, &art::RUBBLE[1], &art::CRATES, &art::BARREL[0], &art::BIKE, &art::RUBBLE[0]};
constexpr double PAVEMENT_WIDTH = 7;    // from the kerb to the nearest wall

// Stands a picture on the ground beside the road, unless it is in the way of something.
static void stand(World& world, const Track& track, const RoadPoint& p, double right, const Art& art, double metres, double clearance, bool flip = false, Vec2 facing = {}) {
    const Vec2 spot = p.beside(right);
    if (!clearOfRoads(track, spot, clearance) || !clearOfPaths(track, spot, 5, 30)) return;
    const double t = clamp((std::fabs(right) - p.edge - PAVEMENT_FLAT) / (PAVEMENT_END - PAVEMENT_FLAT), 0, 1);
    const double height = p.rail[right > 0] > 0 ? p.height + 0.6 : t > 0 ? p.height + (world.land.heightAt(spot) - p.height) * t : p.height;
    world.props.push_back({&art, at(spot, (float)height), metres, flip, facing, world.lamplight(spot)});
}

// Street lamps along a road, as the ground shader lights it.
static void placeLamps(World& world, const Track& track, const Road& road) {
    double next = std::ceil(road[0].along / LAMP_GAP) * LAMP_GAP;
    for (const RoadPoint& p : road) {
        while (next + 3 < p.along) next += LAMP_GAP;    // none beside the run-off
        if (p.along < next) continue;
        const int side = (int)(next / LAMP_GAP) % 2 ? -1 : 1;
        const double pole = std::fmax(p.edge + 1.3, p.rail[side > 0] + 0.6), middle = pole - art::LAMP_POLE;
        next += LAMP_GAP;
        if (!tag::hasLamps(p) || !clearOfRoads(track, p.beside(side * pole), pole - p.edge - 0.3)) continue;
        const float foot = (float)p.height;
        world.lamps.push_back({at(p.beside(side * middle), foot), at(p.beside(side * (middle - art::LAMP_HEAD)), foot + 7.4f), side, tag::isLit(p)});
    }
}

// Things beside the road, in order along it.
static void placeRoadside(World& world, const Track& track, const std::vector<Road>& roads, const Road& road) {
    double nextBoard = 0, nextMarker = 0, nextPlanter = 0;
    for (const RoadPoint& p : road) {
        bool parting = false;   // where a branch begins there is a sign already
        for (const Prop& prop : world.props) parting |= prop.art == &art::NOSE && std::hypot(prop.pos.x - p.centre.x, prop.pos.z - p.centre.z) < 24;
        // Arrow boards round the outside of tight corners, to be seen early. In a tunnel
        // the arrows are on its wall.
        if (std::fabs(p.bend) > 1.0 / 75 && p.along >= nextBoard && !parting) {
            const int outer = p.bend > 0 ? -1 : 1;
            const double rail = p.rail[outer > 0], out = rail > 0 ? rail + 0.8 : p.edge + 4.5;
            if (p.tunnel) {
                const art::Sign& sign = art::ARROWS[outer < 0];
                const double wall = outer * (tunnelHalf(p) - 0.2), ahead = sign.art.metres * sign.art.w / sign.art.h, aside = p.bend * ahead * ahead / 2;
                const Vec2 from = p.beside(wall), to = {from.x + p.dir.x * ahead - p.dir.z * aside, from.z + p.dir.z * ahead + p.dir.x * aside};
                world.hangings.push_back({&sign, outer < 0 ? from : to, outer < 0 ? to : from, p.height + 1.2, sign.art.metres});
            } else stand(world, track, p, outer * out, art::BOARD, art::BOARD.metres, out - p.edge - 1, p.bend < 0, p.dir);
            nextBoard = p.along + (rail > 0 ? 18 : 9);
        }
        if (p.raised()) continue;
        const bool forest = p.scenery == Scenery::FOREST, ruins = p.scenery == Scenery::RUINS, open[2] = {p.rail[0] <= 0, p.rail[1] <= 0};
        // Markers in step with the stripes. They stream past and show the edge.
        if (p.along >= nextMarker && (open[0] || open[1])) {
            for (const int side : {-1, 1}) if (open[side > 0]) stand(world, track, p, side * (p.edge + 1.1), art::MARKER, art::MARKER.metres, 0.9);
            nextMarker = (std::floor(p.along / 16) + 1) * 16;
        }
        if (p.wild() || !open[0] || !open[1]) continue;
        if ((forest || p.scenery == Scenery::PLAZA) && p.along >= nextPlanter) {
            nextPlanter = p.along + (forest ? 26 : 18);
            for (const int side : {-1, 1}) {
                const Art& art = forest ? art::STONE_LANTERN : art::PLANTER;
                if (forest || !blocksView(roads, p.beside(side * (p.edge + 5)), 3)) stand(world, track, p, side * (p.edge + (forest ? 3 : 5)), art, art.metres, 2);
            }
        }
        // Small things near the kerb, tall ones against the wall.
        for (const int side : {-1, 1}) {
            const uint32_t n = scramble((uint32_t)p.index * 2 + (side > 0));
            if (n % 100 >= (forest || ruins ? 26 : 16)) continue;
            const Art& thing = forest ? art::BUSHES[n >> 8 & 1] : ruins ? *LITTER[(n >> 8) % std::size(LITTER)] : *THINGS[(n >> 8) % std::size(THINGS)];
            const bool tall = thing.metres > 2;
            const double out = tall ? PAVEMENT_WIDTH - 1.6 : std::fmax(2, thing.metres * thing.w / thing.h / 2 + 0.7) + (n >> 16) % 30 / 10.0;
            if (!tall || !blocksView(roads, p.beside(side * (p.edge + out)), 3)) stand(world, track, p, side * (p.edge + out), thing, thing.metres, tall ? 3 : 1.8, n >> 30 & 1);
        }
    }
}

// Whether a side of the street is open here: a whole stretch now and then, and gaps
// between the houses everywhere, so that there is always something to see beyond.
static bool isOpen(const RoadPoint& p, int side) {
    const uint32_t stretch = scramble(700 + (uint32_t)(p.along / 190)) % 5;     // 0 left, 1 right, 2 both
    if (stretch == 2 || stretch == (side > 0)) return true;
    return scramble(900 + 2 * (uint32_t)(p.along / 48) + (side > 0)) % 100 < 30;
}

// Rows of buildings follow the road, taller the further out they are.
static void placeBuildings(World& world, const Track& track, const std::vector<Road>& roads) {
    constexpr struct { double out; int floors, more; } ROWS[] = {{PAVEMENT_WIDTH + art::BUILDING_WIDTH / 2, 3, 4}, {36, 5, 8}, {62, 10, 10}, {105, 14, 12}};
    uint32_t seed = 0;
    const art::Front* last[2] = {};
    for (int row = 0; row < (int)std::size(ROWS); row++)
        for (const Road& road : roads)
            for (const RoadPoint& p : road)
                for (const int side : {-1, 1}) {
                    if (p.wild() || p.scenery == Scenery::FOREST || (row < 2 && (p.scenery == Scenery::PLAZA || isOpen(p, side)))) continue;
                    const Vec2 centre = p.beside(side * (p.edge + ROWS[row].out));
                    const bool ruins = p.scenery == Scenery::RUINS;
                    bool taken = false;
                    if (ruins) for (const Prop& prop : world.props) taken |= isFish(prop) && std::hypot(prop.pos.x - centre.x, prop.pos.z - centre.z) < 24;
                    for (const Building& other : world.buildings)
                        taken |= std::hypot(other.centre.x - centre.x, other.centre.z - centre.z) < art::BUILDING_WIDTH * (row < 2 ? 1.18 : 1.7);
                    if (taken || world.land.grassAt(centre) > 0.4) continue;
                    if (!clearOfRoads(track, centre, row < 2 ? ROWS[0].out - 0.5 : 30) || blocksView(roads, centre, art::BUILDING_WIDTH * 0.8)) continue;
                    if (!clearOfPaths(track, centre, 16, RIVER_WIDTH + 22)) continue;
                    const uint32_t n = scramble(++seed);
                    const auto& fronts = ruins ? art::RUINS : art::FRONTS;
                    const art::Front* front = &fronts[(n >> 16) % std::size(fronts)];
                    if (front == last[side > 0]) front = &fronts[(n >> 16 ^ 1) % std::size(fronts)];      // not the same as its neighbour
                    last[side > 0] = front;
                    const int floors = ROWS[row].floors + (n >> 8) % (ROWS[row].more + 1) + (ruins && row > 1 ? (n >> 20) % 12 : 0);
                    const double foot = world.land.heightAt(centre) + 0.3;
                    double base = foot;
                    for (const double u : {-1, 1})
                        for (const double v : {-1, 1}) {
                            const double half = art::BUILDING_WIDTH / 2, x = half * u, z = half * v;
                            base = std::fmin(base, world.land.heightAt({centre.x + p.dir.x * x - p.dir.z * z, centre.z + p.dir.z * x + p.dir.x * z}));
                        }
                    world.buildings.push_back({front, centre, p.dir, side, row, floors * art::FLOOR_HEIGHT, foot, base, ruins});
                    if (ruins && floors > 24 && n >> 25 & 1) world.beacons.push_back(at(centre, (float)(foot + floors * art::FLOOR_HEIGHT + 5)));
                }
}

// What was left behind in the streets of the abandoned city, wherever its houses leave room.
static void strewWrecks(World& world, const Track& track, const std::vector<Road>& roads) {
    double next = 0;
    for (const RoadPoint& p : roads[0]) {
        if (p.along < next || p.scenery != Scenery::RUINS || p.raised()) continue;
        const uint32_t n = scramble(80000 + (uint32_t)p.index);
        const Art& art = (n >> 4) % 7 ? art::WRECKS[(n >> 8) % 3] : art::BUS;
        const double wide = art.metres * art.w / art.h, right = (n & 1 ? 1 : -1) * (p.edge + wide / 2 + 1 + (n >> 12) % 50 / 10.0);
        const Vec2 spot = p.beside(right);
        bool taken = art.metres > 2 && blocksView(roads, spot, wide / 2);
        for (const Building& b : world.buildings) taken |= std::hypot(b.centre.x - spot.x, b.centre.z - spot.z) < (art::BUILDING_WIDTH + wide) / 2;
        for (const Prop& prop : world.props) taken |= std::hypot(prop.pos.x - spot.x, prop.pos.z - spot.z) < wide / 2 + 1.5;
        if (taken) continue;
        stand(world, track, p, right, art, art.metres, wide / 2 + 0.6, n >> 30 & 1);
        next = p.along + 28;
    }
}

// Woods, and a few trees where the city leaves room for them.
static void placeTrees(World& world, const Track& track, const std::vector<Road>& roads) {
    constexpr double OUT[] = {8, 14, 21, 30, 41, 54, 70, 90, 115};
    double next = 0;
    uint32_t seed = 5000;
    for (const RoadPoint& p : roads[0]) {
        if (p.along < next || p.wild()) continue;
        next = p.along + 7;
        for (const int side : {-1, 1}) {
            for (const double out : OUT) {
                const uint32_t n = scramble(++seed);
                const bool woods = world.land.grassAt(p.beside(side * (p.edge + out))) > 0.5;     // also beside a bridge
                if (!woods && (p.scenery == Scenery::CITY || p.scenery == Scenery::RUINS) && !isOpen(p, side)) continue;
                if (n % 100 >= (woods ? 78 : out < 12 || out > 45 ? 0 : 22)) continue;
                const Vec2 spot = p.beside(side * (p.edge + out + (n >> 7) % 50 / 10.0));
                if ((world.land.grassAt(spot) > 0.5) != woods || !clearOfRoads(track, spot, 6.5)) continue;
                bool hidden = !clearOfPaths(track, spot, 7, RIVER_WIDTH + 6) || (out < 60 && blocksView(roads, spot, 3));
                if (!woods) for (const Building& b : world.buildings) hidden |= std::hypot(b.centre.x - spot.x, b.centre.z - spot.z) < art::BUILDING_WIDTH * 0.75;
                if (hidden) continue;
                const int kind = (n >> 13) % 100, which = n >> 21 & 1;
                const Art& art = kind < (out < 25 ? 14 : 5) ? art::BLOSSOMS[which] : kind < (woods ? 38 : 100) ? art::BROADS[which] : art::PINES[(n >> 21) % 3];
                const double metres = art.metres * (0.8 + (n >> 23) % 60 / 100.0);
                world.props.push_back({&art, at(spot, (float)world.land.heightAt(spot) - 0.2f), metres, (bool)(n >> 30 & 1), {}, world.lamplight(spot)});
            }
            if (p.scenery == Scenery::FOREST && p.rail[side > 0] <= 0 && !track.snow) {
                const uint32_t n = scramble(++seed);
                const Vec2 spot = p.beside(side * (p.edge + 3 + n % 9));
                world.fireflies.push_back(at(spot, (float)(p.height + 0.8 + (n >> 8) % 25 / 10.0)));
            }
        }
    }
}

// The deep woods: nothing but trees, dark and close to the road. In the snow more of them are
// of the kind that has branches down to the ground.
static void growWoods(World& world, const Track& track, const std::vector<Road>& roads) {
    constexpr double OUT[] = {6, 10, 15, 21, 28, 37, 48, 62, 80, 102};
    uint32_t seed = 20000;
    for (const Road& road : roads) {
        double next = 0;
        for (const RoadPoint& p : road) {
            if (p.along < next || p.scenery != Scenery::WOODS) continue;
            next = p.along + 6;
            for (const int side : {-1, 1}) {
                for (const double out : OUT) {
                    const uint32_t n = scramble(++seed);
                    if (n % 100 >= 84) continue;
                    const double right = side * (p.edge + out + (n >> 7) % 40 / 40.0 * out * 0.3);
                    const double ahead = (n >> 13) % 60 / 10.0 - 3;
                    const Vec2 beside = p.beside(right), spot = {beside.x + p.dir.x * ahead, beside.z + p.dir.z * ahead};
                    int nearest = 0;
                    const double road = distanceToRoad(track, spot, &nearest) - track.halfWidth - KERB_WIDTH;
                    if (road < 4.5 || world.land.grassAt(spot) < 0.5 || inlandOf(track, spot) < 25) continue;
                    const int kind = (n >> 19) % 100;
                    const Art& art = kind < (track.snow ? 45 : 86) ? art::TALL_PINES[kind % 3] : art::PINES[kind % 3];
                    const double metres = art.metres * (0.85 + (n >> 21) % 45 / 100.0);
                    if (out < 60 && blocksView(roads, spot, 0.3 * metres * art.w / art.h)) continue;
                    const double foot = track.bridge[nearest] ? world.land.heightAt(spot) : world.floorAt(track, spot, nearest);
                    world.props.push_back({&art, at(spot, (float)foot - 0.2f), metres, (bool)(n >> 30 & 1), {}, {}, track.bridge[nearest] ? 0.9 : 1 - 0.45 * clamp((road - 5) / 22, 0, 1)});
                }
                const uint32_t n = scramble(++seed);
                if (n % 3 == 0 && !p.raised() && !track.snow) world.fireflies.push_back(at(p.beside(side * (p.edge + 3 + n % 11)), (float)(p.height + 0.8 + (n >> 8) % 30 / 10.0)));
                if (n % 5 < 4 && !p.raised()) stand(world, track, p, side * (p.edge + 2.2 + (n >> 13) % 35 / 10.0), art::FERNS[n >> 11 & 1], art::FERNS[0].metres * (0.8 + (n >> 18) % 40 / 100.0), 1.8, n >> 30 & 1);
            }
        }
    }
}

// Pines on top of the rocks and on the mountains, where they are not too steep.
static void growMountains(World& world, const Track& track, const Road& road, const std::vector<Vector3>& ledges) {
    uint32_t seed = 40000;
    const auto grow = [&](Vector3 foot, uint32_t n) {
        const Art& art = art::PINES[(n >> 9) % 3];
        world.props.push_back({&art, foot, art.metres * (0.55 + (n >> 12) % 50 / 100.0), (bool)(n >> 30 & 1), {}, {}});
    };
    for (const Vector3 ledge : ledges) if (const uint32_t n = scramble(++seed); n % 100 < 24) grow(ledge, n);
    double next = 0;
    for (const RoadPoint& p : road) {
        if (p.along < next || p.scenery != Scenery::MOUNTAIN) continue;
        next = p.along + 11;
        for (const int side : {-1, 1})
            for (const double out : {48, 66, 88, 115, 150}) {
                const uint32_t n = scramble(++seed);
                const Vec2 spot = p.beside(side * (p.edge + out + n % 20));
                const double height = world.land.heightAt(spot), steep = std::fabs(world.land.heightAt({spot.x + 4, spot.z}) - height) + std::fabs(world.land.heightAt({spot.x, spot.z + 4}) - height);
                if ((n >> 7) % 100 < 55 && steep < 3.4 && inlandOf(track, spot) > 12 && clearOfRoads(track, spot, 46)) grow(at(spot, (float)height - 0.3f), n);
            }
    }
}

// Fish of light above the squares. In the abandoned city a few of them are still there.
static void floatFish(World& world, const Track& track, const std::vector<Road>& roads) {
    double next = 0;
    int count = 0;
    for (const RoadPoint& p : roads[0]) {
        const bool ruins = p.scenery == Scenery::RUINS;
        if ((p.scenery != Scenery::PLAZA && !ruins) || p.rail[0] > 0 || p.along < next) continue;
        for (const int side : {count % 2 ? 1 : -1, count % 2 ? -1 : 1}) {
            const Vec2 spot = p.beside(side * (p.edge + 27));
            if (!clearOfRoads(track, spot, 20) || blocksView(roads, spot, 12) || !clearOfPaths(track, spot, 14, 0)) continue;
            const Art& art = art::KOI[count++ % 2];
            world.props.push_back({&art, at(spot, (float)(p.height + 5)), art.metres, side > 0, {}, {}, 1, ruins ? FAILING : WORKING});
            next = p.along + (ruins ? 330 : 110);
            break;
        }
    }
}

// Boats on the rivers, unless they are frozen, ships out at sea and a lighthouse on every island.
static void placeSights(World& world, const Track& track, const std::vector<Road>& roads) {
    for (const Path& path : track.paths) {
        if (path.kind != Path::RIVER || track.snow) continue;
        for (size_t i = 1; i < path.points.size(); i += 2) {
            const auto& [pos, height] = path.points[i];
            if (!clearOfRoads(track, pos, 12) || distanceToRoad(track, pos) > 260) continue;
            world.props.push_back({&art::BOAT, at({pos.x + (i % 4 ? 7 : -7), pos.z}, (float)height - 0.3f), art::BOAT.metres, i % 4 == 1, {}, {}});
        }
    }
    for (const Path& path : track.paths) {
        if (!isIsland(path)) continue;
        Vec2 middle;
        for (size_t i = 1; i < path.points.size(); i++) middle.x += path.points[i].pos.x / (path.points.size() - 1), middle.z += path.points[i].pos.z / (path.points.size() - 1);
        world.props.push_back({&art::LIGHTHOUSE, at(middle, (float)world.land.heightAt(middle) - 0.5f), art::LIGHTHOUSE.metres, false, {}, {}});
    }
    double next = 60;
    for (const RoadPoint& p : roads[0]) {
        if (p.along < next || p.tunnel) continue;
        const uint32_t n = scramble(60000 + (uint32_t)p.index);
        const Vec2 spot = p.beside((n & 1 ? 1 : -1) * (150.0 + (n >> 4) % 330));
        if (inlandOf(track, spot) > -70 || !clearOfRoads(track, spot, 125)) continue;
        bool crowded = false;
        for (const Prop& prop : world.props) crowded |= prop.art == &art::SHIP && std::hypot(prop.pos.x - spot.x, prop.pos.z - spot.z) < 170;
        if (crowded) continue;
        world.props.push_back({&art::SHIP, at(spot, (float)(world.land.sea() - 0.8)), art::SHIP.metres, (bool)(n >> 30 & 1), {}, {}});
        next = p.along + 90;
    }
}

// Whether a sign still shines.
static Power powerOf(uint32_t n, bool abandoned) { return !abandoned || n % 100 < 5 ? WORKING : n % 100 < 24 ? FAILING : DEAD; }

// Lanterns and walkways across the street, where there is a building on each side to
// hold them, and rows of torii in the woods. None with a gate or a bridge close by.
static void hangOverRoad(World& world, const Track& track, const Road& road) {
    double next = 50;
    int count = 0;
    for (const RoadPoint& p : road) {
        if (p.along < next || p.wild() || std::fabs(p.bend) > 1.0 / 250) continue;
        const auto far = [&](Vec2 q, double metres) { return std::hypot(q.x - p.centre.x, q.z - p.centre.z) > metres; };
        bool clear = true;
        for (const RoadPoint& other : road) clear &= !other.bridge || far(other.centre, 45);
        for (const Gate& gate : track.gates) clear &= far(gate.centre, 30);
        clear &= clearOfPaths(track, p.centre, 30, 0);
        if (!clear || p.rail[0] > 0 || p.rail[1] > 0) continue;
        if (p.scenery == Scenery::FOREST) {
            const double half = (p.edge + 1.3) / art::TORII_INSIDE, metres = 2 * half * art::TORII.art.h / art::TORII.art.w;
            if (distanceToRoad(track, p.beside(half)) < half - 1 || distanceToRoad(track, p.beside(-half)) < half - 1) continue;
            world.hangings.push_back({&art::TORII, p.beside(-half), p.beside(half), p.height - 0.1, metres});
            next = p.along + (++count % 3 ? 13 : 100);      // they come in threes
            continue;
        }
        Building* ends[2] = {};
        for (Building& b : world.buildings) {
            const double x = b.centre.x - p.centre.x, z = b.centre.z - p.centre.z;
            if (b.row == 0 && std::fabs(x * p.dir.x + z * p.dir.z) < 6 && std::hypot(x, z) < p.edge + 20) ends[b.side > 0] = &b;
        }
        if (!ends[0] || !ends[1]) continue;
        const bool bridge = ++count % 3 == 0;
        if (bridge) for (Building* end : ends) end->height = std::fmax(end->height, std::ceil((p.height + 20 - end->foot) / art::FLOOR_HEIGHT) * art::FLOOR_HEIGHT);
        const art::Sign& sign = bridge ? art::BRIDGE : art::LANTERNS;
        world.hangings.push_back({&sign, p.beside(-p.edge - PAVEMENT_WIDTH), p.beside(p.edge + PAVEMENT_WIDTH), p.height + (bridge ? 13.5 : 8.5), sign.art.metres, powerOf(scramble(70000 + (uint32_t)count), ends[0]->abandoned)});
        next = p.along + 110;
    }
}

// A sign above the road, on a post at each side.
static void spanRoad(World& world, const RoadPoint& p, const art::Sign& sign) {
    const double half = std::fmax(p.edge + 2.4, p.rail[1] + 0.6), tall = 2 * half * sign.art.h / sign.art.w;
    world.hangings.push_back({&sign, p.beside(-half), p.beside(half), p.height + 8, tall});
    for (const int side : {-1, 1}) world.props.push_back({&art::GANTRY, at(p.beside(side * half), (float)p.height), 8.2 + tall, side > 0, {}, world.lamplight(p.beside(side * half))});
}

// Tells of a branch before it comes: a sign above the road with both ways on it, and a
// board with an arrow each way where they part.
static void announceBranch(World& world, const Track& track, const Road& road, const Road& branch) {
    const Way& way = track.wayOf(branch[0].index);
    size_t before = (size_t)way.from;
    while (before > 1 && road[before].along > road[way.from].along - 62) before--;
    const RoadPoint& p = road[before];
    const Vec2 a = branch[0].centre, b = branch[branch.size() / 2].centre, dir = branch[0].dir;
    const bool left = (b.z - a.z) * dir.x < (b.x - a.x) * dir.z;
    spanRoad(world, p, way.dirt ? art::SIGN_TRAIL : art::SIGN_TUNNEL);
    // The first spot between the two roads with room for it.
    for (const RoadPoint& q : branch) {
        const double right = (left ? 1 : -1) * (q.edge + 2.2);
        const Vec2 spot = q.beside(right);
        if (!clearOfRoads(track, spot, 2)) continue;
        world.props.push_back({&art::NOSE, at(spot, (float)q.height), art::NOSE.metres, false, {}, world.lamplight(spot)});
        break;
    }
}

// Two towers with cables, so far before and after one point of a bridge.
static void hangBridge(World& world, MeshBuilder& mesh, const Road& road, size_t middle, double away) {
    for (const double from : {-away, away}) {
        size_t k = middle;
        while (k && k + 1 < road.size() && std::fabs(road[k].along - road[middle].along) < away) k += from < 0 ? -1 : 1;
        const RoadPoint& p = road[k];
        if (!p.bridge) continue;
        const double half = (p.rail[0] + 0.8) / art::PYLON_INSIDE, metres = 2 * half * art::PYLON.art.h / art::PYLON.art.w;
        world.hangings.push_back({&art::PYLON, p.beside(-half), p.beside(half), p.height - 1, metres});
        for (const int side : {-1, 1})
            for (const int step : {-1, 1})
                for (int n = 1; n <= 4; n++) {
                    size_t q = k;
                    while (q && q + 1 < road.size() && std::fabs(road[q].along - p.along) < n * 8.5) q += step;
                    if (road[q].rail[0] <= 0) continue;
                    const Vector3 top = at(p.beside(side * half * art::PYLON_TOP), (float)(p.height + metres * (0.98 - 0.04 * (4 - n)))), foot = at(road[q].beside(side * road[q].rail[0]), (float)road[q].height + 0.8f);
                    const Vector3 up = {0, 0.32f, 0};
                    for (const Vector3 v : {top, foot, Vector3Add(foot, up), top, Vector3Add(foot, up), Vector3Add(top, up)}) mesh.vertex(v, concrete(255), {0, 2}, {(float)-p.dir.z, 0, (float)p.dir.x});
                }
    }
}

// The bridges over a river, and the long ones over an arm of the sea.
static void hangBridges(World& world, MeshBuilder& mesh, const Track& track, const Road& road) {
    for (const Path& path : track.paths) {
        if (path.kind != Path::RIVER) continue;
        const auto away = [&](const RoadPoint& p) { return nearestOn(path, p.centre).away; };
        for (size_t i = 1; i + 1 < road.size(); i++)
            if (road[i].bridge && away(road[i]) <= 4 && away(road[i]) <= away(road[i - 1]) && away(road[i]) < away(road[i + 1])) hangBridge(world, mesh, road, i, 32);
    }
    for (size_t i = 1; i + 1 < road.size(); i++) {
        if (!road[i].bridge) continue;
        const size_t first = i;
        while (i + 1 < road.size() && road[i + 1].bridge) i++;
        const size_t middle = (first + i) / 2;
        if (road[i].along - road[first].along > 150 && inlandOf(track, road[middle].centre) < 0) hangBridge(world, mesh, road, middle, 48);
    }
}

// Neon on the walls along the street, and screens on the roofs.
static void hangOnBuildings(World& world) {
    const Building* lastScreen = nullptr;
    uint32_t seed = 1000;
    for (const Building& b : world.buildings) {
        if (b.row) continue;
        const uint32_t n = scramble(++seed);
        const auto spot = [&](double along, double right) {
            return Vec2{b.centre.x + b.dir.x * along - b.dir.z * right, b.centre.z + b.dir.z * along + b.dir.x * right};
        };
        for (int k = 0; k < 2; k++) {
            const art::Sign& sign = art::BLADES[(n >> (4 + k * 6)) % std::size(art::BLADES)];
            const double bottom = 6.4 + (n >> (16 + k * 4)) % 12 / 4.0, wide = sign.art.metres * sign.art.w / sign.art.h;
            if ((n >> k) % 4 == 0 || bottom + sign.art.metres > b.height + 3) continue;
            const double along = k ? 4.5 : -4.5, wall = -b.side * art::BUILDING_WIDTH / 2, tip = wall - b.side * wide;
            world.hangings.push_back({&sign, spot(along, std::fmin(wall, tip)), spot(along, std::fmax(wall, tip)), b.foot + bottom, sign.art.metres, powerOf(n >> (9 + k * 7), b.abandoned)});
        }
        if (b.height > 15 || (lastScreen && std::hypot(b.centre.x - lastScreen->centre.x, b.centre.z - lastScreen->centre.z) < 70)) continue;
        const art::Sign& screen = art::SCREENS[(n >> 24) % std::size(art::SCREENS)];
        const double half = screen.art.metres * screen.art.w / screen.art.h / 2;
        world.hangings.push_back({&screen, spot(0, -half), spot(0, half), b.foot + b.height, screen.art.metres, powerOf(n >> 12, b.abandoned)});
        lastScreen = &b;
    }
}

Lamplight World::lamplight(Vec2 p) const {
    Lamplight total;
    for (const Lamp& lamp : lamps) {
        if (!lamp.lit) continue;
        const double near = 1 - std::hypot(p.x - lamp.head.x, p.z - lamp.head.z) / 14;
        if (near > 0) (lamp.side < 0 ? total.left : total.right) += near;
    }
    return {std::fmin(total.left, 1), std::fmin(total.right, 1)};
}

// ------------------------------------------------------------------------- map

static Texture2D drawMap(const World& world, const std::vector<Road>& roads, int width, int height) {
    Image image = GenImageColor(width, height, BLANK);
    // From start to finish, with bridges over what they cross and a branch thinner than the main road.
    constexpr Color DARK = rgb(0x213);
    struct Layer {
        bool high, main;
        int size;
        Color color;
    };
    for (const auto& [high, main, size, color] : {Layer{false, false, 3, DARK}, {false, true, 3, DARK}, {false, false, 1, rgb(0xFC6)}, {false, true, 2, rgb(0xFFF)}, {true, true, 3, DARK}, {true, true, 2, rgb(0xFFF)}})
        for (const Road& road : roads)
            for (size_t i = 1; i + 1 < road.size(); i++) {
                if ((&road == &roads[0]) != main || road[i].bridge != high) continue;
                const Vector2 spot = world.onMap(road[i].centre);
                ImageDrawRectangle(&image, (int)spot.x - (size == 3), (int)spot.y - (size == 3), size, size, color);
            }
    const Texture2D texture = LoadTextureFromImage(image);
    UnloadImage(image);
    return texture;
}

void World::build(const Track& track) {
    const std::vector<Road> roads = roadsOf(track);
    const Road& main = roads[0];
    const double gate = track.gates.back().halfWidth;
    props.clear(), buildings.clear(), hangings.clear(), lamps.clear(), trains.clear(), fireflies.clear(), tunnelLamps.clear(), beacons.clear();
    land.build(track, roads);
    for (const Path& path : track.paths) {
        if (path.kind != Path::TRAIN) continue;
        TrainLine line = {{}, {}, 38};
        for (const auto& [pos, height] : path.points) {
            line.points.push_back(at(pos, (float)height));
            line.along.push_back(line.along.empty() ? 0 : line.along.back() + Vector3Distance(line.points.back(), line.points[line.points.size() - 2]));
        }
        trains.push_back(line);
    }

    MeshBuilder made[GROUNDS];
    const auto surfaceOf = [&](const Road& road) -> MeshBuilder& { return made[road[0].dirt ? DIRT : TARMAC]; };
    std::vector<Vector3> ledges;
    for (const Road& road : roads) {
        if (&road == &main) layMainRoad(made[TARMAC], track, road);
        else layBranch(surfaceOf(road), track, road);
        layPavement(made[TOWN], made[WILD], land, track, road);
        for (const int side : {-1, 1}) layMountain(made[WILD], land, track, road, side, ledges);
        buildTunnels(made[STONE], made[WILD], land, road, tunnelLamps);
        buildBridges(made[STONE], surfaceOf(road), land, track, road);
    }
    land.lay(made[TOWN], made[WILD]);
    for (const Path& path : track.paths) {
        if (path.kind == Path::RIVER) layRiver(made[RIVER], path);
        if (path.kind == Path::SEA) laySea(made[SEA], path);
    }
    buildLine(startLine, track.halfWidth, 1, rgb(0xFFF), rgb(0xFFF));
    buildLine(checkpointLine, gate, 1, rgb(0xFFF), rgb(0xCCC));
    buildLine(finishLine, gate, 3, rgb(0xFFF), rgb(0x223));
    MeshBuilder ring;
    buildRing(ring, tunnelHalf(main[0]) - 0.1);
    ring.upload(checkpointRing);

    for (const Road& road : roads) placeLamps(*this, track, road);
    for (size_t i = 1; i < roads.size(); i++) announceBranch(*this, track, main, roads[i]);
    for (size_t i = 1; i < main.size(); i++)
        if (main[i].scenery == Scenery::RUINS && main[i - 1].scenery != Scenery::RUINS) spanRoad(*this, main[i], art::SIGN_CLOSED);
    for (const Road& road : roads) placeRoadside(*this, track, roads, road);
    floatFish(*this, track, roads);
    placeBuildings(*this, track, roads);
    strewWrecks(*this, track, roads);
    placeTrees(*this, track, roads);
    growWoods(*this, track, roads);
    growMountains(*this, track, main, ledges);
    placeSights(*this, track, roads);
    hangOverRoad(*this, track, main);
    hangOnBuildings(*this);
    hangBridges(*this, made[STONE], track, main);
    for (const TrainLine& line : trains) buildTrainLine(made[STONE], *this, track, line);
    for (int i = 0; i < GROUNDS; i++) made[i].upload(ground[i]);

    constexpr double MAP_SIZE = 112, BORDER = 3;
    Vec2 lo = track.line[0], hi = lo;
    for (const Vec2 p : track.line) {
        lo = {std::fmin(lo.x, p.x), std::fmin(lo.z, p.z)};
        hi = {std::fmax(hi.x, p.x), std::fmax(hi.z, p.z)};
    }
    mapScale = (MAP_SIZE - 2 * BORDER) / std::fmax(hi.x - lo.x, hi.z - lo.z);
    mapCorner = {lo.x - BORDER / mapScale, lo.z - BORDER / mapScale};
    if (map.id) UnloadTexture(map);
    map = drawMap(*this, roads, (int)std::ceil((hi.x - lo.x) * mapScale + 2 * BORDER), (int)std::ceil((hi.z - lo.z) * mapScale + 2 * BORDER));
}
