// The lie of the land: the road as a list of points, and the ground around it.
#pragma once

#include <vector>

#include "mesh.h"
#include "sim.h"

// A centreline sample with what is needed to lay things beside it.
struct RoadPoint {
    Vec2 centre, dir;
    double along;       // metres from the beginning of the road
    double bend;        // 1 / radius, positive to the right
    double height;
    double slope;       // metres up for each metre along
    double rail;        // how far to the side a rail stands, or 0
    bool bridge;
    Scenery scenery;

    Vec2 beside(double right) const { return {centre.x - dir.z * right, centre.z + dir.x * right}; }
};
std::vector<RoadPoint> roadPoints(const Track& track);

// How far a spot is from the middle of a train line or river, and how high that is there.
struct PathSpot {
    double away, height;
};
PathSpot nearestOn(const Path& path, Vec2 p);

constexpr double PAVEMENT_FLAT = 5;     // metres from the kerb that are level with the road
constexpr double PAVEMENT_END = 13;     // and where it has sloped down to the ground around it
constexpr double RIVER_WIDTH = 24;      // from the middle to the foot of the bank

// Ground that meets every road that is not on a bridge and rises into hills between
// woods. Rivers and train lines cut their way through it.
class Land {
    static constexpr double CELL = 12, REACH = 430;
    Vec2 corner;
    int across = 0, down = 0;
    struct Spot {
        float height, grass, away;
    };
    std::vector<Spot> spots;
    const Spot& spot(int i, int k) const { return spots[(size_t)k * across + i]; }
    Vec2 place(int i, int k) const { return {corner.x + i * CELL, corner.z + k * CELL}; }

public:
    void build(const Track& track, const std::vector<RoadPoint>& road, double edge);
    double heightAt(Vec2 p) const;
    double grassAt(Vec2 p) const;   // 1 in the woods, 0 in the city
    void lay(MeshBuilder& mesh) const;
};
