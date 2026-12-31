// The ghost: a car without colours that drives the fastest run on the track again, next to
// the player's. It is only there to be seen, and the simulation never hears of it.
#pragma once

#include <cstdint>
#include <vector>

#include "feel.h"
#include "recording.h"
#include "view.h"

struct Ghost {
    std::vector<Pose> poses;    // of its run, or none if there is no ghost
    double heading = 0;         // right now,
    Frame frame;                // and how it stands in the world
    Stance stance;

    // Takes a recording for the track that is up. Returns whether it can be shown.
    bool load(const std::vector<uint8_t>& recording);
    // Goes to where it was so many ticks after its countdown began.
    void update(double ticks, double seconds);
};
