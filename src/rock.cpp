#include "rock.h"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

#include "maths.h"
#include "raymath.h"
#include "tags.h"

static Vector3 at(const RoadPoint& p, double right, double height, double ahead = 0) {
    const Vec2 q = p.beside(right);
    return {(float)(q.x + p.dir.x * ahead), (float)height, (float)(q.z + p.dir.z * ahead)};
}

// A rough line that wavers between -1 and 1 as x goes on.
static double waver(double x, uint32_t seed) {
    const double from = std::floor(x), t = x - from;
    const auto value = [&](double i) { return scramble((uint32_t)(int)i * 7919u + seed) % 2001 / 1000.0 - 1; };
    return value(from) + (value(from + 1) - value(from)) * t * t * (3 - 2 * t);
}

// Two triangles that both face the way the shape does.
static void layFace(MeshBuilder& mesh, const Vector3 (&corners)[4], const Vector2 (&coords)[4], Color color) {
    for (const auto& [a, b, c] : {std::tuple{0, 1, 2}, {0, 2, 3}}) {
        Vector3 normal = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(corners[b], corners[a]), Vector3Subtract(corners[c], corners[a])));
        if (normal.y < 0) normal = Vector3Negate(normal);
        for (const int i : {a, b, c}) mesh.vertex(corners[i], color, coords[i], normal);
    }
}

double reachOf(const Track& track, const RoadPoint& p, int side, double most) {
    const double edge = track.halfWidth + KERB_WIDTH, inward = p.bend * side;
    if (inward > 0) most = std::fmin(most, 0.85 / inward - p.edge);
    // A narrower road counts as if it were as wide as the main one.
    const auto taken = [&](double out) { return distanceToRoad(track, p.beside(side * (p.edge + out))) < edge + out - 0.6; };
    if (taken(0)) return 0;
    if (most <= 0 || !taken(most)) return p.edge + most;
    // Whatever lies further out than a spot that is taken is so too.
    double free = 0, other = std::ceil(most);
    while (other - free > 1) {
        const double middle = std::floor((free + other) / 2);
        (taken(middle) ? other : free) = middle;
    }
    return p.edge + free;
}

// ---------------------------------------------------------------------- beside

// How far to one side the lines run along which a driver looks at the next hundred metres.
static std::vector<double> sightOf(const Road& road, int side) {
    std::vector<double> sight(road.size(), 0);
    for (size_t i = 0; i < road.size(); i++) {
        size_t ahead = i;
        for (const double metres : {25, 50, 75, 100}) {
            while (ahead + 1 < road.size() && road[ahead].along < road[i].along + metres) ahead++;
            const Vec2 a = road[i].centre, b = road[ahead].centre;
            for (size_t k = i + 1; k < ahead; k++) {
                const RoadPoint& p = road[k];
                const double from = (a.x - p.centre.x) * p.dir.x + (a.z - p.centre.z) * p.dir.z, to = (b.x - p.centre.x) * p.dir.x + (b.z - p.centre.z) * p.dir.z;
                if (from >= 0 || to <= 0) continue;
                const double t = from / (from - to), x = a.x + (b.x - a.x) * t - p.centre.x, z = a.z + (b.z - a.z) * t - p.centre.z;
                sight[k] = std::fmax(sight[k], side * (z * p.dir.x - x * p.dir.z));
            }
        }
    }
    return sight;
}

