#include "world.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <tuple>

#include "maths.h"
#include "mesh.h"
#include "view.h"

static Vector3 at(Vec2 p, float y = 0) { return {(float)p.x, y, (float)p.z}; }

// ---------------------------------------------------------------------- ground

// Each vertex says what it belongs to. Red: 0 for open ground, half for the
// pavement along the road, full for road. Green: on road, full where the kerb is
// striped, and elsewhere how grassy it is. Blue: full for concrete, and green then
// says how light it is, or half for water.
constexpr Color ROAD = {255, 0, 0, 255}, ROAD_CORNER = {255, 255, 0, 255}, WATER = {0, 0, 128, 255};
static Color pavement(const RoadPoint& p) { return {128, (unsigned char)(p.scenery == Scenery::FOREST ? 255 : 0), 0, 255}; }
static Color concrete(int light) { return {0, (unsigned char)light, 255, 255}; }

constexpr double SWEEP = 1.0 / 130;     // bends from here on get a striped kerb

static void layRoads(MeshBuilder& mesh, const Land& land, const Track& track, const std::vector<RoadPoint>& road, double edge) {
    // How far the level pavement and the slope beyond it reach on each side. On the
    // inside of a tight bend they narrow so they cannot fold over, and where another
    // road is close they stop short of it.
    struct Reach {
        double flat, end;
    };
    std::vector<Reach> reach[2];
    for (const int side : {-1, 1})
        for (const RoadPoint& p : road) {
            const double inward = p.bend * side, most = inward > 0 ? 0.85 / inward - edge : 1e9;
            double end = PAVEMENT_END;
            while (end > 1 && distanceToRoad(track, p.beside(side * (edge + end))) < edge + end - 0.6) end -= 1.5;
            end = std::fmax(std::fmin(end, most), 0.6);
            reach[side > 0].push_back({std::fmin(PAVEMENT_FLAT, end * 0.7), end});
        }
    for (size_t i = 0; i + 1 < road.size(); i++) {
        const RoadPoint &a = road[i], &b = road[i + 1];
        if (a.bridge && b.bridge) continue;
        Vector3 normal = {0, 1, 0};
        const auto put = [&](const RoadPoint& p, double right, double height, Color color) { mesh.vertex(at(p.beside(right), (float)height), color, {(float)right, (float)p.along}, normal); };
        const auto lay = [&](double a0, double ay0, double a1, double ay1, double b0, double by0, double b1, double by1, Color ca, Color cb) {
            put(a, a0, ay0, ca), put(a, a1, ay1, ca), put(b, b1, by1, cb);
            put(a, a0, ay0, ca), put(b, b1, by1, cb), put(b, b0, by0, cb);
        };
        const Color color = std::fabs(a.bend) > SWEEP ? ROAD_CORNER : ROAD;
        lay(-edge, a.height, edge, a.height, -edge, b.height, edge, b.height, color, color);
        for (const int side : {-1, 1}) {
            const Reach &p = reach[side > 0][i], &q = reach[side > 0][i + 1];
            const auto foot = [&](const RoadPoint& point, double end) { return std::fmin(land.heightAt(point.beside(side * (edge + end))), point.height) - 0.15; };
            lay(side * edge, a.height, side * (edge + p.flat), a.height, side * edge, b.height, side * (edge + q.flat), b.height, pavement(a), pavement(b));
            const Vector3 out = Vector3Subtract(at(a.beside(side * (edge + p.end)), (float)foot(a, p.end)), at(a.beside(side * (edge + p.flat)), (float)a.height));
            const float level = std::hypot(out.x, out.z), slope = std::hypot(level, out.y);
            normal = {-out.x / level * out.y / slope, level / slope, -out.z / level * out.y / slope};
            lay(side * (edge + p.flat), a.height, side * (edge + p.end), foot(a, p.end), side * (edge + q.flat), b.height, side * (edge + q.end), foot(b, q.end), pavement(a), pavement(b));
        }
    }
}

