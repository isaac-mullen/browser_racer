// Turns a track into a world to drive through: ground, buildings, woods, mountains,
// trains, signs and a small map.
#pragma once

#include <vector>

#include "art.h"
#include "land.h"
#include "raylib.h"
#include "sim.h"

// How much light falls on a spot from the street lamps on each side of the road,
// 0 to 1.
struct Lamplight {
    double left = 0, right = 0;
};

// How well something that shines still does so. In the abandoned city little does.
enum Power : uint8_t { DEAD, FAILING, WORKING };

// A picture standing on the ground, always facing the camera.
struct Prop {
    const Art* art;
    Vector3 pos;
    double metres;          // how tall
    bool flip = false;
    Vec2 facing;            // boards only: the way traffic goes past them
    Lamplight lit;
    double sky = 1;         // and how much from the sky: less of it gets down between tall trees
    Power power = WORKING;
};
inline bool isFish(const Prop& prop) { return prop.art == &art::KOI[0] || prop.art == &art::KOI[1]; }     // made of light

// A square tower with the same front on all four sides.
struct Building {
    const art::Front* front;
    Vec2 centre, dir;       // dir: along the road beside it
    int side;               // of the road: -1 left, 1 right
    int row;                // 0 for those along the street, more for those behind
    double height;          // from its foot
    double foot, base;      // the ground at its door, and at its lowest corner
    bool abandoned;
};

// A flat picture up in the air between two spots, left and right as a driver sees
// it. What crosses the road is above the camera there, so it can never hide the road.
struct Hanging {
    const art::Sign* sign;
    Vec2 left, right;
    double bottom, metres;
    Power power = WORKING;
};

struct Lamp {
    Vector3 pos, head;      // the middle of its picture, and the light itself
    int side;
    bool lit;
};

struct TrainLine {
    std::vector<Vector3> points;    // of the rails
    std::vector<double> along;
    double speed;

    double length() const { return along.back(); }
    Vector3 at(double metres) const;
};

// What the ground, the roads and everything built on them can be made of. The order is the
// one that they are drawn in: what is in front goes first, so that little is painted twice.
enum Ground { STONE, TARMAC, DIRT, TOWN, WILD, RIVER, SEA, GROUNDS };

struct World {
    Land land;
    Mesh ground[GROUNDS];
    Mesh startLine, finishLine, checkpointLine;
    Mesh checkpointRing;    // takes the place of the posts and the banner in a tunnel
    std::vector<Prop> props;
    std::vector<Building> buildings;
    std::vector<Hanging> hangings;
    std::vector<Lamp> lamps;
    std::vector<TrainLine> trains;
    std::vector<Vector3> fireflies, tunnelLamps, beacons;      // the last are red, on top of towers
    Texture2D map;

    void build(const Track& track);
    Lamplight lamplight(Vec2 p) const;
    // How high the ground is under a car on that segment of the track, or beside it.
    double floorAt(const Track& track, Vec2 p, int segment) const;
    Vector2 onMap(Vec2 p) const { return {(float)((p.x - mapCorner.x) * mapScale), (float)((p.z - mapCorner.z) * mapScale)}; }

private:
    Vec2 mapCorner;
    double mapScale = 1;
};
