// Where each picture sits in art/sprites.png, in pixels, and how tall it stands
// in the world, in metres. art/winter.png has the same ones after a snowfall.
//
// Pixels that are three quarters opaque shine by themselves: they stay bright in
// the dark. They are inline, so that every file means the same thing by the address of one.
#pragma once

struct Art {
    short x, y, w, h;
    float metres;
};

namespace art {
inline constexpr Art LAMP = {32, 0, 24, 80, 8};    // its pole is LAMP_POLE left of the middle, its light LAMP_HEAD right of it
inline constexpr double LAMP_POLE = 0.75, LAMP_HEAD = 0.55;
inline constexpr Art MARKER = {108, 0, 6, 20, 1.2f}, BOARD = {60, 0, 44, 40, 4.2f}, BOARD_BACK = {60, 42, 44, 40, 4.2f};
inline constexpr Art CONE = {118, 0, 12, 14, 0.8f}, BIN = {134, 0, 14, 18, 1.2f}, CRATES = {372, 0, 26, 24, 1.7f};
inline constexpr Art BARRIER = {328, 0, 40, 17, 1.1f}, BIKE = {290, 0, 34, 21, 1.3f}, STALL = {196, 0, 46, 40, 3};
inline constexpr Art VENDING_RED = {152, 0, 18, 28, 2.2f}, VENDING_BLUE = {174, 0, 18, 28, 2.2f};
inline constexpr Art HOLO_HEART = {246, 0, 18, 34, 2.7f}, HOLO_GEM = {268, 0, 18, 34, 2.7f};
// Tall enough for the banner to pass over the camera and not hide the road.
inline constexpr Art POST_NEXT = {0, 0, 8, 80, 10}, POST_DONE = {10, 0, 8, 80, 10}, POST_FINISH = {20, 0, 8, 80, 10};
inline constexpr Art BANNER_NEXT = {244, 40, 168, 20, 2.4f}, BANNER_DONE = {244, 62, 168, 20, 2.4f}, BANNER_FINISH = {0, 88, 168, 20, 2.4f};
inline constexpr Art SMOKE[] = {{108, 44, 16, 16, 0}, {126, 44, 16, 16, 0}, {144, 44, 16, 16, 0}, {162, 44, 16, 16, 0}};
// The smoke of a drift that saves up turbo, from the least to the most.
inline constexpr int TURBO_STEPS = 9;
inline constexpr Art turboSmoke(int step, int frame) { return {(short)(step * 18), (short)(176 + frame * 18), 16, 16, 0}; }
inline constexpr Art FLAME[] = {{184, 42, 12, 32, 0}, {198, 42, 12, 32, 0}, {212, 42, 12, 32, 0}, {226, 42, 12, 32, 0}};   // from the pipe at the top to its tip

// What grows in the woods and on the squares.
inline constexpr Art PINES[] = {{0, 642, 48, 96, 12}, {50, 642, 48, 96, 12}, {100, 642, 48, 96, 12}};
inline constexpr Art BROADS[] = {{150, 642, 64, 72, 8.5f}, {216, 642, 64, 72, 8.5f}}, BLOSSOMS[] = {{282, 642, 64, 64, 7.5f}, {348, 642, 64, 64, 7.5f}};
inline constexpr Art BUSHES[] = {{282, 712, 28, 16, 1.5f}, {312, 712, 28, 16, 1.5f}}, PLANTER = {290, 792, 32, 48, 5};
inline constexpr Art STONE_LANTERN = {344, 710, 14, 24, 2}, BOAT = {210, 794, 72, 28, 4};
inline constexpr Art TALL_PINES[] = {{320, 844, 56, 140, 20}, {378, 844, 56, 140, 20}, {436, 844, 56, 140, 20}}, FERNS[] = {{396, 198, 26, 14, 1.2f}, {424, 198, 26, 14, 1.2f}};
// Along the coast. The light of the lighthouse is LIGHTHOUSE_LAMP metres up.
inline constexpr Art SHIP = {134, 844, 132, 34, 15}, LIGHTHOUSE = {270, 844, 48, 132, 36};
inline constexpr double LIGHTHOUSE_LAMP = 31.6;
inline constexpr Art GANTRY = {498, 160, 8, 96, 0}, NOSE = {396, 160, 36, 34, 3};      // these hold a sign up, and stand where two roads part
inline constexpr Art KOI[] = {{414, 642, 72, 56, 17}, {414, 700, 72, 56, 17}};     // made of light, floating in the air
inline constexpr Art TRAIN_SIDE = {210, 760, 160, 30, 4.8f}, TRAIN_END = {372, 760, 24, 30, 4.8f};
inline constexpr double TRAIN_CAR = 25, TRAIN_WIDTH = 3.8;

// Building fronts, 3 metres to a floor with the street at the bottom. A lower
// building shows only the bottom of one. Far away the smaller picture is used,
// because the details of the larger one would only flicker.
constexpr int FULL_FLOORS = 21;     // that fit into one
struct Front {
    Art near, far, roof;
};
inline constexpr Art ROOF_PLAIN = {436, 88, 64, 6, 1.5f}, ROOF_PINK = {436, 96, 64, 6, 1.5f}, ROOF_CYAN = {436, 104, 64, 6, 1.5f};
inline constexpr Art ROOF_TOP = {164, 1348, 32, 32, 0}, TRAIN_TOP = {200, 1348, 4, 3, 0}, FOUNDATION = {136, 256, 4, 3, 0};     // plain dark, but for the snow
inline constexpr Front frontAt(short i, Art roof) { return {{(short)(i * 64), 256, 64, 256, 64}, {(short)(i * 32), 512, 32, 128, 64}, roof}; }
inline constexpr Front FRONTS[] = {frontAt(0, ROOF_PLAIN), frontAt(1, ROOF_PLAIN), frontAt(2, ROOF_PINK), frontAt(3, ROOF_PLAIN),
                                   frontAt(4, ROOF_CYAN), frontAt(5, ROOF_PINK), frontAt(6, ROOF_PLAIN), frontAt(7, ROOF_PINK)};
inline constexpr double BUILDING_WIDTH = 16, FLOOR_HEIGHT = 3;

// The abandoned city: its towers and what is left of their tops, and what lies in the streets.
inline constexpr Art BROKEN[] = {{0, 1280, 64, 24, 6}, {64, 1280, 64, 24, 6}, {128, 1280, 64, 24, 6}, {192, 1280, 64, 24, 6}};
inline constexpr Front ruinAt(short i) { return {{(short)(i * 64), 1024, 64, 256, 64}, {(short)(256 + i * 32), 512, 32, 128, 64}, BROKEN[i % 4]}; }
inline constexpr Front RUINS[] = {ruinAt(0), ruinAt(1), ruinAt(2), ruinAt(3), ruinAt(4), ruinAt(5), ruinAt(6), ruinAt(7)};
inline constexpr Art WRECKS[] = {{0, 1306, 64, 24, 1.7f}, {66, 1306, 64, 24, 1.7f}, {132, 1306, 64, 24, 1.7f}}, BUS = {198, 1306, 112, 40, 3.2f};
inline constexpr Art RUBBLE[] = {{366, 1306, 48, 20, 1.6f}, {416, 1306, 48, 20, 1.6f}};
inline constexpr Art BARREL[] = {{312, 1306, 16, 34, 2.1f}, {330, 1306, 16, 34, 2.1f}, {348, 1306, 16, 34, 2.1f}};     // with a fire in it

// Things that hang over the street, and the colour they glow in.
struct Sign {
    Art art;
    unsigned glow = 0;
};
inline constexpr Sign BLADES[] = {     // these stick out from a wall and read from top to bottom
    {{0, 112, 14, 45, 9}, 0xF64}, {{16, 112, 14, 35, 7}, 0xF5B}, {{32, 112, 14, 45, 9}, 0x4DF}, {{48, 112, 14, 35, 7}, 0x5E9},
    {{64, 112, 11, 32, 6.4f}, 0xF5B}, {{77, 112, 14, 35, 7}, 0x96F}, {{93, 112, 15, 31, 6.2f}, 0xF43}, {{110, 112, 14, 35, 7}, 0x4DF},
    {{126, 112, 14, 35, 7}, 0xFB4}, {{142, 112, 14, 25, 5}, 0xF43}};
inline constexpr Sign SCREENS[] = {    // these stand on a roof
    {{176, 112, 64, 42, 9}, 0xF5B}, {{242, 112, 64, 42, 9}, 0x4DF}, {{308, 112, 64, 42, 9}, 0x96F}, {{374, 112, 64, 42, 9}, 0xF5B}};
inline constexpr Sign TORII = {{0, 742, 208, 96, 0}, 0xF54}, PYLON = {{0, 842, 130, 120, 0}, 0x4DF};     // as wide as the road needs
inline constexpr double TORII_INSIDE = 0.77, PYLON_INSIDE = 0.68, PYLON_TOP = 0.81;    // how far out its posts begin, and where cables hang
inline constexpr Sign BRIDGE = {{172, 88, 128, 18, 4.5f}, 0x4DF}, LANTERNS = {{304, 88, 128, 18, 4.5f}, 0xF43};
inline constexpr Sign SIGN_TUNNEL = {{232, 160, 160, 28, 0}, 0xFC4}, SIGN_TRAIL = {{232, 190, 160, 28, 0}, 0xFC4};   // over the road before a branch
inline constexpr Sign SIGN_CLOSED = {{0, 1348, 160, 28, 0}, 0xFB3};      // and before the abandoned city
inline constexpr Sign ARROWS[] = {{{168, 160, 60, 14, 2.6f}, 0xFB2}, {{168, 176, 60, 14, 2.6f}, 0xFB2}};     // on the wall of a tunnel, to the left and to the right
}