double World::floorAt(const Track& track, Vec2 p, int segment) const {
    const double road = track.place(p, segment).y;
    if (track.railed(segment)) return road;
    const double out = std::fabs(track.beside(p, segment)) - track.halfWidth - KERB_WIDTH;
    const double t = clamp((out - PAVEMENT_FLAT) / (PAVEMENT_END - PAVEMENT_FLAT), 0, 1);
    return t > 0 ? road + (land.heightAt(p) - road) * t : road;
}

static void layWater(MeshBuilder& mesh, const Path& river) {
    constexpr double HALF = RIVER_WIDTH + 10;
    const auto& points = river.points;
    const auto bank = [&](size_t i, int side) {
        const Vec2 a = points[i ? i - 1 : 0].pos, b = points[std::min(i + 1, points.size() - 1)].pos;
        const double x = b.x - a.x, z = b.z - a.z, length = std::hypot(x, z);
        mesh.vertex(at({points[i].pos.x - z / length * HALF * side, points[i].pos.z + x / length * HALF * side}, (float)points[i].height), WATER);
    };
    for (size_t i = 0; i + 1 < points.size(); i++) {
        bank(i, -1), bank(i, 1), bank(i + 1, 1);
        bank(i, -1), bank(i + 1, 1), bank(i + 1, -1);
    }
}

// A cut across a bridge or a railed street.
struct Slice {
    Frame road;
    double along, rail;
    bool raised;
    bool corner = false;
};

// A strip between two cuts, from one line that runs along them to another. Each is so
// far to the right and so far up.
static void layStrip(MeshBuilder& mesh, const Slice& a, const Slice& b, Vector2 from, Vector2 to, Color color, bool flat) {
    const auto put = [&](const Slice& s, Vector2 p) { mesh.vertex(s.road.at(0, p.x, p.y), color, {p.x, (float)s.along}, flat ? s.road.up : s.road.right); };
    put(a, from), put(a, to), put(b, to);
    put(a, from), put(b, to), put(b, from);
}

constexpr float THICK = 0.9f, RAIL_HEIGHT = 0.9f, RAIL_WIDTH = 0.35f;