void layMountain(MeshBuilder& mesh, const Land& land, const Track& track, const Road& road, int side, std::vector<Vector3>& ledges) {
    constexpr int STEPS = 6;
    constexpr double WALL = 40, SLOPE = 15;     // metres from the level ground to where the land goes on
    struct Outline {
        Vector2 step[STEPS + 1];    // metres from the middle, and height
        double grass;
    };
    const std::vector<double> sight = sightOf(road, side);
    const size_t count = road.size();
    std::vector<double> reach(count, 0), level(count, 0), climb(count, 0);
    for (size_t i = 0; i < count; i++) {
        const RoadPoint& p = road[i];
        if (p.scenery != Scenery::MOUNTAIN || p.raised()) continue;
        reach[i] = reachOf(track, p, side, 60);
        const double rail = p.rail[side > 0];
        level[i] = std::fmin(std::fmax(rail > 0 ? rail + 0.5 : p.edge + PAVEMENT_FLAT, sight[i] + 2), reach[i]);
        climb[i] = land.heightAt(p.beside(side * std::fmin(reach[i], level[i] + WALL))) - p.height;
    }
    std::vector<Outline> outlines(count);
    for (size_t i = 0; i < count; i++) {
        const RoadPoint& p = road[i];
        if (reach[i] <= 0) continue;
        // Walls rise and fall gently along the road, whatever the land behind them does.
        double sum = 0, weight = 0;
        for (size_t k = i > 7 ? i - 7 : 0; k < std::min(i + 8, count); k++) if (reach[k] > 0) sum += climb[k], weight += 1;
        const bool wall = sum / weight > 5;
        const double from = level[i], end = std::fmin(reach[i], from + (wall ? WALL : SLOPE)), last = land.heightAt(p.beside(side * end)) - 0.4;
        const uint32_t seed = side > 0 ? 1001 : 1000;
        const double rough = waver(p.along / 6, seed), rougher = waver(p.along / 3.1, seed + 50);
        const double change = wall ? clamp(0.62 * sum / weight, 4, 23) * (1 + 0.3 * waver(p.along / 19, seed + 90)) : last - p.height;
        const double craggy = std::fmin(std::fabs(change) / 6, 1), room = std::fmin((end - from) / 15, 1);
        Outline& o = outlines[i];
        o.grass = land.grassAt(p.beside(side * end));
        o.step[0] = {(float)p.edge, (float)p.height};
        o.step[1] = {(float)from, (float)p.height};
        constexpr struct { double out, up, jagged; } SHAPE[] = {{0.9, 0.38, 0.7}, {2.9, 0.72, 1.3}, {6.5, 0.96, 1.9}, {13, 1.08, 2.4}};
        for (int k = 0; k < 4; k++) {
            const auto& [out, up, jagged] = SHAPE[k];
            const double shift = craggy * jagged * (k % 2 ? rough : rougher);
            o.step[k + 2] = {(float)(from + room * std::fmax(out + shift, 0.2 * (k + 1))), (float)(p.height + change * (wall ? up : std::fmin(up, 1)) * (1 + 0.12 * craggy * (k % 2 ? rougher : rough)))};
        }
        o.step[STEPS] = {(float)end, (float)last};
        if (wall && end - from > 20 && i % 2 == 0) ledges.push_back(at(p, side * o.step[5].x, o.step[5].y - 0.4));
    }
    for (size_t i = 0; i + 1 < count; i++) {
        if (reach[i] <= 0 || reach[i + 1] <= 0) continue;
        const RoadPoint &a = road[i], &b = road[i + 1];
        const Outline &p = outlines[i], &q = outlines[i + 1];
        for (int k = 0; k < STEPS; k++) {
            const Vector2 p0 = p.step[k], p1 = p.step[k + 1], q0 = q.step[k], q1 = q.step[k + 1];
            layFace(mesh, {at(a, side * p0.x, p0.y), at(a, side * p1.x, p1.y), at(b, side * q1.x, q1.y), at(b, side * q0.x, q0.y)},
                    {{side * p0.x, (float)a.along}, {side * p1.x, (float)a.along}, {side * q1.x, (float)b.along}, {side * q0.x, (float)b.along}}, k ? tag::open(p.grass) : tag::pavement(a));
        }
    }
}

// --------------------------------------------------------------------- tunnels

constexpr double WALL_HEIGHT = 5.2;     // up to where the vault begins
constexpr int ARCH = 10;                // pieces the vault is made of

// The vault over a tunnel, from its left wall (0) to its right one (ARCH).
static Vector2 archAt(double half, int i) {
    const double turn = PI * i / ARCH;
    return {(float)(-half * std::cos(turn)), (float)(WALL_HEIGHT + std::fmin(4.4, 0.42 * half) * std::sin(turn))};
}

