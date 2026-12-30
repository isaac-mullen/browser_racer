// Small helpers for the drawing code.
#pragma once

#include <cmath>
#include <cstdint>

#include "sim.h"

inline double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
inline double speedOf(const Car& car) { return std::hypot(car.vel.x, car.vel.z); }

// How hard a mini turbo or a good start pushes right now: 1 is as hard as a full turbo at first, or harder.
inline double boostOf(const Car& car, const Tuning& t) { return clamp(std::fmax(car.turbo, car.launch * t.startPower / t.turboPower), 0, 1); }

inline double wrapAngle(double angle) { return std::atan2(std::sin(angle), std::cos(angle)); }

// Only for looks, so it need not repeat from run to run.
inline double chance() {
    static uint32_t n = 2463534242u;
    n ^= n << 13, n ^= n >> 17, n ^= n << 5;
    return n / 4294967296.0;
}

// The same numbers for everyone, so the scenery is part of the track.
inline uint32_t scramble(uint32_t n) {
    n = (n ^ n >> 16) * 0x45d9f3bu;
    n = (n ^ n >> 16) * 0x45d9f3bu;
    return n ^ n >> 16;
}
