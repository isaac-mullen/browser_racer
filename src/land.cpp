#include "land.h"

#include <algorithm>
#include <cmath>

#include "maths.h"

std::vector<RoadPoint> roadPoints(const Track& track) {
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
        const int before = std::max(i - 1, 0), after = std::min(i + 1, count - 1);
        const double slope = (track.height[after] - track.height[before]) / std::hypot(line[after].x - line[before].x, line[after].z - line[before].z);
        road.push_back({line[i], direction(i - 1, i + 1), along, bend, track.height[i], slope, track.rail[i], (bool)track.bridge[i], track.scenery[i]});
    }
    return road;
}

PathSpot nearestOn(const Path& path, Vec2 p) {
    PathSpot best = {1e9, 0};
    for (size_t i = 1; i < path.points.size(); i++) {
        const Path::Point &a = path.points[i - 1], &b = path.points[i];
        const double x = b.pos.x - a.pos.x, z = b.pos.z - a.pos.z;
        const double t = clamp(((p.x - a.pos.x) * x + (p.z - a.pos.z) * z) / (x * x + z * z), 0, 1);
        const double away = std::hypot(p.x - a.pos.x - x * t, p.z - a.pos.z - z * t);
        if (away < best.away) best = {away, a.height + (b.height - a.height) * t};
    }
    return best;
}

static double smooth(double from, double to, double v) {
    const double t = clamp((v - from) / (to - from), 0, 1);
    return t * t * (3 - 2 * t);
}

// Rolling hills, 0 to 1.
static double hills(Vec2 p) {
    const double a = std::sin(p.x / 61 + 1.3 * std::sin(p.z / 83)), b = std::sin(p.z / 53 + 1.1 * std::sin(p.x / 97 + 2));
    const double c = std::sin((p.x + p.z) / 29 + 2 * a);
    return clamp(0.5 + 0.28 * a + 0.28 * b + 0.08 * c, 0, 1);
}

void Land::build(const Track& track, const std::vector<RoadPoint>& road, double edge) {
    Vec2 low = road[0].centre, high = low;
    for (const RoadPoint& p : road) {
        low = {std::fmin(low.x, p.centre.x), std::fmin(low.z, p.centre.z)};
        high = {std::fmax(high.x, p.centre.x), std::fmax(high.z, p.centre.z)};
    }
    corner = {low.x - REACH, low.z - REACH};
    across = (int)std::ceil((high.x - low.x + 2 * REACH) / CELL / 3) * 3 + 1;
    down = (int)std::ceil((high.z - low.z + 2 * REACH) / CELL / 3) * 3 + 1;
    spots.assign((size_t)across * down, {0, 0, 1e9f});

    // The run-off at either end is one long piece, so it needs marks of its own. Every
    // few metres of road is plenty for the overall shape.
    std::vector<RoadPoint> dense;
    for (size_t i = 0; i < road.size(); i++) {
        dense.push_back(road[i]);
        if (i + 1 == road.size()) break;
        const RoadPoint &a = road[i], &b = road[i + 1];
        const int pieces = (int)std::ceil((b.along - a.along) / 4);
        for (int k = 1; k < pieces; k++) {
            const double t = (double)k / pieces;
            dense.push_back(a);
            dense.back().centre = {a.centre.x + (b.centre.x - a.centre.x) * t, a.centre.z + (b.centre.z - a.centre.z) * t};
            dense.back().along = a.along + (b.along - a.along) * t;
        }
    }
    std::vector<const RoadPoint*> marks;
    for (const RoadPoint& p : dense)
        if (marks.empty() || p.along - marks.back()->along > 9) marks.push_back(&p);

    for (int k = 0; k < down; k++)
        for (int i = 0; i < across; i++) {
            const Vec2 p = place(i, k);
            bool near = false;      // a quick look first, for most of a long track is far from anywhere
            for (size_t n = 0; n < marks.size() && !near; n += 8)
                near = std::hypot(p.x - marks[n]->centre.x, p.z - marks[n]->centre.z) < REACH + 3 * CELL + 100;
            if (!near) continue;
            double weight = 0, height = 0, grass = 0, away = 1e18, ground = 1e18;
            for (const RoadPoint* mark : marks) {
                const double x = p.x - mark->centre.x, z = p.z - mark->centre.z, square = x * x + z * z;
                away = std::fmin(away, square);
                // Bridges cross over the land and do not shape it.
                const double share = 1 / ((square + 1) * (square + 1));
                if (mark->bridge) continue;
                ground = std::fmin(ground, square);
                weight += share, height += share * mark->height, grass += share * (mark->scenery == Scenery::FOREST);
            }
            Spot& spot = spots[(size_t)k * across + i];
            spot.away = (float)std::sqrt(away);
            if (spot.away > REACH + 3 * CELL) continue;
            height /= weight, grass /= weight;
            height += (3 + 24 * grass) * smooth(edge + 20, 170, spot.away) * hills(p);

            for (const Path& path : track.paths) {
                const PathSpot near = nearestOn(path, p);
                if (path.kind == Path::RIVER) {
                    if (near.away > 30) height = std::fmax(height, near.height + 1.5 - 0.4 * std::fmax(0, near.away - 45));
                    height = std::fmin(height, near.height - 2.5 + 0.45 * std::fmax(0, near.away - RIVER_WIDTH));
                } else if (std::sqrt(ground) > edge + 24) {     // under a road it goes through a tunnel
                    height = std::fmin(height, near.height - 1.2 + 0.8 * std::fmax(0, near.away - 19));
                }
            }
            // Close to a road it stays just below it, so that it never shows through.
            if (spot.away < edge + PAVEMENT_FLAT + 1.5 * CELL + 7)
                for (const RoadPoint& mark : dense) {
                    const double x = p.x - mark.centre.x, z = p.z - mark.centre.z;
                    const double along = x * mark.dir.x + z * mark.dir.z, aside = std::fabs(z * mark.dir.x - x * mark.dir.z);
                    if (aside < edge + PAVEMENT_FLAT + 1.5 * CELL && std::fabs(along) < 3 + 0.35 * aside)
                        height = std::fmin(height, mark.height + mark.slope * along - (mark.bridge ? 1.4 : 0.5));
                }
            spot.height = (float)height, spot.grass = (float)grass;
        }
}

