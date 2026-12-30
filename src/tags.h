// What each corner of the ground tells the shader that draws it, in its colour:
//
// Red: full on and beside a road with street lamps.
// Green: how light concrete is and how grassy other ground. On a road it is full where the
//   kerb is striped.
// Blue: full for the pavement along a road, none for open ground.
// Alpha: none inside a tunnel.
#pragma once

#include <cmath>

#include "land.h"
#include "raylib.h"

namespace tag {
constexpr double SWEEP = 1.0 / 130;     // bends from here on get a striped kerb
constexpr Color WATER = {0, 0, 0, 255};

inline unsigned char full(bool yes) { return yes ? 255 : 0; }
inline bool hasLamps(const RoadPoint& p) { return !p.tunnel && !p.dirt && p.scenery != Scenery::WOODS; }
inline Color road(const RoadPoint& p) { return {full(hasLamps(p)), full(std::fabs(p.bend) > SWEEP), 0, full(!p.tunnel)}; }
inline Color pavement(const RoadPoint& p) {
    return {full(hasLamps(p)), full(p.scenery == Scenery::FOREST || p.scenery == Scenery::WOODS), 255, full(!p.tunnel)};
}
inline Color open(double grass) { return {0, (unsigned char)(255 * grass), 0, 255}; }
inline Color concrete(int light) { return {0, (unsigned char)light, 0, 255}; }
inline Color lining(int light) { return {0, (unsigned char)light, 0, 0}; }      // of a tunnel: 255 is a lamp
}
