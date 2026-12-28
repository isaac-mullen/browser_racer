#include "world.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "mesh.h"

static Vector3 at(Vec2 p, float y = 0) { return {(float)p.x, y, (float)p.z}; }

// A centreline sample with what is needed to lay things beside it.
struct RoadPoint {
    Vec2 centre, dir;
    double along;       // metres from the beginning of the road
    double bend;        // 1 / radius, positive to the right

    Vec2 beside(double right) const { return {centre.x - dir.z * right, centre.z + dir.x * right}; }
};

static std::vector<RoadPoint> roadPoints(const Track& track) {
    const auto& line = track.line;
    const int count = (int)line.size();
    const auto direction = [&](int from, int to) {
        const Vec2 a = line[std::max(from, 0)], b = line[std::min(to, count - 1)];
        const double x = b.x - a.x, z = b.z - a.z, length = std::hypot(x, z);
        return Vec2{x / length, z / length};
    };
    std::vector<RoadPoint> road;
    double along = 0;
    for (int i = 0; i < count; i++) {
        if (i) along += std::hypot(line[i].x - line[i - 1].x, line[i].z - line[i - 1].z);
        double bend = 0;
        if (i >= 4 && i + 4 < count) {
            const Vec2 in = direction(i - 4, i), out = direction(i, i + 4);
            const double span = std::hypot(line[i + 4].x - line[i - 4].x, line[i + 4].z - line[i - 4].z);
            bend = std::atan2(in.x * out.z - in.z * out.x, in.x * out.x + in.z * out.z) * 2 / span;
        }
        road.push_back({line[i], direction(i - 1, i + 1), along, bend});
    }
    return road;
}

// ---------------------------------------------------------------------- ground

// Each vertex says what it belongs to. Red: 0 for open ground, half for the
// pavement along the road, full for road. Green: full where the kerb is striped.
constexpr Color GROUND = {0, 0, 0, 255}, PAVEMENT = {128, 0, 0, 255}, ROAD = {255, 0, 0, 255}, ROAD_CORNER = {255, 255, 0, 255};

