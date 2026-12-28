// The colours of the night: sky, haze and neon. It is always the same city. A
// theme never touches the racing, so a track drives the same in any of them.
#pragma once

#include <vector>

#include "raylib.h"

struct Theme {
    const char* name;
    Color high, middle, low;        // the sky from its top to the horizon
    Color moonTint, skylineTint;    // over the pictures in front of it
    Color light;                    // what falls from the sky
    Color left, right;              // street lamps on each side
    Color haze;                     // far things fade into this
};

extern const std::vector<Theme> THEMES;
