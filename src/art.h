// Where each picture sits in art/sprites.png, in pixels, and how tall it stands
// in the world, in metres.
//
// Pixels that are three quarters opaque shine by themselves: they stay bright in
// the dark.
#pragma once

struct Art {
    short x, y, w, h;
    float metres;
};

namespace art {
constexpr Art LAMP = {32, 0, 24, 80, 8};    // its pole is LAMP_POLE left of the middle, its light LAMP_HEAD right of it
constexpr double LAMP_POLE = 0.75, LAMP_HEAD = 0.55;
constexpr Art MARKER = {108, 0, 6, 20, 1.2f}, BOARD = {60, 0, 44, 40, 4.2f}, BOARD_BACK = {60, 42, 44, 40, 4.2f};
constexpr Art CONE = {118, 0, 12, 14, 0.8f}, BIN = {134, 0, 14, 18, 1.2f}, CRATES = {372, 0, 26, 24, 1.7f};
constexpr Art BARRIER = {328, 0, 40, 17, 1.1f}, BIKE = {290, 0, 34, 21, 1.3f}, STALL = {196, 0, 46, 40, 3};
constexpr Art VENDING_RED = {152, 0, 18, 28, 2.2f}, VENDING_BLUE = {174, 0, 18, 28, 2.2f};
constexpr Art HOLO_HEART = {246, 0, 18, 34, 2.7f}, HOLO_GEM = {268, 0, 18, 34, 2.7f};
// Tall enough for the banner to pass over the camera and not hide the road.
constexpr Art POST_NEXT = {0, 0, 8, 80, 10}, POST_DONE = {10, 0, 8, 80, 10}, POST_FINISH = {20, 0, 8, 80, 10};
constexpr Art BANNER_NEXT = {244, 40, 168, 20, 2.4f}, BANNER_DONE = {244, 62, 168, 20, 2.4f}, BANNER_FINISH = {0, 88, 168, 20, 2.4f};
constexpr Art SMOKE[] = {{108, 44, 16, 16, 0}, {126, 44, 16, 16, 0}, {144, 44, 16, 16, 0}, {162, 44, 16, 16, 0}};
// The smoke of a drift that saves up turbo, from the least to the most.
constexpr int TURBO_STEPS = 9;
constexpr Art turboSmoke(int step, int frame) { return {(short)(step * 18), (short)(176 + frame * 18), 16, 16, 0}; }
constexpr Art FLAME[] = {{184, 42, 12, 32, 0}, {198, 42, 12, 32, 0}, {212, 42, 12, 32, 0}, {226, 42, 12, 32, 0}};   // from the pipe at the top to its tip

// Building fronts, 3 metres to a floor with the street at the bottom. A lower
// building shows only the bottom of one. Far away the smaller picture is used,
// because the details of the larger one would only flicker.
struct Front {
    Art near, far, roof;
};
constexpr Art ROOF_PLAIN = {436, 88, 64, 6, 1.5f}, ROOF_PINK = {436, 96, 64, 6, 1.5f}, ROOF_CYAN = {436, 104, 64, 6, 1.5f};
constexpr Front frontAt(short i, Art roof) { return {{(short)(i * 64), 256, 64, 256, 64}, {(short)(i * 32), 512, 32, 128, 64}, roof}; }
constexpr Front FRONTS[] = {frontAt(0, ROOF_PLAIN), frontAt(1, ROOF_PLAIN), frontAt(2, ROOF_PINK), frontAt(3, ROOF_PLAIN),
                            frontAt(4, ROOF_CYAN), frontAt(5, ROOF_PINK), frontAt(6, ROOF_PLAIN), frontAt(7, ROOF_PINK)};
constexpr double BUILDING_WIDTH = 16, FLOOR_HEIGHT = 3;

// Things that hang over the street, and the colour they glow in.
struct Sign {
    Art art;
    unsigned glow = 0;
};
constexpr Sign BLADES[] = {     // these stick out from a wall and read from top to bottom
    {{0, 112, 14, 45, 9}, 0xF64}, {{16, 112, 14, 35, 7}, 0xF5B}, {{32, 112, 14, 45, 9}, 0x4DF}, {{48, 112, 14, 35, 7}, 0x5E9},
    {{64, 112, 11, 32, 6.4f}, 0xF5B}, {{77, 112, 14, 35, 7}, 0x96F}, {{93, 112, 15, 31, 6.2f}, 0xF43}, {{110, 112, 14, 35, 7}, 0x4DF},
    {{126, 112, 14, 35, 7}, 0xFB4}, {{142, 112, 14, 25, 5}, 0xF43}};
constexpr Sign SCREENS[] = {    // these stand on a roof
    {{176, 112, 64, 42, 9}, 0xF5B}, {{242, 112, 64, 42, 9}, 0x4DF}, {{308, 112, 64, 42, 9}, 0x96F}, {{374, 112, 64, 42, 9}, 0xF5B}};
constexpr Sign BRIDGE = {{172, 88, 128, 18, 4.5f}, 0x4DF}, LANTERNS = {{304, 88, 128, 18, 4.5f}, 0xF43};
}