double Land::heightAt(Vec2 p) const {
    const double x = clamp((p.x - corner.x) / CELL, 0, across - 1.001), z = clamp((p.z - corner.z) / CELL, 0, down - 1.001);
    const int i = (int)x, k = (int)z;
    const double u = x - i, v = z - k;
    const double a = spot(i, k).height, b = spot(i + 1, k).height, c = spot(i + 1, k + 1).height, d = spot(i, k + 1).height;
    return u > v ? a + (b - a) * u + (c - b) * v : a + (d - a) * v + (c - d) * u;      // the two triangles it is drawn with
}

double Land::grassAt(Vec2 p) const {
    const int i = (int)clamp(std::round((p.x - corner.x) / CELL), 0, across - 1), k = (int)clamp(std::round((p.z - corner.z) / CELL), 0, down - 1);
    return spot(i, k).grass;
}

void Land::lay(MeshBuilder& mesh) const {
    const auto put = [&](int i, int k) {
        const Spot& s = spot(i, k);
        const auto rise = [&](int di, int dk) {
            const Spot &a = spot(std::max(i - di, 0), std::max(k - dk, 0)), &b = spot(std::min(i + di, across - 1), std::min(k + dk, down - 1));
            return (float)((b.height - a.height) / (2 * CELL));
        };
        const float x = -rise(1, 0), z = -rise(0, 1), length = std::sqrt(x * x + 1 + z * z);
        const Vec2 p = place(i, k);
        mesh.vertex({(float)p.x, s.height, (float)p.z}, {0, (unsigned char)(255 * s.grass), 0, 255}, {0, 0}, {x / length, 1 / length, z / length});
    };
    const auto square = [&](int i, int k, int size) {
        put(i, k), put(i + size, k), put(i + size, k + size);
        put(i, k), put(i + size, k + size), put(i, k + size);
    };
    // Larger squares do further out, where the haze hides the seams.
    for (int k = 0; k + 3 < down; k += 3)
        for (int i = 0; i + 3 < across; i += 3) {
            float nearest = 1e9f, furthest = 0;
            for (int n = 0; n < 16; n++) nearest = std::fmin(nearest, spot(i + n % 4, k + n / 4).away), furthest = std::fmax(furthest, spot(i + n % 4, k + n / 4).away);
            if (furthest > REACH) continue;
            if (nearest > 150) square(i, k, 3);
            else for (int n = 0; n < 9; n++) square(i + n % 3, k + n / 3, 1);
        }
}
