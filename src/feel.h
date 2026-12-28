// The sense of speed: camera, gears, shaking and smoke. All for show: none of
// this reaches the simulation.
#pragma once

#include <vector>

#include "sim.h"

struct Puff {
    Vec2 pos, vel;
    double age, life, size;
    double charge;          // mini turbo saved up when it was made, for its colour
};

constexpr double CAMERA_BACK = 11.5, CAMERA_HEIGHT = 6;     // metres, at rest

struct Feel {
    double heading = 0;     // where the camera faces
    double push = 0;        // acceleration, smoothed: 1 flat out, -1 hard braking
    double kick = 0;        // 1 at a gear change, then dies away
    double boost = 0;       // nitrous burning, eased in and out: 0 to 1
    double jolt = 0;        // 1 as the nitrous lights, then dies away
    double turbo = 0;       // mini turbo pushing, eased in: 0 to 1
    double fired = 0;       // how much of it there was when it last went off
    int gear = 1;
    int shakeX = 0, shakeY = 0;     // how far to move the whole picture, in game pixels
    double skid = 0;        // how much the tyres are sliding: 0 to 1, for the sound
    double clock = 0;       // seconds since the page opened
    std::vector<Puff> puffs;

    void reset();
    void update(double seconds);
    double revs() const;    // 0 to 1

private:
    double shakeClock = 0, smokeClock = 0, lastTurbo = 0;
    bool snap = true;
    void moveCamera(double seconds);
    void makePuffs(double seconds);
};

double shareOfTopSpeed();
