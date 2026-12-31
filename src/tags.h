// What each corner of the ground tells the shader that draws it, in its colour:
//
// Red: full on and beside a road whose street lamps work.
// Green: how light concrete is and how grassy other ground. On a road it is full where the
//   kerb is striped.
// Blue: full for the pavement along a road, none for open ground.
// Alpha: none inside a tunnel.
#pragma once

#include <cmath>

#include "land.h"
#include "maths.h"
#include "raylib.h"

// Street lamps stand this far apart, on alternate sides, counted along the road.
// The ground shader lights the road to match.
constexpr double LAMP_GAP = 32;

namespace tag {
constexpr double SWEEP = 1.0 / 130;     // bends from here on get a striped kerb
constexpr Color WATER = {0, 0, 0, 255};

inline unsigned char full(bool yes) { return yes ? 255 : 0; }
inline bool hasLamps(const RoadPoint& p) { return !p.tunnel && !p.dirt && p.scenery != Scenery::WOODS; }
// Whether the nearest one works. In the abandoned city most of them do not.
inline bool isLit(const RoadPoint& p) {
    return hasLamps(p) && (p.scenery != Scenery::RUINS || scramble(800 + (uint32_t)std::lround(p.along / LAMP_GAP)) % 100 < 35);
}
inline Color road(const RoadPoint& p) { return {full(isLit(p)), full(std::fabs(p.bend) > SWEEP), 0, full(!p.tunnel)}; }
inline Color pavement(const RoadPoint& p) {
    return {full(isLit(p)), full(p.scenery == Scenery::FOREST || p.scenery == Scenery::WOODS), 255, full(!p.tunnel)};
}
inline Color open(double grass) { return {0, (unsigned char)(255 * grass), 0, 255}; }
inline Color concrete(int light) { return {0, (unsigned char)light, 0, 255}; }
inline Color lining(int light) { return {0, (unsigned char)light, 0, 0}; }      // of a tunnel: 255 is a lamp
}
