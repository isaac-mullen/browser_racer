#include "land.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "maths.h"
#include "tags.h"

static Road roadOf(const Track& track, const Way& way, double along) {
    const auto& line = track.line;
    const auto direction = [&](int from, int to) {
        const Vec2 a = line[std::max(from, way.first)], b = line[std::min(to, way.last)];
        const double x = b.x - a.x, z = b.z - a.z, length = std::hypot(x, z);
        return Vec2{x / length, z / length};
    };
    Road road;
    for (int i = way.first; i <= way.last; i++) {
        if (i > way.first) along += std::hypot(line[i].x - line[i - 1].x, line[i].z - line[i - 1].z);
        double bend = 0;
        if (i >= way.first + 4 && i + 4 <= way.last) {
            const Vec2 in = direction(i - 4, i), out = direction(i, i + 4);
            const double span = std::hypot(line[i + 4].x - line[i - 4].x, line[i + 4].z - line[i - 4].z);
            bend = std::atan2(in.x * out.z - in.z * out.x, in.x * out.x + in.z * out.z) * 2 / span;
        }
        const int before = std::max(i - 1, way.first), after = std::min(i + 1, way.last);
        const double slope = (track.height[after] - track.height[before]) / std::hypot(line[after].x - line[before].x, line[after].z - line[before].z);
        road.push_back({line[i], direction(i - 1, i + 1), along, bend, track.height[i], slope, track.halfWidth - way.narrower + KERB_WIDTH,
                        {track.rail[0][i], track.rail[1][i]}, (bool)track.bridge[i], (bool)track.tunnel[i], way.dirt, track.scenery[i], i});
    }
    return road;
}

