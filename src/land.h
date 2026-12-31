// The lie of the land: every road as a list of points, and the ground around them.
#pragma once

#include <vector>

#include "mesh.h"
#include "sim.h"

// A centreline sample with what is needed to lay things beside it.
struct RoadPoint {
    Vec2 centre, dir;
    double along;       // metres from the beginning of the road. A branch counts on from where it leaves
    double bend;        // 1 / radius, positive to the right
    double height;
    double slope;       // metres up for each metre along
    double edge;        // how far to the side its kerb ends
    double rail[2];     // and how far a rail stands on the left and right, or 0
    bool bridge, tunnel, dirt;
    Scenery scenery;
    int index;          // of this point in the line of the track

    Vec2 beside(double right) const { return {centre.x - dir.z * right, centre.z + dir.x * right}; }
    bool raised() const { return bridge || tunnel; }    // the ground neither carries nor touches it
    bool wild() const { return scenery == Scenery::MOUNTAIN || scenery == Scenery::WOODS; }
};
using Road = std::vector<RoadPoint>;
std::vector<Road> roadsOf(const Track& track);      // the main road, then the branches

// How far a spot is from the middle of a train line or river, and how high that is there.
struct PathSpot {
    double away, height;
};
PathSpot nearestOn(const Path& path, Vec2 p);
// How far a spot is from the sea, or below 0 how far out in it. Far, if there is none.
double inlandOf(const Track& track, Vec2 p);

constexpr double PAVEMENT_FLAT = 5;     // metres from the kerb that are level with the road
constexpr double PAVEMENT_END = 13;     // and where it has sloped down to the ground around it
constexpr double RIVER_WIDTH = 24;      // from the middle to the foot of the bank
constexpr double TUNNEL_COVER = 24;     // metres of rock from the road in a tunnel to the ground above

// Ground that meets every road that is not on a bridge and rises into hills between
// woods, and into mountains by the sea. Rivers and train lines cut their way through it.
class Land {
    static constexpr double CELL = 12, REACH = 430;
    Vec2 corner;
    int across = 0, down = 0;
    double seaLevel = -1000;
    struct Spot {
        float height, grass, away;
        bool wild;
    };
    std::vector<Spot> spots;
    struct Mouth {          // of a tunnel
        Vec2 pos, into;     // into the rock
        double half;
        int index;          // of this point in the line of the track
    };
    std::vector<Mouth> mouths;
    bool coversMouth(int i, int k) const;
    const Spot& spot(int i, int k) const { return spots[(size_t)k * across + i]; }
    Vec2 place(int i, int k) const { return {corner.x + i * CELL, corner.z + k * CELL}; }

public:
    void build(const Track& track, const std::vector<Road>& roads);
    double heightAt(Vec2 p) const;
    double grassAt(Vec2 p) const;   // 1 in the woods, 0 in the city
    double sea() const { return seaLevel; }
    void lay(MeshBuilder& town, MeshBuilder& wild) const;
};