static void buildGround(Mesh& ground, const std::vector<RoadPoint>& road, double edge) {
    constexpr double WIDTH = 13, HORIZON = 1500;
    MeshBuilder mesh;

    // In painting order: open ground, pavement, then road over everything.
    const Vec2 middle = road[road.size() / 2].centre;
    const auto corner = [&](double x, double z) { mesh.vertex(at({middle.x + x * HORIZON, middle.z + z * HORIZON}), GROUND); };
    for (const auto& [x, z] : {std::pair{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}}) corner(x, z);

    const auto lay = [&](size_t i, double a0, double a1, double b0, double b1, Color color) {
        const RoadPoint &a = road[i], &b = road[i + 1];
        const auto put = [&](const RoadPoint& p, double right) { mesh.vertex(at(p.beside(right)), color, {(float)right, (float)p.along}); };
        put(a, a0), put(a, a1), put(b, b1);
        put(a, a0), put(b, b1), put(b, b0);
    };
    // On the inside of a tight bend the pavement narrows so it cannot fold over.
    const auto reach = [&](const RoadPoint& p, int side) {
        const double inward = p.bend * side;
        return side * std::fmax(edge + 0.5, inward > 0 ? std::fmin(edge + WIDTH, 0.85 / inward) : edge + WIDTH);
    };
    for (size_t i = 0; i + 1 < road.size(); i++)
        for (const int side : {-1, 1})
            lay(i, side * edge, reach(road[i], side), side * edge, reach(road[i + 1], side), PAVEMENT);
    for (size_t i = 0; i + 1 < road.size(); i++) {
        lay(i, -edge, edge, -edge, edge, std::fabs(road[i].bend) > 1.0 / 130 ? ROAD_CORNER : ROAD);
    }
    mesh.upload(ground);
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

// What stands about on the pavement.
constexpr const Art* THINGS[] = {&art::CONE, &art::VENDING_RED, &art::BIN, &art::BIKE, &art::HOLO_GEM, &art::CRATES,
                                 &art::BARRIER, &art::STALL, &art::CONE, &art::VENDING_BLUE, &art::BIKE, &art::HOLO_HEART};
constexpr double PAVEMENT_WIDTH = 7;    // from the kerb to the nearest wall

// Things beside the road, in order along it.
static void placeRoadside(World& world, const Track& track, const std::vector<RoadPoint>& road, double edge) {
    int hint = 0;
    const auto place = [&](const Art& art, Vec2 spot, double clearance, bool flip = false, Vec2 facing = {}) {
        if (distanceFromCentre(track, spot, hint) < edge + clearance) return;
        world.props.push_back({&art, spot, flip, facing, world.lamplight(spot)});
    };
    double nextLamp = 0, nextBoard = 0, nextMarker = 0;
    for (const RoadPoint& p : road) {
        if (p.along < nextLamp) continue;
        const int side = (int)(nextLamp / LAMP_GAP) % 2 ? -1 : 1;
        const double pole = edge + 1.3, middle = pole - art::LAMP_POLE;
        nextLamp += LAMP_GAP;
        if (distanceFromCentre(track, p.beside(side * pole), hint) < pole - 0.3) continue;
        world.lamps.push_back({p.beside(side * middle), p.beside(side * (middle - art::LAMP_HEAD)), side});
    }
    for (size_t i = 0; i < road.size(); i++) {
        const RoadPoint& p = road[i];
        // Arrow boards round the outside of tight corners, to be seen early.
        if (std::fabs(p.bend) > 1.0 / 75 && p.along >= nextBoard) {
            place(art::BOARD, p.beside(p.bend > 0 ? -edge - 4.5 : edge + 4.5), 3.5, p.bend < 0, p.dir);
            nextBoard = p.along + 9;
        }
        // Markers in step with the stripes. They stream past and show the edge.
        if (p.along >= nextMarker) {
            for (const int side : {-1, 1}) place(art::MARKER, p.beside(side * (edge + 1.1)), 0.9);
            nextMarker += 16;
        }
        // Small things near the kerb, tall ones against the wall.
        for (const int side : {-1, 1}) {
            const uint32_t n = scramble((uint32_t)i * 2 + (side > 0));
            if (n % 100 >= 16) continue;
            const Art& thing = *THINGS[(n >> 8) % std::size(THINGS)];
            const bool tall = thing.metres > 2;
            const double out = tall ? PAVEMENT_WIDTH - 1.6 : 2 + (n >> 16) % 30 / 10.0;
            const Vec2 spot = p.beside(side * (edge + out));
            if (!tall || !blocksView(road, spot, 3)) place(thing, spot, tall ? 3 : 1.8, n >> 30 & 1);
        }
    }
}

// Rows of buildings follow the road, taller the further out they are.
static void placeBuildings(World& world, const Track& track, const std::vector<RoadPoint>& road, double edge) {
    constexpr struct { double out; int floors, more; } ROWS[] = {{PAVEMENT_WIDTH + art::BUILDING_WIDTH / 2, 3, 4}, {36, 6, 8}, {58, 11, 9}};
    int hint = 0;
    uint32_t seed = 0;
    const art::Front* last[2] = {};
    for (int row = 0; row < (int)std::size(ROWS); row++)
        for (const RoadPoint& p : road)
            for (const int side : {-1, 1}) {
                const Vec2 centre = p.beside(side * (edge + ROWS[row].out));
                bool taken = distanceFromCentre(track, centre, hint) < edge + ROWS[0].out - 0.5;
                for (const Building& other : world.buildings)
                    taken |= std::hypot(other.centre.x - centre.x, other.centre.z - centre.z) < art::BUILDING_WIDTH * 1.18;
                if (taken || blocksView(road, centre, art::BUILDING_WIDTH * 0.8)) continue;
                const uint32_t n = scramble(++seed);
                const art::Front* front = &art::FRONTS[(n >> 16) % std::size(art::FRONTS)];
                if (front == last[side > 0]) front = &art::FRONTS[(n >> 16 ^ 1) % std::size(art::FRONTS)];      // not the same as its neighbour
                last[side > 0] = front;
                const int floors = ROWS[row].floors + (n >> 8) % (ROWS[row].more + 1);
                world.buildings.push_back({front, centre, p.dir, side, row, floors * art::FLOOR_HEIGHT});
            }
}

// Lanterns and walkways across the street, where there is a building on each side
// to hold them and no gate close by.
static void hangOverRoad(World& world, const Track& track, const std::vector<RoadPoint>& road, double edge) {
    double next = 50;
    int count = 0;
    for (const RoadPoint& p : road) {
        if (p.along < next || std::fabs(p.bend) > 1.0 / 250) continue;
        bool clear = true;
        for (const Gate& gate : track.gates) clear &= std::hypot(gate.centre.x - p.centre.x, gate.centre.z - p.centre.z) > 30;
        Building* ends[2] = {};
        for (Building& b : world.buildings) {
            const double x = b.centre.x - p.centre.x, z = b.centre.z - p.centre.z;
            if (b.row == 0 && std::fabs(x * p.dir.x + z * p.dir.z) < 6 && std::hypot(x, z) < edge + 20) ends[b.side > 0] = &b;
        }
        if (!clear || !ends[0] || !ends[1]) continue;
        const bool bridge = ++count % 3 == 0;
        if (bridge) for (Building* end : ends) end->height = std::fmax(end->height, 21);
        world.hangings.push_back({bridge ? &art::BRIDGE : &art::LANTERNS, p.beside(-edge - PAVEMENT_WIDTH), p.beside(edge + PAVEMENT_WIDTH), bridge ? 13.5 : 8.5});
        next = p.along + 110;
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
            world.hangings.push_back({&sign, spot(along, std::fmin(wall, tip)), spot(along, std::fmax(wall, tip)), bottom});
        }
        if (b.height > 15 || (lastScreen && std::hypot(b.centre.x - lastScreen->centre.x, b.centre.z - lastScreen->centre.z) < 70)) continue;
        const art::Sign& screen = art::SCREENS[(n >> 24) % std::size(art::SCREENS)];
        const double half = screen.art.metres * screen.art.w / screen.art.h / 2;
        world.hangings.push_back({&screen, spot(0, -half), spot(0, half), b.height});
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
    for (const auto& [grow, color] : {std::pair{2, rgb(0x213)}, {1, rgb(0xFFF)}})
        for (size_t i = 1; i + 1 < road.size(); i++) {      // from start to finish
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
    buildGround(ground, road, edge);
    buildLine(startLine, track.halfWidth, 1, rgb(0xFFF), rgb(0xFFF));
    buildLine(checkpointLine, gate, 1, rgb(0xFFF), rgb(0xCCC));
    buildLine(finishLine, gate, 3, rgb(0xFFF), rgb(0x223));
    props.clear(), buildings.clear(), hangings.clear(), lamps.clear();
    placeRoadside(*this, track, road, edge);
    placeBuildings(*this, track, road, edge);
    hangOverRoad(*this, track, road, edge);
    hangOnBuildings(*this);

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