std::vector<Road> roadsOf(const Track& track) {
    std::vector<Road> roads;
    for (const Way& way : track.ways) roads.push_back(roadOf(track, way, way.first ? roads[0][way.from].along : 0));
    return roads;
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

double inlandOf(const Track& track, Vec2 p) {
    double best = -1e9;
    bool sea = false;
    for (const Path& shore : track.paths) {
        if (shore.kind != Path::SEA) continue;
        sea = true;
        double nearest = 1e18, inland = 0;
        for (size_t i = 1; i < shore.points.size(); i++) {
            const Vec2 a = shore.points[i - 1].pos, b = shore.points[i].pos;
            const double x = b.x - a.x, z = b.z - a.z, u = p.x - a.x, v = p.z - a.z, square = x * x + z * z;
            const double t = clamp((u * x + v * z) / square, 0, 1), dx = u - x * t, dz = v - z * t;
            if (dx * dx + dz * dz > (nearest + 1e-6) * (nearest + 1e-6)) continue;
            // Where two stretches meet, the one that it is more to the side of tells which side that is.
            const double away = std::sqrt(dx * dx + dz * dz), side = (u * z - v * x) / std::sqrt(square);
            if (away > nearest - 1e-6 && std::fabs(side) < std::fabs(inland)) continue;
            nearest = std::min(away, nearest), inland = side;
        }
        best = std::fmax(best, inland < 0 ? -nearest : nearest);    // an island is land too
    }
    return sea ? best : 1e9;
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

// Mountains with sharp ridges, 0 to 1.
static double ridges(Vec2 p) {
    const double a = 1 - std::fabs(std::sin(p.x / 118 + 1.4 * std::sin(p.z / 151))), b = 1 - std::fabs(std::sin(p.z / 96 + 1.2 * std::sin(p.x / 173 + 2)));
    const double c = 1 - std::fabs(std::sin((p.x - 0.7 * p.z) / 37 + 2 * a));
    return clamp(0.5 * a + 0.38 * b + 0.18 * c, 0, 1);
}

void Land::build(const Track& track, const std::vector<Road>& roads) {
    Vec2 low = roads[0][0].centre, high = low;
    for (const Road& road : roads)
        for (const RoadPoint& p : road) {
            low = {std::fmin(low.x, p.centre.x), std::fmin(low.z, p.centre.z)};
            high = {std::fmax(high.x, p.centre.x), std::fmax(high.z, p.centre.z)};
        }
    corner = {low.x - REACH, low.z - REACH};
    across = (int)std::ceil((high.x - low.x + 2 * REACH) / CELL / 3) * 3 + 1;
    down = (int)std::ceil((high.z - low.z + 2 * REACH) / CELL / 3) * 3 + 1;
    spots.assign((size_t)across * down, {0, 0, 1e9f, false});
    mouths.clear();
    for (const Road& road : roads)
        for (size_t i = 1; i + 1 < road.size(); i++) {
            const RoadPoint& p = road[i];
            if (!p.tunnel) continue;
            if (!road[i - 1].tunnel) mouths.push_back({p.centre, p.dir, p.edge, p.index});
            if (!road[i + 1].tunnel) mouths.push_back({p.centre, {-p.dir.x, -p.dir.z}, p.edge, p.index});
        }
    seaLevel = -1000;
    for (const Path& path : track.paths) if (path.kind == Path::SEA) seaLevel = path.points[0].height;

    // The run-off at either end is one long piece, so it needs marks of its own. Every
    // few metres of road is plenty for the overall shape.
    Road dense;
    std::vector<const RoadPoint*> marks;
    for (const Road& road : roads)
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
    for (const RoadPoint& p : dense)
        if (marks.empty() || std::fabs(p.along - marks.back()->along) > 9) marks.push_back(&p);
    const double edge = roads[0][0].edge;

    for (int k = 0; k < down; k++)
        for (int i = 0; i < across; i++) {
            const Vec2 p = place(i, k);
            bool near = false;      // a quick look first, for most of a long track is far from anywhere
            for (size_t n = 0; n < marks.size() && !near; n += 8) {
                const double x = p.x - marks[n]->centre.x, z = p.z - marks[n]->centre.z, far = REACH + 3 * CELL + 100;
                near = x * x + z * z < far * far;
            }
            if (!near) continue;
            double weight = 0, height = 0, grass = 0, wild = 0, rocky = 0, away = 1e18, ground = 1e18;
            for (const RoadPoint* mark : marks) {
                const double x = p.x - mark->centre.x, z = p.z - mark->centre.z, square = x * x + z * z;
                away = std::min(away, square);
                // Bridges cross over the land and do not shape it. A tunnel has all of it above.
                const double share = 1 / ((square + 1) * (square + 1));
                if (mark->bridge) continue;
                ground = std::min(ground, square);
                weight += share, height += share * (mark->height + (mark->tunnel ? TUNNEL_COVER : 0));
                grass += share * (mark->scenery == Scenery::FOREST || mark->scenery == Scenery::WOODS), wild += share * mark->wild();
                rocky += share * (mark->scenery == Scenery::MOUNTAIN);
            }
            Spot& spot = spots[(size_t)k * across + i];
            spot.away = (float)std::sqrt(away);
            if (spot.away > REACH + 3 * CELL) continue;
            height /= weight, grass /= weight, wild /= weight, rocky /= weight;
            const double inland = inlandOf(track, p);
            if (wild < 0.5) height += (3 + 24 * grass) * smooth(edge + 20, 170, spot.away) * hills(p);
            else height += (38 + 74 * rocky) * smooth(edge + 12, 165 - 55 * rocky, spot.away) * smooth(30, 130, inland) * (0.25 + 0.75 * ridges(p));

            for (const Path& path : track.paths) {
                if (path.kind == Path::SEA) continue;
                const PathSpot near = nearestOn(path, p);
                if (path.kind == Path::RIVER) {
                    if (near.away > 30) height = std::fmax(height, near.height + 1.5 - 0.4 * std::fmax(0, near.away - 45));
                    height = std::fmin(height, near.height - 2.5 + 0.45 * std::fmax(0, near.away - RIVER_WIDTH));
                } else if (path.kind == Path::TRAIN && std::sqrt(ground) > edge + 24) {     // under a road it goes through a tunnel
                    height = std::fmin(height, near.height - 1.2 + 0.8 * std::fmax(0, near.away - 19));
                }
            }
            // It drops to the sea in cliffs.
            if (inland < 1e8) height = std::fmin(height, seaLevel - 4 + (inland > 0 ? 1.3 : 0.5) * inland);

            // Close to a road it stays just below it, so that it never shows through. In the
            // wild it does not fall away from under one either, and covers every tunnel.
            if (spot.away < edge + PAVEMENT_FLAT + 1.5 * CELL + 7 + 30 * (wild > 0.5)) {
                double least = -1e9, most = 1e9;
                // A road that runs into a tunnel does not hold down what is above that.
                const auto goesUnder = [&](const RoadPoint& mark) {
                    for (const Mouth& mouth : mouths)
                        if (std::abs(mark.index - mouth.index) < 14 && (p.x - mouth.pos.x) * mouth.into.x + (p.z - mouth.pos.z) * mouth.into.z > 3) return true;
                    return false;
                };
                for (const RoadPoint& mark : dense) {
                    const double x = p.x - mark.centre.x, z = p.z - mark.centre.z;
                    if (x * x + z * z > 80 * 80) continue;
                    const double along = x * mark.dir.x + z * mark.dir.z, aside = std::fabs(z * mark.dir.x - x * mark.dir.z), out = aside - mark.edge;
                    if (std::fabs(along) > 3 + 0.35 * aside) continue;
                    const double level = mark.height + mark.slope * along;
                    if (mark.tunnel) {
                        if (out < 42) least = std::fmax(least, level + TUNNEL_COVER - 6 - 1.1 * std::fmax(0, out - 14));
                        continue;
                    }
                    if (out < PAVEMENT_FLAT + 1.5 * CELL && !goesUnder(mark)) most = std::fmin(most, level - (mark.bridge ? 1.4 : 0.5));
                    if (mark.wild() && !mark.bridge && out < 40) least = std::fmax(least, level - 0.5 - 1.7 * std::fmax(0, out - 3));
                }
                height = std::fmin(std::fmax(height, least), most);
            }
            spot.height = (float)height, spot.grass = (float)grass, spot.wild = wild > 0.5;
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

// Whether a square reaches from in front of a tunnel to on top of it. It would close the
// tunnel, so the rock face round its mouth takes the place of it.
bool Land::coversMouth(int i, int k) const {
    for (const Mouth& mouth : mouths) {
        double from = 1e9, to = -1e9, aside = 1e9;
        for (const auto& [a, b] : {std::pair{0, 0}, {1, 0}, {0, 1}, {1, 1}}) {
            const Vec2 p = place(i + a, k + b);
            const double x = p.x - mouth.pos.x, z = p.z - mouth.pos.z, along = x * mouth.into.x + z * mouth.into.z;
            from = std::fmin(from, along), to = std::fmax(to, along), aside = std::fmin(aside, std::fabs(z * mouth.into.x - x * mouth.into.z));
        }
        if (from < 3 && to > -1 && aside < mouth.half + 24) return true;
    }
    return false;
}

void Land::lay(MeshBuilder& town, MeshBuilder& wild) const {
    const auto put = [&](MeshBuilder& mesh, int i, int k) {
        const Spot& s = spot(i, k);
        const auto rise = [&](int di, int dk) {
            const Spot &a = spot(std::max(i - di, 0), std::max(k - dk, 0)), &b = spot(std::min(i + di, across - 1), std::min(k + dk, down - 1));
            return (float)((b.height - a.height) / (2 * CELL));
        };
        const float x = -rise(1, 0), z = -rise(0, 1), length = std::sqrt(x * x + 1 + z * z);
        const Vec2 p = place(i, k);
        mesh.vertex({(float)p.x, s.height, (float)p.z}, tag::open(s.grass), {0, 0}, {x / length, 1 / length, z / length});
    };
    const auto square = [&](int i, int k, int size) {
        MeshBuilder& mesh = spot(i, k).wild ? wild : town;
        put(mesh, i, k), put(mesh, i + size, k), put(mesh, i + size, k + size);
        put(mesh, i, k), put(mesh, i + size, k + size), put(mesh, i, k + size);
    };
    // Larger squares do further out, where the haze hides the seams.
    for (int k = 0; k + 3 < down; k += 3)
        for (int i = 0; i + 3 < across; i += 3) {
            float nearest = 1e9f, furthest = 0, highest = -1e9f;
            for (int n = 0; n < 16; n++) {
                const Spot& s = spot(i + n % 4, k + n / 4);
                nearest = std::fmin(nearest, s.away), furthest = std::fmax(furthest, s.away), highest = std::fmax(highest, s.height);
            }
            if (furthest > REACH || highest < seaLevel - 3) continue;
            if (nearest > 150) square(i, k, 3);
            else for (int n = 0; n < 9; n++) if (!coversMouth(i + n % 3, k + n / 3)) square(i + n % 3, k + n / 3, 1);
        }
}
