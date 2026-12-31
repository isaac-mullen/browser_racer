// The sense of speed: camera, gears, shaking and smoke. All for show: none of
// this reaches the simulation.
#pragma once

#include <vector>

#include "raylib.h"
#include "sim.h"

struct Puff {
    Vector3 pos, vel;
    double age, life, size;
    double charge;          // mini turbo saved up when it was made, for its colour
};

constexpr double CAMERA_BACK = 11.5;    // metres, at rest
constexpr double HANG_OUT = 0.38;       // radians, in the hardest drift

// Goes after a goal that may jump: it sets off gently, hurries, and comes to rest
// without going too far.
struct Glide {
    double at = 0, speed = 0;
    void follow(double goal, double haste, double seconds);     // takes about 4 / haste seconds
};

// How a car is drawn. A drift looks wilder than it drives: the car is turned further round
// than it is, and more so in a harder turn, but still a little when it is steered against.
// The physics know nothing of this.
struct Stance {
    Glide hang;             // how much further round, in radians
    double roll = 0;        // how far round its wheels have turned
    double steer = 0, speed = 0;
    void update(int side, double turning, double steer, double speed, double seconds);
};

struct Feel {
    double heading = 0;     // where the camera faces
    double pitch = 0;       // and how far up
    double push = 0;        // acceleration, smoothed: 1 flat out, -1 hard braking
    double kick = 0;        // 1 at a gear change, then dies away
    double boost = 0;       // nitrous burning, eased in and out: 0 to 1
    double jolt = 0;        // 1 as the nitrous lights, then dies away
    double turbo = 0;       // mini turbo or a good start pushing, eased in: 0 to 1
    double idle = 0;        // how high the engine revs before the start: 0 to 1
    double fired = 0;       // how full a turbo or how good a start that was, for its colour: 0 to 1
    Stance stance;          // of the player's car
    int gear = 1;
    bool slowing = false;   // on the brake or off the gas, for the brake lights
    int shakeX = 0, shakeY = 0;     // how far to move the whole picture, in game pixels
    double skid = 0;        // how much the tyres are sliding: 0 to 1, for the sound
    double clear = 0;       // how far one can see through the haze here, in metres
    double under = 0;       // how much of the light is that of a tunnel: 0 to 1
    double woods = 0;       // how deep in the woods it is: 0 to 1
    double clock = 0;       // seconds since the page opened
    std::vector<Puff> puffs;

    void reset();
    void update(double seconds);
    double revs() const;    // 0 to 1

private:
    double shakeClock = 0, smokeClock = 0, lastTurbo = 0;
    Glide width, back;      // of the camera: how much it sees, in degrees, and how far behind it is
    Vec2 seen, late;        // slides of the car that it knows of, and how far it has yet to follow
    bool snap = true;
    void lookAround(double seconds);
    void moveCamera(double seconds);
    void makePuffs(double seconds);
};

double shareOfTopSpeed();