// The rock that a road disappears into. `into` is 1 where a tunnel begins and -1 where it ends.
static void buildPortal(MeshBuilder& stone, MeshBuilder& wild, const Land& land, const RoadPoint& p, int into) {
    const double half = tunnelHalf(p);
    // A ring of concrete round the opening.
    std::vector<Vector2> inner = {{(float)-half, -0.2f}}, outer;
    for (int i = 0; i <= ARCH; i++) inner.push_back(archAt(half, i));
    inner.push_back({(float)half, -0.2f});
    for (const Vector2 v : inner) {
        const double turn = v.y < WALL_HEIGHT + 0.01 ? 0 : std::atan2(v.y - WALL_HEIGHT, std::fabs(v.x));
        outer.push_back({v.x + (v.x < 0 ? -1 : 1) * (float)(1.3 * std::cos(turn)), v.y + (float)(1.3 * std::sin(turn))});
    }
    for (size_t i = 0; i + 1 < inner.size(); i++) {
        const auto put = [&](Vector2 v, double out) { return at(p, v.x, p.height + v.y, -into * out); };
        layFace(stone, {put(inner[i], 0.7), put(outer[i], 0.7), put(outer[i + 1], 0.7), put(inner[i + 1], 0.7)}, {{0, 2}, {0, 2}, {0, 2}, {0, 2}}, tag::concrete(190));
        layFace(stone, {put(outer[i], 0.7), put(outer[i], -0.3), put(outer[i + 1], -0.3), put(outer[i + 1], 0.7)}, {{0, 2}, {0, 2}, {0, 2}, {0, 2}}, tag::concrete(100));
        layFace(stone, {put(inner[i], 0.7), put(inner[i], -0.3), put(inner[i + 1], -0.3), put(inner[i + 1], 0.7)}, {{0, 2}, {0, 2}, {0, 2}, {0, 2}}, tag::concrete(100));
    }
    // And the rock, in upright strips from the ring or the ground to the land above.
    std::vector<double> columns;
    for (double x = half + 30; x > half + 0.5; x -= 3.2) columns.push_back(-x);
    for (int i = 0; i <= ARCH; i++) columns.push_back(archAt(half, i).x);
    for (double x = half + 1.2; x < half + 31; x += 3.2) columns.push_back(x);
    // Behind it one more row leads back to where the land goes on, see Land::coversMouth().
    constexpr int ROWS = 5;
    const auto corner = [&](size_t i, int row) {
        const double x = columns[i], reach = std::fabs(x) - half;
        if (constexpr double BACK = 21; row > ROWS) return at(p, x, land.heightAt({p.beside(x).x + p.dir.x * into * BACK, p.beside(x).z + p.dir.z * into * BACK}) + 0.2, into * BACK);
        const Vec2 back = p.beside(x), inside = {back.x + p.dir.x * into * 11, back.z + p.dir.z * into * 11}, front = {back.x - p.dir.x * into * 3, back.z - p.dir.z * into * 3};
        const double top = std::fmax(land.heightAt(inside) + 0.5, p.height + 12 - 0.6 * std::fmax(reach, 0));
        double bottom = std::fmin(land.heightAt(front), p.height) - 2;
        if (reach < 0.01) bottom = p.height + WALL_HEIGHT + std::fmin(4.4, 0.42 * half) * std::sqrt(std::fmax(0, 1 - x * x / (half * half)));
        const double t = (double)row / ROWS, y = bottom + (std::fmax(top, bottom + 1) - bottom) * t;
        const double rough = row && row < ROWS ? 1 + scramble((uint32_t)(i * 31 + row * 977 + p.index)) % 100 / 100.0 * 1.3 : 0;
        return at(p, x, y, into * (4.5 * t * t - rough * std::fmin(1, std::fabs(reach) / 2 + t)));
    };
    for (size_t i = 0; i + 1 < columns.size(); i++)
        for (int row = 0; row <= ROWS; row++)
            layFace(wild, {corner(i, row), corner(i, row + 1), corner(i + 1, row + 1), corner(i + 1, row)}, {}, tag::open(0.2));
}

