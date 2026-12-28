// Turns a track into a city to drive through: ground, buildings, woods, trains,
// signs and a small map.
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

// A picture standing on the ground, always facing the camera.
struct Prop {
    const Art* art;
    Vector3 pos;
    double metres;          // how tall
    bool flip = false;
    Vec2 facing;            // boards only: the way traffic goes past them
    Lamplight lit;
};

// A square tower with the same front on all four sides.
struct Building {
    const art::Front* front;
    Vec2 centre, dir;       // dir: along the road beside it
    int side;               // of the road: -1 left, 1 right
    int row;                // 0 for those along the street, more for those behind
    double height;          // from its foot
    double foot, base;      // the ground at its door, and at its lowest corner
};

// A flat picture up in the air between two spots, left and right as a driver sees
// it. What crosses the road is above the camera there, so it can never hide the road.
struct Hanging {
    const art::Sign* sign;
    Vec2 left, right;
    double bottom, metres;
};

struct Lamp {
    Vector3 pos, head;      // the middle of its picture, and the light itself
    int side;
};

struct TrainLine {
    std::vector<Vector3> points;    // of the rails
    std::vector<double> along;
    double speed;

    double length() const { return along.back(); }
    Vector3 at(double metres) const;
};

struct World {
    Land land;
    Mesh ground, built;     // the land with its roads, and all that is made of concrete
    Mesh startLine, finishLine, checkpointLine;
    std::vector<Prop> props;
    std::vector<Building> buildings;
    std::vector<Hanging> hangings;
    std::vector<Lamp> lamps;
    std::vector<TrainLine> trains;
    std::vector<Vector3> fireflies;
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

// Street lamps stand this far apart, on alternate sides, counted along the road.
// The ground shader lights the road to match.
constexpr double LAMP_GAP = 32;
