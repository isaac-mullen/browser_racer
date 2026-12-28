// Small helpers for the drawing code.
#pragma once

#include <cmath>
#include <cstdint>

#include "sim.h"

inline double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
inline double speedOf(const Car& car) { return std::hypot(car.vel.x, car.vel.z); }

// A spot some way forward and to the right of p, for something facing `heading`.
inline Vec2 offset(Vec2 p, double heading, double forward, double right) {
    const double x = std::cos(heading), z = std::sin(heading);
    return {p.x + x * forward - z * right, p.z + z * forward + x * right};
}

// Only for looks, so it need not repeat from run to run.
inline double chance() {
    static uint32_t n = 2463534242u;
    n ^= n << 13, n ^= n >> 17, n ^= n << 5;
    return n / 4294967296.0;
}
