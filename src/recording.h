// A run as it looked, which is what a ghost is made of. The leaderboard records the run of
// whoever is fastest while it checks it (sim_api.cpp), and the game shows it (ghost.cpp).
//
// It says where the car was and not what was pressed. So it still fits when the handling has
// changed, and it cannot simply be handed in again under another name.
#pragma once

#include <cmath>
#include <cstdint>

#include "sim.h"

// The first four bytes are this number, and the rest are poses. The leaderboard keeps a
// recording through many versions of the game. So if its shape ever changes, change this
// number too, and the game leaves out those that it cannot read any more.
constexpr uint32_t RECORDING_FORMAT = 1;

constexpr int POSE_TICKS = 6;           // from one pose to the next. The first is when the countdown begins
constexpr double HEADING_STEP = 2 * 3.14159265358979 / 65536;

struct Pose {
    int32_t x, z;                       // in millimetres
    uint16_t heading;                   // in steps of the above, which go round and round
    uint16_t segment;                   // of the track that the car is on
    int8_t side;                        // which way it drifts: -1 left, 1 right, 0 not at all
    int8_t turning, steer;              // as in Car, but 127 is all the way
    int8_t spare;
};
static_assert(sizeof(Pose) == 16);

inline Pose poseOf(const Run& run) {
    const Car& car = run.car;
    const auto whole = [](double value, double scale) { return (int32_t)std::lround(value * scale); };
    return {whole(car.pos.x, 1000), whole(car.pos.z, 1000), (uint16_t)whole(car.heading, 1 / HEADING_STEP), (uint16_t)run.nearest,
            (int8_t)(car.side ? car.side : car.slideFor), (int8_t)whole(car.turning, 127), (int8_t)whole(car.steer, 127), 0};
}
