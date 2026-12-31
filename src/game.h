// The game in progress, shared by the files that show it.
#pragma once

#include "feel.h"
#include "ghost.h"
#include "sim.h"
#include "theme.h"
#include "view.h"

struct Game {
    Track track;
    Tuning tuning;
    Run run;
    uint8_t input = 0;              // the latest
    int age = 0;                    // ticks since the countdown began
    const Theme* theme = nullptr;
    bool calm = false;              // the player has asked for less motion
    bool showMap = true;            // there is no room for it behind the menu

    Car car;                        // as drawn, somewhere between the last two ticks
    Frame frame;                    // and how it stands in the world
    Feel feel;
    Ghost ghost;
    View view;
};
extern Game game;