void buildRing(MeshBuilder& mesh, double half) {
    std::vector<Vector2> line = {{(float)-half, 0}};
    for (int i = 0; i <= ARCH; i++) line.push_back(archAt(half, i));
    line.push_back({(float)half, 0});
    for (size_t i = 0; i + 1 < line.size(); i++) {
        const Vector2 a = line[i], b = line[i + 1];
        mesh.face({{-0.4f, a.y, a.x}, {0.4f, a.y, a.x}, {0.4f, b.y, b.x}, {-0.4f, b.y, b.x}}, rgb(0xFFF));
    }
}

void buildTunnels(MeshBuilder& stone, MeshBuilder& wild, const Land& land, const Road& road, std::vector<Vector3>& lamps) {
    for (size_t i = 1; i + 1 < road.size(); i++) {
        const RoadPoint &a = road[i], &b = road[i + 1];
        if (!a.tunnel) continue;
        if (!road[i - 1].tunnel) buildPortal(stone, wild, land, a, 1);
        if (!b.tunnel) { buildPortal(stone, wild, land, a, -1); continue; }
        const double wide = tunnelHalf(a), next = tunnelHalf(b);
        const auto strip = [&](Vector2 a0, Vector2 a1, Vector2 b0, Vector2 b1, Color color) {
            // It faces inwards, though nothing in there depends on that.
            for (const auto& [p, v] : {std::pair{&a, a0}, {&a, a1}, {&b, b1}, {&a, a0}, {&b, b1}, {&b, b0}})
                stone.vertex(at(*p, v.x, p->height + v.y), color, {v.x, (float)p->along}, {(float)(-p->dir.z * -v.x / wide), 0, (float)(p->dir.x * -v.x / wide)});
        };
        for (const int side : {-1, 1}) {
            const auto up = [&](double half, double y) { return Vector2{(float)(side * half), (float)y}; };
            strip(up(a.edge, 0), up(wide, 0), up(b.edge, 0), up(next, 0), tag::lining(40));
            strip(up(wide, 0), up(wide, 0.9), up(next, 0), up(next, 0.9), tag::lining(60));
            strip(up(wide, 0.9), up(wide, 3.1), up(next, 0.9), up(next, 3.1), tag::lining(200));
            strip(up(wide, 3.1), up(wide, WALL_HEIGHT), up(next, 3.1), up(next, WALL_HEIGHT), tag::lining(90));
        }
        for (int k = 0; k < ARCH; k++) strip(archAt(wide, k), archAt(wide, k + 1), archAt(next, k), archAt(next, k + 1), tag::lining(70));
        // One lamp across the middle of the vault every so often.
        const double lamp = (std::floor(a.along / TUNNEL_LAMP_GAP) + 0.5) * TUNNEL_LAMP_GAP;
        if (a.along <= lamp && lamp < b.along) {
            const float top = archAt(wide, ARCH / 2).y - 0.25f;
            const Vector3 middle = at(a, 0, a.height + top, lamp - a.along);
            const Vector3 across = {(float)(-a.dir.z * wide * 0.2), 0, (float)(a.dir.x * wide * 0.2)}, ahead = {(float)(a.dir.x * 0.35), 0, (float)(a.dir.z * 0.35)};
            const Vector3 corners[] = {Vector3Subtract(Vector3Subtract(middle, across), ahead), Vector3Subtract(Vector3Add(middle, across), ahead), Vector3Add(Vector3Add(middle, across), ahead), Vector3Add(Vector3Subtract(middle, across), ahead)};
            for (const int k : {0, 1, 2, 0, 2, 3}) stone.vertex(corners[k], tag::lining(255), {0, (float)lamp}, {0, -1, 0});
            lamps.push_back(middle);
        }
    }
}
