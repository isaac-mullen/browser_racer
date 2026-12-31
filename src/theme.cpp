#include "theme.h"

#include "mesh.h"

// web/menu.js says which of these a track wears at first. The T key goes through them in
// this order.
const std::vector<Theme> THEMES = {
    {
        .name = "Neon",
        .high = rgb(0x103), .middle = rgb(0x417), .low = rgb(0xC4A),
        .moonTint = {255, 215, 245, 255}, .skylineTint = {255, 235, 255, 255},
        .light = {105, 92, 175, 255}, .left = rgb(0xF4A), .right = rgb(0x3CF), .haze = rgb(0x426),
    },
    {
        .name = "Midnight",
        .high = rgb(0x012), .middle = rgb(0x125), .low = rgb(0x38B),
        .moonTint = {215, 235, 255, 255}, .skylineTint = {165, 200, 255, 255},
        .light = {85, 110, 185, 255}, .left = rgb(0x4CF), .right = rgb(0xA8F), .haze = rgb(0x136),
    },
    {
        .name = "Acid",
        .high = rgb(0x012), .middle = rgb(0x135), .low = rgb(0x2A9),
        .moonTint = {205, 255, 220, 255}, .skylineTint = {185, 215, 255, 255},
        .light = {85, 112, 150, 255}, .left = rgb(0x4F8), .right = rgb(0xFD4), .haze = rgb(0x225),     // green haze would turn towers into trees
    },
    {
        .name = "Ember",
        .high = rgb(0x112), .middle = rgb(0x512), .low = rgb(0xE63),
        .moonTint = {255, 190, 140, 255}, .skylineTint = {255, 175, 140, 255},
        .light = {135, 88, 115, 255}, .left = rgb(0xF43), .right = rgb(0xFB3), .haze = rgb(0x513),
    },
};
