// The car, as a small 3D model. The game never shows it directly: it is drawn
// at pixel size from a fixed set of angles, like the sprite sheets of the time.
#pragma once

#include "raylib.h"

struct CarModel {
    Mesh body, tailLights, brakeLights, wheel, shadow;
    void build();
};

// Where things sit, in metres: x is forward, y up and z to the right.
constexpr float AXLE_REAR = -1.36f, AXLE_FRONT = 1.34f, WHEEL_SIDE = 0.90f, WHEEL_RADIUS = 0.36f;
constexpr float EXHAUST_BACK = -2.26f, EXHAUST_SIDE = 0.15f, EXHAUST_HEIGHT = 0.42f;