static void buildBridge(MeshBuilder& mesh, const Slice& a, const Slice& b, double edge) {
    // Whatever is past the kerb is measured from the rail, which is not the same at both cuts.
    const auto beyond = [&](const Slice& s, double x) { return (float)(std::fabs(x) > edge ? x + (x > 0 ? 1 : -1) * (s.rail - edge) : x); };
    const auto lay = [&](double x0, float y0, double x1, float y1, Color color, bool flat) {
        const auto put = [&](const Slice& s, double x, float y) { mesh.vertex(s.road.at(0, beyond(s, x), y), color, {(float)x, (float)s.along}, flat ? s.road.up : s.road.right); };
        put(a, x0, y0), put(a, x1, y1), put(b, x1, y1);
        put(a, x0, y0), put(b, x1, y1), put(b, x0, y0);
    };
    const double in = edge + 1e-3, out = in + RAIL_WIDTH;
    if (a.raised && b.raised) {
        lay(-out, -THICK, out, -THICK, concrete(45), true);
        lay(-in, 0, in, 0, concrete(90), true);
        lay(-edge, 0.02f, edge, 0.02f, a.corner ? ROAD_CORNER : ROAD, true);
    }
    for (const int side : {-1, 1}) {
        lay(side * out, a.raised && b.raised ? -THICK : 0, side * out, RAIL_HEIGHT, concrete(75), false);
        lay(side * in, 0, side * in, RAIL_HEIGHT, concrete(120), false);
        lay(side * in, RAIL_HEIGHT, side * out, RAIL_HEIGHT, concrete(210), true);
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
static void buildBridges(MeshBuilder& mesh, const Land& land, const Track& track, const std::vector<RoadPoint>& road, double edge) {
    const auto slice = [&](size_t k) {
        const RoadPoint& p = road[k];
        Place place = track.place(p.centre, (int)k);
        place.dir = p.dir;
        return Slice{frameOf(place, std::atan2(p.dir.z, p.dir.x)), p.along, p.rail, p.bridge, std::fabs(p.bend) > SWEEP};
    };
    double nextPillar = 0;
    for (size_t i = 1; i + 1 < road.size(); i++) {
        if (!track.railed((int)i)) continue;
        const Slice here = slice(i);
        buildBridge(mesh, here, slice(i + 1), edge);
        if (!road[i].bridge || road[i].along < nextPillar) continue;
        nextPillar = road[i].along + 26;
        for (const int side : {-1, 1}) {
            if (road[i].bend * side >= SWEEP) continue;     // not inside a bend, where they would hide the way ahead
            const Vector3 top = here.road.at(0, side * (here.rail + 0.9), -0.3);
            const Vec2 foot = {top.x, top.z};
            const double ground = land.heightAt(foot);
            // Never on a road, nor where the lowest turn of a spiral already has one.
            if (top.y - ground > 3 && distanceToRoad(track, foot) > edge + 1.4) buildPillar(mesh, foot, ground - 1, top.y, 0.7);
        }
    }
}

Vector3 TrainLine::at(double metres) const {
    size_t i = 1;
    while (i + 1 < along.size() && along[i] < metres) i++;
    return Vector3Lerp(points[i - 1], points[i], (float)((metres - along[i - 1]) / (along[i] - along[i - 1])));
}

// The viaduct that a train line runs on, or a low bank where the ground is close.
static void buildTrainLine(MeshBuilder& mesh, const World& world, const Track& track, const TrainLine& line, double edge) {
    constexpr float HALF = 2.7f, DEEP = 1.3f, WALL = 0.5f;
    const auto slice = [&](double along) {
        const Vector3 p = line.at(along), q = Vector3Subtract(line.at(along + 1), line.at(along - 1));
        const Vec2 dir = {q.x / std::hypot(q.x, q.z), q.z / std::hypot(q.x, q.z)};
        return Slice{frameOf({p.x, p.y, p.z, dir}, std::atan2(dir.z, dir.x)), along, 0, true};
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
        if (distanceToRoad(track, foot) < edge + 2) continue;   // the next cut will do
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

// The same numbers for everyone, so the scenery is part of the track.
static uint32_t scramble(uint32_t n) {
    n = (n ^ n >> 16) * 0x45d9f3bu;
    n = (n ^ n >> 16) * 0x45d9f3bu;
    return n ^ n >> 16;
}

static double distanceTo(Vec2 p, Vec2 a, Vec2 b) {    // the line between a and b
    const double x = b.x - a.x, z = b.z - a.z;
    const double t = std::fmax(0, std::fmin(1, ((p.x - a.x) * x + (p.z - a.z) * z) / (x * x + z * z)));
    return std::hypot(p.x - a.x - x * t, p.z - a.z - z * t);
}

// Whether something this wide would hide any of the next hundred metres of road
// from a driver. Nothing tall may, so every corner can be read early.
static bool blocksView(const std::vector<RoadPoint>& road, Vec2 spot, double radius) {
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

// Whether this spot is so far from every river and train line.
static bool clearOfPaths(const Track& track, Vec2 p, double train, double river) {
    for (const Path& path : track.paths)
        if (nearestOn(path, p).away < (path.kind == Path::TRAIN ? train : river)) return false;
    return true;
}

// What stands about on the pavement.
constexpr const Art* THINGS[] = {&art::CONE, &art::VENDING_RED, &art::BIN, &art::BIKE, &art::HOLO_GEM, &art::CRATES,
                                 &art::BARRIER, &art::STALL, &art::CONE, &art::VENDING_BLUE, &art::BIKE, &art::HOLO_HEART};
constexpr double PAVEMENT_WIDTH = 7;    // from the kerb to the nearest wall

// Stands a picture on the ground beside the road, unless it is in the way of something.
static void stand(World& world, const Track& track, const RoadPoint& p, double right, const Art& art, double metres, double clearance, bool flip = false, Vec2 facing = {}) {
    const double edge = track.halfWidth + KERB_WIDTH, out = std::fabs(right) - edge;
    const Vec2 spot = p.beside(right);
    if (distanceToRoad(track, spot) < edge + clearance || !clearOfPaths(track, spot, 5, 30)) return;
    const double t = clamp((out - PAVEMENT_FLAT) / (PAVEMENT_END - PAVEMENT_FLAT), 0, 1);
    const double height = p.rail > 0 ? p.height + 0.6 : t > 0 ? p.height + (world.land.heightAt(spot) - p.height) * t : p.height;
    world.props.push_back({&art, at(spot, (float)height), metres, flip, facing, world.lamplight(spot)});
}

// Things beside the road, in order along it.
static void placeRoadside(World& world, const Track& track, const std::vector<RoadPoint>& road, double edge) {
    double nextLamp = 0, nextBoard = 0, nextMarker = 0, nextPlanter = 0;
    for (const RoadPoint& p : road) {
        while (nextLamp + 3 < p.along) nextLamp += LAMP_GAP;    // none beside the run-off
        if (p.along < nextLamp) continue;
        const int side = (int)(nextLamp / LAMP_GAP) % 2 ? -1 : 1;
        const double pole = std::fmax(edge + 1.3, p.rail + 0.6), middle = pole - art::LAMP_POLE;
        nextLamp += LAMP_GAP;
        if (distanceToRoad(track, p.beside(side * pole)) < pole - 0.3) continue;
        const float foot = (float)p.height;
        world.lamps.push_back({at(p.beside(side * middle), foot), at(p.beside(side * (middle - art::LAMP_HEAD)), foot + 7.4f), side});
    }
    for (size_t i = 0; i < road.size(); i++) {
        const RoadPoint& p = road[i];
        const bool woods = p.scenery == Scenery::FOREST;
        // Arrow boards round the outside of tight corners, to be seen early.
        if (std::fabs(p.bend) > 1.0 / 75 && p.along >= nextBoard) {
            const double out = p.rail > 0 ? p.rail + 0.8 : edge + 4.5;
            stand(world, track, p, p.bend > 0 ? -out : out, art::BOARD, art::BOARD.metres, out - edge - 1, p.bend < 0, p.dir);
            nextBoard = p.along + (p.rail > 0 ? 18 : 9);
        }
        if (p.rail > 0) continue;
        // Markers in step with the stripes. They stream past and show the edge.
        if (p.along >= nextMarker) {
            for (const int side : {-1, 1}) stand(world, track, p, side * (edge + 1.1), art::MARKER, art::MARKER.metres, 0.9);
            nextMarker = (std::floor(p.along / 16) + 1) * 16;
        }
        if (p.scenery != Scenery::CITY && p.along >= nextPlanter) {
            nextPlanter = p.along + (woods ? 26 : 18);
            for (const int side : {-1, 1}) {
                const Art& art = woods ? art::STONE_LANTERN : art::PLANTER;
                if (woods || !blocksView(road, p.beside(side * (edge + 5)), 3)) stand(world, track, p, side * (edge + (woods ? 3 : 5)), art, art.metres, 2);
            }
        }
        // Small things near the kerb, tall ones against the wall.
        for (const int side : {-1, 1}) {
            const uint32_t n = scramble((uint32_t)i * 2 + (side > 0));
            if (n % 100 >= (woods ? 26 : 16)) continue;
            const Art& thing = woods ? art::BUSHES[n >> 8 & 1] : *THINGS[(n >> 8) % std::size(THINGS)];
            const bool tall = thing.metres > 2;
            const double out = tall ? PAVEMENT_WIDTH - 1.6 : 2 + (n >> 16) % 30 / 10.0;
            if (!tall || !blocksView(road, p.beside(side * (edge + out)), 3)) stand(world, track, p, side * (edge + out), thing, thing.metres, tall ? 3 : 1.8, n >> 30 & 1);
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
static void placeBuildings(World& world, const Track& track, const std::vector<RoadPoint>& road, double edge) {
    constexpr struct { double out; int floors, more; } ROWS[] = {{PAVEMENT_WIDTH + art::BUILDING_WIDTH / 2, 3, 4}, {36, 5, 8}, {62, 10, 10}, {105, 14, 12}};
    uint32_t seed = 0;
    const art::Front* last[2] = {};
    for (int row = 0; row < (int)std::size(ROWS); row++)
        for (const RoadPoint& p : road)
            for (const int side : {-1, 1}) {
                if (p.scenery == Scenery::FOREST || (row < 2 && (p.scenery == Scenery::PLAZA || isOpen(p, side)))) continue;
                const Vec2 centre = p.beside(side * (edge + ROWS[row].out));
                bool taken = false;
                for (const Building& other : world.buildings)
                    taken |= std::hypot(other.centre.x - centre.x, other.centre.z - centre.z) < art::BUILDING_WIDTH * (row < 2 ? 1.18 : 1.7);
                if (taken || world.land.grassAt(centre) > 0.4) continue;
                if (distanceToRoad(track, centre) < edge + (row < 2 ? ROWS[0].out - 0.5 : 30) || blocksView(road, centre, art::BUILDING_WIDTH * 0.8)) continue;
                if (!clearOfPaths(track, centre, 16, RIVER_WIDTH + 22)) continue;
                const uint32_t n = scramble(++seed);
                const art::Front* front = &art::FRONTS[(n >> 16) % std::size(art::FRONTS)];
                if (front == last[side > 0]) front = &art::FRONTS[(n >> 16 ^ 1) % std::size(art::FRONTS)];      // not the same as its neighbour
                last[side > 0] = front;
                const int floors = ROWS[row].floors + (n >> 8) % (ROWS[row].more + 1);
                const double foot = world.land.heightAt(centre) + 0.3;
                double base = foot;
                for (const double u : {-1, 1})
                    for (const double v : {-1, 1}) {
                        const double half = art::BUILDING_WIDTH / 2, x = half * u, z = half * v;
                        base = std::fmin(base, world.land.heightAt({centre.x + p.dir.x * x - p.dir.z * z, centre.z + p.dir.z * x + p.dir.x * z}));
                    }
                world.buildings.push_back({front, centre, p.dir, side, row, floors * art::FLOOR_HEIGHT, foot, base});
            }
}

// Woods, and a few trees where the city leaves room for them.
static void placeTrees(World& world, const Track& track, const std::vector<RoadPoint>& road, double edge) {
    constexpr double OUT[] = {8, 14, 21, 30, 41, 54, 70, 90, 115};
    double next = 0;
    uint32_t seed = 5000;
    for (const RoadPoint& p : road) {
        if (p.along < next) continue;
        next = p.along + 7;
        for (const int side : {-1, 1}) {
            for (const double out : OUT) {
                const uint32_t n = scramble(++seed);
                const bool woods = world.land.grassAt(p.beside(side * (edge + out))) > 0.5;     // also beside a bridge
                if (!woods && p.scenery == Scenery::CITY && !isOpen(p, side)) continue;
                if (n % 100 >= (woods ? 78 : out < 12 || out > 45 ? 0 : 22)) continue;
                const Vec2 spot = p.beside(side * (edge + out + (n >> 7) % 50 / 10.0));
                if ((world.land.grassAt(spot) > 0.5) != woods || distanceToRoad(track, spot) < edge + 6.5) continue;
                bool hidden = !clearOfPaths(track, spot, 7, RIVER_WIDTH + 6) || (out < 60 && blocksView(road, spot, 3));
                if (!woods) for (const Building& b : world.buildings) hidden |= std::hypot(b.centre.x - spot.x, b.centre.z - spot.z) < art::BUILDING_WIDTH * 0.75;
                if (hidden) continue;
                const int kind = (n >> 13) % 100, which = n >> 21 & 1;
                const Art& art = kind < (out < 25 ? 14 : 5) ? art::BLOSSOMS[which] : kind < (woods ? 38 : 100) ? art::BROADS[which] : art::PINES[(n >> 21) % 3];
                const double metres = art.metres * (0.8 + (n >> 23) % 60 / 100.0);
                world.props.push_back({&art, at(spot, (float)world.land.heightAt(spot) - 0.2f), metres, (bool)(n >> 30 & 1), {}, world.lamplight(spot)});
            }
            if (p.scenery == Scenery::FOREST && p.rail == 0) {
                const uint32_t n = scramble(++seed);
                const Vec2 spot = p.beside(side * (edge + 3 + n % 9));
                world.fireflies.push_back(at(spot, (float)(p.height + 0.8 + (n >> 8) % 25 / 10.0)));
            }
        }
    }
}

// Fish of light above the squares, and boats on the rivers.
static void placeSights(World& world, const Track& track, const std::vector<RoadPoint>& road, double edge) {
    double next = 0;
    int count = 0;
    for (size_t i = 0; i < road.size(); i++) {
        const RoadPoint& p = road[i];
        if (p.scenery != Scenery::PLAZA || p.rail > 0 || p.along < next) continue;
        for (const int side : {count % 2 ? 1 : -1, count % 2 ? -1 : 1}) {
            const Vec2 spot = p.beside(side * (edge + 27));
            if (distanceToRoad(track, spot) < edge + 20 || blocksView(road, spot, 12) || !clearOfPaths(track, spot, 14, 0)) continue;
            const Art& art = art::KOI[count++ % 2];
            world.props.push_back({&art, at(spot, (float)(p.height + 5)), art.metres, side > 0, {}, {}});
            next = p.along + 110;
            break;
        }
    }
    for (const Path& path : track.paths) {
        if (path.kind != Path::RIVER) continue;
        for (size_t i = 1; i < path.points.size(); i += 2) {
            const auto& [pos, height] = path.points[i];
            const double road = distanceToRoad(track, pos);
            if (road < edge + 12 || road > 260) continue;
            world.props.push_back({&art::BOAT, at({pos.x + (i % 4 ? 7 : -7), pos.z}, (float)height - 0.3f), art::BOAT.metres, i % 4 == 1, {}, {}});
        }
    }
}

// Lanterns and walkways across the street, where there is a building on each side to
// hold them, and rows of torii in the woods. None with a gate or a bridge close by.
static void hangOverRoad(World& world, const Track& track, const std::vector<RoadPoint>& road, double edge) {
    double next = 50;
    int count = 0;
    for (const RoadPoint& p : road) {
        if (p.along < next || std::fabs(p.bend) > 1.0 / 250) continue;
        const auto far = [&](Vec2 q, double metres) { return std::hypot(q.x - p.centre.x, q.z - p.centre.z) > metres; };
        bool clear = true;
        for (const RoadPoint& other : road) clear &= !other.bridge || far(other.centre, 45);
        for (const Gate& gate : track.gates) clear &= far(gate.centre, 30);
        clear &= clearOfPaths(track, p.centre, 30, 0);
        if (!clear || p.rail > 0) continue;
        if (p.scenery == Scenery::FOREST) {
            const double half = (edge + 1.3) / art::TORII_INSIDE, metres = 2 * half * art::TORII.art.h / art::TORII.art.w;
            if (distanceToRoad(track, p.beside(half)) < half - 1 || distanceToRoad(track, p.beside(-half)) < half - 1) continue;
            world.hangings.push_back({&art::TORII, p.beside(-half), p.beside(half), p.height - 0.1, metres});
            next = p.along + (++count % 3 ? 13 : 100);      // they come in threes
            continue;
        }
        Building* ends[2] = {};
        for (Building& b : world.buildings) {
            const double x = b.centre.x - p.centre.x, z = b.centre.z - p.centre.z;
            if (b.row == 0 && std::fabs(x * p.dir.x + z * p.dir.z) < 6 && std::hypot(x, z) < edge + 20) ends[b.side > 0] = &b;
        }
        if (!ends[0] || !ends[1]) continue;
        const bool bridge = ++count % 3 == 0;
        if (bridge) for (Building* end : ends) end->height = std::fmax(end->height, std::ceil((p.height + 20 - end->foot) / art::FLOOR_HEIGHT) * art::FLOOR_HEIGHT);
        const art::Sign& sign = bridge ? art::BRIDGE : art::LANTERNS;
        world.hangings.push_back({&sign, p.beside(-edge - PAVEMENT_WIDTH), p.beside(edge + PAVEMENT_WIDTH), p.height + (bridge ? 13.5 : 8.5), sign.art.metres});
        next = p.along + 110;
    }
}

// Two towers with cables carry each bridge over a river.
static void hangBridges(World& world, MeshBuilder& mesh, const Track& track, const std::vector<RoadPoint>& road) {
    for (const Path& path : track.paths) {
        if (path.kind != Path::RIVER) continue;
        const auto away = [&](const RoadPoint& p) { return nearestOn(path, p.centre).away; };
        for (size_t i = 1; i + 1 < road.size(); i++) {
            if (!road[i].bridge || away(road[i]) > 4 || away(road[i]) > away(road[i - 1]) || away(road[i]) >= away(road[i + 1])) continue;
            for (const double from : {-32, 32}) {
                size_t k = i;
                while (k && k + 1 < road.size() && std::fabs(road[k].along - road[i].along) < 32) k += from < 0 ? -1 : 1;
                const RoadPoint& p = road[k];
                if (!p.bridge) continue;
                const double half = (p.rail + 0.8) / art::PYLON_INSIDE, metres = 2 * half * art::PYLON.art.h / art::PYLON.art.w;
                world.hangings.push_back({&art::PYLON, p.beside(-half), p.beside(half), p.height - 1, metres});
                for (const int side : {-1, 1})
                    for (const int step : {-1, 1})
                        for (int n = 1; n <= 4; n++) {
                            size_t q = k;
                            while (q && q + 1 < road.size() && std::fabs(road[q].along - p.along) < n * 8.5) q += step;
                            if (road[q].rail <= 0) continue;
                            const Vector3 top = at(p.beside(side * half * art::PYLON_TOP), (float)(p.height + metres * (0.98 - 0.04 * (4 - n)))), foot = at(road[q].beside(side * road[q].rail), (float)road[q].height + 0.8f);
                            const Vector3 up = {0, 0.32f, 0};
                            for (const Vector3 v : {top, foot, Vector3Add(foot, up), top, Vector3Add(foot, up), Vector3Add(top, up)}) mesh.vertex(v, concrete(255), {0, 2}, {(float)-p.dir.z, 0, (float)p.dir.x});
                        }
            }
        }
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
            world.hangings.push_back({&sign, spot(along, std::fmin(wall, tip)), spot(along, std::fmax(wall, tip)), b.foot + bottom, sign.art.metres});
        }
        if (b.height > 15 || (lastScreen && std::hypot(b.centre.x - lastScreen->centre.x, b.centre.z - lastScreen->centre.z) < 70)) continue;
        const art::Sign& screen = art::SCREENS[(n >> 24) % std::size(art::SCREENS)];
        const double half = screen.art.metres * screen.art.w / screen.art.h / 2;
        world.hangings.push_back({&screen, spot(0, -half), spot(0, half), b.foot + b.height, screen.art.metres});
        lastScreen = &b;
    }
}

Lamplight World::lamplight(Vec2 p) const {
    Lamplight total;
    for (const Lamp& lamp : lamps) {
        const double near = 1 - std::hypot(p.x - lamp.head.x, p.z - lamp.head.z) / 14;
        if (near > 0) (lamp.side < 0 ? total.left : total.right) += near;
    }
    return {std::fmin(total.left, 1), std::fmin(total.right, 1)};
}

// ------------------------------------------------------------------------- map

static Texture2D drawMap(const World& world, const std::vector<RoadPoint>& road, int width, int height) {
    Image image = GenImageColor(width, height, BLANK);
    // From start to finish, with bridges over what they cross.
    for (const auto& [high, grow, color] : {std::tuple{false, 2, rgb(0x213)}, {false, 1, rgb(0xFFF)}, {true, 2, rgb(0x213)}, {true, 1, rgb(0xFFF)}})
        for (size_t i = 1; i + 1 < road.size(); i++) {
            if (road[i].bridge != high) continue;
            const Vector2 spot = world.onMap(road[i].centre);
            ImageDrawRectangle(&image, (int)spot.x - (grow - 1), (int)spot.y - (grow - 1), grow * 2 - 1 + (grow == 1), grow * 2 - 1 + (grow == 1), color);
        }
    const Texture2D texture = LoadTextureFromImage(image);
    UnloadImage(image);
    return texture;
}

void World::build(const Track& track) {
    const std::vector<RoadPoint> road = roadPoints(track);
    const double edge = track.halfWidth + KERB_WIDTH, gate = track.gates.back().halfWidth;
    props.clear(), buildings.clear(), hangings.clear(), lamps.clear(), trains.clear(), fireflies.clear();
    land.build(track, road, edge);
    for (const Path& path : track.paths) {
        if (path.kind != Path::TRAIN) continue;
        TrainLine line = {{}, {}, 38};
        for (const auto& [pos, height] : path.points) {
            line.points.push_back(at(pos, (float)height));
            line.along.push_back(line.along.empty() ? 0 : line.along.back() + Vector3Distance(line.points.back(), line.points[line.points.size() - 2]));
        }
        trains.push_back(line);
    }

    MeshBuilder soil, stone;
    land.lay(soil);
    layRoads(soil, land, track, road, edge);
    for (const Path& path : track.paths) if (path.kind == Path::RIVER) layWater(soil, path);
    soil.upload(ground);
    buildLine(startLine, track.halfWidth, 1, rgb(0xFFF), rgb(0xFFF));
    buildLine(checkpointLine, gate, 1, rgb(0xFFF), rgb(0xCCC));
    buildLine(finishLine, gate, 3, rgb(0xFFF), rgb(0x223));

    placeRoadside(*this, track, road, edge);
    placeBuildings(*this, track, road, edge);
    placeTrees(*this, track, road, edge);
    placeSights(*this, track, road, edge);
    hangOverRoad(*this, track, road, edge);
    hangOnBuildings(*this);
    hangBridges(*this, stone, track, road);
    buildBridges(stone, land, track, road, edge);
    for (const TrainLine& line : trains) buildTrainLine(stone, *this, track, line, edge);
    stone.upload(built);

    constexpr double MAP_SIZE = 112, BORDER = 3;
    Vec2 lo = track.line[0], hi = lo;
    for (const Vec2 p : track.line) {
        lo = {std::fmin(lo.x, p.x), std::fmin(lo.z, p.z)};
        hi = {std::fmax(hi.x, p.x), std::fmax(hi.z, p.z)};
    }
    mapScale = (MAP_SIZE - 2 * BORDER) / std::fmax(hi.x - lo.x, hi.z - lo.z);
    mapCorner = {lo.x - BORDER / mapScale, lo.z - BORDER / mapScale};
    if (map.id) UnloadTexture(map);
    map = drawMap(*this, road, (int)std::ceil((hi.x - lo.x) * mapScale + 2 * BORDER), (int)std::ceil((hi.z - lo.z) * mapScale + 2 * BORDER));
}
