#include "scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <span>
#include <string>

#include "art.h"
#include "car_model.h"
#include "game.h"
#include "maths.h"
#include "mesh.h"
#include "raymath.h"
#include "rlgl.h"
#include "shaders.h"
#include "world.h"

static World world;
static CarModel carModel;
static Texture2D sprites, sky, skyline, coastline, snowline, treeline, paving, asphalt;
static Material groundMaterials[GROUNDS], plainMaterial;
static Shader spriteShader, glowShader, outlineShader, ghostShader, screenShader;
static RenderTexture2D screen, carPicture, ghostPicture;
static int pixelSize = 1;               // real pixels to one game pixel

constexpr Color BOOST = rgb(0x26F);     // the glow of burning nitrous
constexpr Color SODIUM = rgb(0xFA4), ICY = rgb(0x8CF);      // and of the lamps in a tunnel, the second between walls of ice

static void set(const Shader& shader, const char* name, float value) {
    SetShaderValue(shader, GetShaderLocation(shader, name), &value, SHADER_UNIFORM_FLOAT);
}
static void set(const Shader& shader, const char* name, Vector2 value) {
    SetShaderValue(shader, GetShaderLocation(shader, name), &value, SHADER_UNIFORM_VEC2);
}
static void set(const Shader& shader, const char* name, Vector3 value) {
    SetShaderValue(shader, GetShaderLocation(shader, name), &value, SHADER_UNIFORM_VEC3);
}
static void set(const Shader& shader, const char* name, Color value) {
    set(shader, name, Vector3{value.r / 255.0f, value.g / 255.0f, value.b / 255.0f});
}
static void setGround(const char* name, auto value) {
    for (const Material& material : groundMaterials) if (material.shader.id) set(material.shader, name, value);
}
// Also for the pictures that stand on it.
static void setWorld(const char* name, auto value) { setGround(name, value), set(spriteShader, name, value); }

static Color mix(Color a, Color b, double t) {
    const auto one = [t](int p, int q) { return (unsigned char)std::lround(p + (q - p) * clamp(t, 0, 1)); };
    return {one(a.r, b.r), one(a.g, b.g), one(a.b, b.b), a.a};
}
static Color add(Color a, Color b, double share) {
    const auto one = [share](int p, int q) { return (unsigned char)std::lround(std::fmin(p + q * share, 255)); };
    return {one(a.r, b.r), one(a.g, b.g), one(a.b, b.b), a.a};
}

// Snow in the air makes the distance lighter.
static Color hazeNow() { return game.track.snow ? mix(game.theme->haze, game.theme->light, 0.35) : game.theme->haze; }

static Vector3 spot(Vec2 p, double up = 0) { return {(float)p.x, (float)up, (float)p.z}; }

static void drawPlain(const Mesh& mesh, Matrix transform, Color tint = WHITE) {
    plainMaterial.maps[MATERIAL_MAP_DIFFUSE].color = tint;
    DrawMesh(mesh, plainMaterial, transform);
}

// ------------------------------------------------------------------------ cars

// A car is drawn on its own from one of 72 angles, a few leans and a few sizes, always
// centred the same way. Its pixels hold still between those steps, which makes it look
// like a sprite and not a tiny 3D model.
constexpr double TURN = 2 * PI / 72;

// Size and angle only change once they are clearly past the next step, so a value resting
// between two steps cannot flicker.
static double settle(double& kept, double value, double size) {
    if (std::fabs(value - kept) > size * 0.7) kept = std::round(value / size) * size;
    return kept;
}

// How far something leans towards one of the camera's ways, in radians.
static double leaning(Vector3 up, Vector3 way) { return std::asin(clamp(Vector3DotProduct(up, way), -1, 1)); }

// The car is turned by `turn`, and seen from `from` with nothing nearer or further than those.
static void drawCar(const RenderTexture2D& picture, const View& from, double nearest, double furthest, Matrix turn, const Stance& stance, double push, bool slowing, Color light) {
    const auto step = [](double value, double size) { return std::round(value / size) * size; };
    // A drift has poses of its own: the body rolls out of the turn, and the front wheels
    // point where the car is going instead of where it faces.
    const double wild = stance.hang.at / HANG_OUT, front = stance.steer * 0.42 * (1 - std::fabs(wild)) - 0.55 * wild;
    const double lean = -step(stance.steer * std::fmin(stance.speed / 25, 1) + 0.8 * wild, 0.5) * 0.05, squat = step(push, 0.34) * 0.035;
    const Matrix body = MatrixMultiply(MatrixMultiply(MatrixRotateX((float)lean), MatrixRotateZ((float)squat)), turn);
    BeginTextureMode(picture);
    ClearBackground(BLANK);
    from.begin3D(nearest, furthest);
    drawPlain(carModel.shadow, turn);
    drawPlain(carModel.body, body, light);
    drawPlain(slowing ? carModel.brakeLights : carModel.tailLights, body);
    for (const float x : {AXLE_REAR, AXLE_FRONT})
        for (const float z : {-WHEEL_SIDE, WHEEL_SIDE}) {
            const Matrix roll = MatrixRotateZ((float)-step(stance.roll, PI / 15)), steer = MatrixRotateY(x > 0 ? (float)-step(front, 0.1) : 0);
            drawPlain(carModel.wheel, MatrixMultiply(MatrixMultiply(MatrixMultiply(roll, steer), MatrixTranslate(x, WHEEL_RADIUS, z)), turn), light);
        }
    EndMode3D();
    EndTextureMode();
}

// The player's. Returns how far to move the picture down to put its tyres on the ground.
static int drawCarPicture() {
    const Car& car = game.car;
    const View& view = game.view;
    static double keptScale, keptAngle, keptTilt;
    const double depth = view.depth(game.frame.pos), scale = std::exp(settle(keptScale, std::log(view.focal / depth), 0.03));
    View from = view;
    from.eye = {{(float)-CAMERA_BACK, (float)CAMERA_HEIGHT, 0}};
    from.focal = scale * CAMERA_BACK;
    const double angle = settle(keptAngle, car.heading + game.feel.stance.hang.at - game.feel.heading, TURN), closer = -AXLE_REAR * std::fabs(std::cos(angle));
    const double tilt = settle(keptTilt, -leaning(game.frame.up, view.eye.forward), TURN / 2);
    // Even in the dark, the player must be able to see their own car.
    const Lamplight lamps = world.lamplight(car.pos);
    const Color night = add(add(mix(game.theme->light, WHITE, 0.3), game.theme->left, 0.5 * lamps.left), game.theme->right, 0.5 * lamps.right);
    const Color light = mix(night, game.track.snow ? rgb(0xADF) : rgb(0xFC8), 0.8 * game.feel.under);
    drawCar(carPicture, from, 1, 60, MatrixMultiply(MatrixRotateY((float)-angle), MatrixRotateZ((float)tilt)), game.feel.stance, game.feel.push, game.feel.slowing, light);
    return (int)std::lround(view.roadRow(depth - closer)) - (int)std::lround(from.roadRow(CAMERA_BACK - closer));
}

// What there is to see of the ghost.
static struct {
    double strength;            // from 0, which is nothing at all, to 1
    double depth;               // of its nearest end
    Rectangle part;             // of its picture, with all of the car in it
    int right, down;            // how far that has to move on the screen
} ghostly;

// The ghost can be anywhere, and one sees less of its roof from further away. So its picture
// is taken from where the camera is, in steps as well.
static void drawGhostPicture() {
    constexpr double REACH = 2.6;       // metres from its middle to the furthest corner
    const Ghost& ghost = game.ghost;
    const View& view = game.view;
    const Vector3 way = Vector3Subtract(ghost.frame.pos, view.eye.pos);
    const double depth = Vector3DotProduct(way, view.eye.forward), aside = Vector3DotProduct(way, view.eye.right), below = -Vector3DotProduct(way, view.eye.up);
    // It fades away inside the player's car, where it is at the start, and before it falls so
    // far back that it would fill the screen.
    const double apart = Vector3Distance(ghost.frame.pos, game.frame.pos), ahead = depth - view.depth(game.frame.pos);
    ghostly.strength = ghost.poses.empty() ? 0 : clamp(apart / 1.5 - 0.4, 0, 1) * clamp(ahead / 4 + 1.5, 0, 1) * std::exp(-std::pow(depth / game.feel.clear, 2));
    if (ghostly.strength < 0.03) return void (ghostly.strength = 0);

    static double keptScale, keptAngle, keptBelow, keptTilt, keptRoll;
    const double back = view.focal / std::exp(settle(keptScale, std::log(view.focal / depth), 0.03)), up = back * std::tan(settle(keptBelow, std::atan2(below, depth), TURN / 2));
    View from = view;
    from.eye = {{(float)-back, (float)up, 0}};
    const double middle = view.width / 2.0, row = from.row({0, 0, 0}), size = REACH * view.focal / (back - REACH);
    const double left = std::floor(clamp(middle - size, 0, view.width)), top = std::floor(clamp(row - size, 0, view.height));
    ghostly.part = {(float)left, (float)top, (float)(std::ceil(clamp(middle + size, 0, view.width)) - left), (float)(std::ceil(clamp(row + size, 0, view.height)) - top)};
    ghostly.right = (int)std::lround(view.column(ghost.frame.pos) - middle);
    ghostly.down = (int)std::lround(view.row(ghost.frame.pos)) - (int)std::lround(row);
    ghostly.depth = depth - REACH;
    if (std::fabs(ghostly.right) > middle + size || top + ghostly.down > view.height || top + ghostly.part.height + ghostly.down < 0) return void (ghostly.strength = 0);

    const double angle = settle(keptAngle, ghost.heading + ghost.stance.hang.at - game.feel.heading - std::atan2(aside, depth), TURN);
    const double tilt = settle(keptTilt, -leaning(ghost.frame.up, view.eye.forward), TURN / 2), roll = settle(keptRoll, leaning(ghost.frame.up, view.eye.right), TURN / 2);
    const Matrix turn = MatrixMultiply(MatrixMultiply(MatrixRotateY((float)-angle), MatrixRotateZ((float)tilt)), MatrixRotateX((float)roll));
    drawCar(ghostPicture, from, std::fmax(back - 2 * REACH, 0.5), back + 2 * REACH, turn, ghost.stance, 0, false, WHITE);
}

// Whatever stands in front of the ghost hides it, but it hides nothing itself.
static void drawGhost() {
    if (ghostly.strength == 0) return;
    const View& view = game.view;
    const Rectangle& part = ghostly.part;
    view.begin3D();
    rlDisableDepthMask();
    BeginShaderMode(ghostShader);
    rlSetTexture(ghostPicture.texture.id);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, (unsigned char)(255 * ghostly.strength));
    for (const auto& [u, v] : {std::pair{0, 0}, {0, 1}, {1, 1}, {1, 0}}) {
        const double x = part.x + u * part.width, y = part.y + v * part.height;
        const Vector3 p = view.at(x + ghostly.right, y + ghostly.down, ghostly.depth);
        rlTexCoord2f((float)(x / view.width), (float)(1 - y / view.height));
        rlVertex3f(p.x, p.y, p.z);
    }
    rlEnd();
    rlSetTexture(0);
    EndShaderMode();
    rlEnableDepthMask();
    EndMode3D();
}

// -------------------------------------------------------------- sky and ground

// The moon and, on the coast, the city are at these columns of their pictures.
constexpr double MOON = 690, CITY = 852;

// The column that is in the middle of the screen. The start line faces a little to the
// left of the moon, which keeps that clear of the clock.
static double skyAhead() {
    const double turned = (game.feel.heading - std::atan2(game.track.startDir.z, game.track.startDir.x)) / (2 * PI);
    return MOON - std::fmin(74, game.view.width * 0.3) + turned * skyline.width;
}

// The way across the world to whatever lies below a column of the sky right now. That does
// not turn as fast as the world does, as if it were nearer.
static Vector2 wayBelow(double column) {
    const double aside = column - skyAhead(), across = aside - skyline.width * std::round(aside / skyline.width);
    const double way = game.feel.heading + std::atan(across / game.view.focal);
    return {(float)std::cos(way), (float)std::sin(way)};
}

static void drawSky() {
    const Theme& theme = *game.theme;
    const View& view = game.view;
    const bool coast = world.land.sea() > -100, snow = game.track.snow;
    const Color haze = hazeNow();
    const double scroll = std::floor(skyAhead() - view.width / 2.0);

    const int horizon = view.horizon + (int)std::lround(view.focal * std::tan(view.pitch)), middle = horizon * 6 / 10;
    DrawRectangleGradientV(0, 0, view.width, middle, theme.high, theme.middle);
    DrawRectangleGradientV(0, middle, view.width, horizon - middle, theme.middle, theme.low);
    const auto strip = [&](const Texture2D& picture, int bottom, Color tint, double left) {
        const Rectangle from = {(float)left, 0, (float)view.width, (float)picture.height};
        DrawTexturePro(picture, from, {0, (float)(bottom - picture.height), from.width, from.height}, {0, 0}, 0, tint);
    };
    strip(sky, horizon, theme.moonTint, scroll);
    if (snow) {     // on the mountains it has the colour of the snow on the ground
        const Color c = theme.light;
        const double full = 255.0 / std::max({c.r, c.g, c.b});
        strip(snowline, horizon + 2, mix(theme.skylineTint, {(unsigned char)(c.r * full), (unsigned char)(c.g * full), (unsigned char)(c.b * full), 255}, 0.5), scroll);
    } else strip(coast ? coastline : skyline, horizon + 2, theme.skylineTint, scroll);

    // Traffic in the air over the city: white lights coming, red ones going. None where nobody lives.
    const double from = coast ? CITY - 125 : 0, span = coast ? 250 : skyline.width;
    for (int i = 0; i < (snow ? 0 : coast ? 16 : 42); i++) {
        const int lane = i % 3, height = 34 + lane * 13 + i * 7 % 4;
        const double place = i * 97.3 + game.feel.clock * (lane == 1 ? -1 : 1) * (7 + i % 5);
        const double along = from + place - std::floor(place / span) * span - scroll;
        const int x = (int)std::floor(along - std::floor(along / skyline.width) * skyline.width);
        DrawRectangle(x, horizon - height, 2, 1, lane == 1 ? rgb(0xF45, 200) : rgb(0xFEC, 200));
    }
    // In the deep woods there are only trees all round. They come up from behind the land.
    if (game.feel.woods > 0.02) strip(treeline, horizon + 2 + (int)std::lround((1 - game.feel.woods) * treeline.height), mix(haze, theme.low, 0.12), std::floor(2 * skyAhead()));
    DrawRectangle(0, horizon, view.width, view.height, haze);     // beyond the last of the land
}

static Frame gateFrame(const Gate& gate) {
    return frameOf(game.track.place(gate.centre, gate.segment), std::atan2(gate.dir.z, gate.dir.x));
}

static void drawGround() {
    game.view.begin3D();
    for (int i = 0; i < GROUNDS; i++) if (world.ground[i].vertexCount) DrawMesh(world.ground[i], groundMaterials[i], MatrixIdentity());

    // The start and finish lines and the checkpoints are painted on top.
    const Color light = mix(game.theme->light, WHITE, 0.35);
    const Place start = game.track.place(game.track.start, 1);
    const auto paint = [&](const Mesh& line, Frame frame, double wide, Color color) {
        frame.pos = frame.at(0, 0, 0.05);
        drawPlain(line, MatrixMultiply(MatrixScale(1, 1, (float)wide), frame.matrix()), color);
    };
    paint(world.startLine, frameOf(start, std::atan2(start.dir.z, start.dir.x)), 1, light);
    for (size_t i = 0; i < game.track.gates.size(); i++) {
        const Gate& gate = game.track.gates[i];
        const bool last = i + 1 == game.track.gates.size();
        const Color color = last ? light : i < game.run.splits.size() ? rgb(0x5E9) : rgb(0x4DF);
        paint(last ? world.finishLine : world.checkpointLine, gateFrame(gate), gate.halfWidth / game.track.gates.back().halfWidth, color);
        if (game.track.tunnel[gate.segment]) drawPlain(world.checkpointRing, gateFrame(gate).matrix(), color);
    }
    EndMode3D();
}

// ----------------------------------------------------------- what stands up on it

// How a corner of a picture is lit: by street lamps, and by the sky. Haze and
// headlights are added by the shader, and `carries` is how well what shines by
// itself gets through the haze: 0 if it is switched off.
struct Light {
    Lamplight lamps;
    double sky = 1, carries = 0.4;
};

// Puts a picture on four points of the world: top left, bottom left, bottom
// right, top right.
using Corners = std::array<Vector3, 4>;
static void hang(const Art& a, const Corners& corners, Light top, Light bottom, bool flip = false) {
    const float left = (float)a.x / sprites.width, right = (float)(a.x + a.w) / sprites.width;
    const float high = (float)a.y / sprites.height, low = (float)(a.y + a.h) / sprites.height;
    for (int i = 0; i < 4; i++) {
        const Light light = i == 0 || i == 3 ? top : bottom;
        rlColor4ub((unsigned char)(255 * light.lamps.left), (unsigned char)(255 * light.sky), (unsigned char)(255 * light.carries), (unsigned char)(255 * light.lamps.right));
        rlTexCoord2f((i < 2) != flip ? left : right, i == 0 || i == 3 ? high : low);
        rlVertex3f(corners[i].x, corners[i].y, corners[i].z);
    }
}

// The corners of something flat and upright between two spots.
static Corners upright(Vec2 left, Vec2 right, double bottom, double top) {
    return {spot(left, top), spot(left, bottom), spot(right, bottom), spot(right, top)};
}

// A picture facing the camera, lined up with the pixel grid. `middle` and
// `bottom` are where its foot goes on the screen.
static void drawFacing(const Art& a, double depth, double middle, double bottom, double width, double height, Light light, bool flip = false) {
    const View& view = game.view;
    const double w = std::fmax(1, std::round(width)), h = std::fmax(1, std::round(height));
    const double x = std::round(middle - w / 2), y = std::round(bottom) - h;
    if (x > view.width || x + w < 0) return;
    hang(a, Corners{view.at(x, y, depth), view.at(x, y + h, depth), view.at(x + w, y + h, depth), view.at(x + w, y, depth)}, light, light, flip);
}

static void drawArt(const Art& a, Vector3 pos, double metres, Light light, bool flip = false) {
    const View& view = game.view;
    const double depth = view.depth(pos);
    drawFacing(a, depth, view.column(pos), view.row(pos), view.focal / depth * a.w * metres / a.h, view.focal / depth * metres, light, flip);
}

// Whether something that shines does so right now. What is failing flickers, though never
// more than three times a second, and is out for a few seconds now and then.
static bool shines(Power power, Vec2 place) {
    if (power != FAILING || game.calm) return power != DEAD;
    const double t = game.feel.clock + std::fmod(std::fabs(place.x * 7 + place.z * 3), 1000);
    const uint32_t mood = scramble((uint32_t)(t / 3)) % 5;
    return mood > 2 || (mood && scramble((uint32_t)(t * 6)) % 4);
}

static bool isAtSea(const Prop& prop) { return prop.art == &art::SHIP || prop.art == &art::LIGHTHOUSE; }

static void drawProp(const Prop& prop) {
    const Vector3 ahead = game.view.eye.forward;
    const Art* a = prop.art;
    if (a == &art::BOARD && prop.facing.x * ahead.x + prop.facing.z * ahead.z < -0.3) a = &art::BOARD_BACK;
    if (a == &art::BARREL[0]) a = &art::BARREL[(uint32_t)(game.feel.clock * 8 + std::fabs(prop.pos.x)) % std::size(art::BARREL)];
    Vector3 pos = prop.pos;
    if (isFish(prop)) {
        if (!shines(prop.power, {pos.x, pos.z})) return;
        pos.y += (float)(1.2 * std::sin(game.feel.clock * 0.9 + pos.x));     // it swims in the air
    }
    drawArt(*a, pos, prop.metres, {prop.lit, prop.sky, isAtSea(prop) ? 0.85 : isFish(prop) ? 0.7 : 0.4}, prop.flip);
}

static void drawBuilding(const Building& building) {
    const double half = art::BUILDING_WIDTH / 2;
    // Nothing stops the car from driving into one. It is then left out, so the
    // player can always see where they are.
    for (double back = 0; back <= CAMERA_BACK; back += 2) {
        const Vector3 p = Vector3Subtract(game.frame.pos, Vector3Scale(game.view.eye.forward, (float)back));
        const double x = p.x - building.centre.x, z = p.z - building.centre.z;
        const double along = x * building.dir.x + z * building.dir.z, across = z * building.dir.x - x * building.dir.z;
        if (std::fmax(std::fabs(along), std::fabs(across)) < half + 1 && p.y < building.foot + building.height) return;
    }
    const Vector3 eye = game.view.eye.pos;
    const double foot = building.foot, high = foot + building.height;
    const bool near = game.view.depth(spot(building.centre, foot)) < 75;
    // A lower one shows only the bottom of its picture, and one that is higher than that
    // has the upper floors twice.
    Art front = near ? building.front->near : building.front->far;
    const int floors = (int)std::lround(building.height / art::FLOOR_HEIGHT), lower = std::min(floors, art::FULL_FLOORS), rows = (int)std::lround(front.h * art::FLOOR_HEIGHT / front.metres);
    const double seam = foot + lower * art::FLOOR_HEIGHT;
    front.y += front.h - lower * rows, front.h = lower * rows;
    Art upper = front;
    upper.h = (floors - lower) * rows;
    // The street lights up the foot of the houses, each side in its own colour.
    const double glow = building.abandoned ? 0.03 : building.row ? 0.12 : 0.4;
    const Lamplight street = building.side < 0 ? Lamplight{glow, 0} : Lamplight{0, glow};
    for (const Vec2 out : {building.dir, Vec2{-building.dir.x, -building.dir.z}, Vec2{-building.dir.z, building.dir.x}, Vec2{building.dir.z, -building.dir.x}}) {
        const Vec2 wall = {building.centre.x + out.x * half, building.centre.z + out.z * half};
        if ((eye.x - wall.x) * out.x + (eye.z - wall.z) * out.z <= 0) continue;     // faces away
        const Vec2 left = {wall.x - out.z * half, wall.z + out.x * half}, right = {wall.x + out.z * half, wall.z - out.x * half};
        // Walls facing different ways differ a little, or corners would not show.
        const Light top = {{}, 0.72 + 0.28 * (out.x * 0.8 + out.z * 0.6), 0.25}, bottom = {street, top.sky, top.carries};
        hang(front, upright(left, right, foot, seam), top, bottom);
        if (upper.h > 0) hang(upper, upright(left, right, seam, high), top, top);
        if (foot - building.base > 0.5) hang(art::FOUNDATION, upright(left, right, building.base - 1, foot), {{}, 0.8}, {{}, 0.5});    // on a slope
        const Art& roof = building.front->roof;
        hang(roof, upright(left, right, high, high + roof.metres), top, top);
    }
    if (eye.y > high) {     // seen from a bridge or a hill
        const auto corner = [&](double along, double right) {
            return spot({building.centre.x + (building.dir.x * along - building.dir.z * right) * half, building.centre.z + (building.dir.z * along + building.dir.x * right) * half}, high);
        };
        hang(art::ROOF_TOP, Corners{corner(1, -1), corner(-1, -1), corner(-1, 1), corner(1, 1)}, {{}, 0.5}, {{}, 0.5});
    }
}

static Vector3 gatePost(const Gate& gate, int side) { return gateFrame(gate).at(0, side * gate.halfWidth, 0); }

static void drawBanner(const Gate& gate, const Art& a) {
    const Frame frame = gateFrame(gate);
    const double top = art::POST_NEXT.metres - 0.1, bottom = top - a.metres, half = gate.halfWidth;
    hang(a, Corners{frame.at(0, -half, top), frame.at(0, -half, bottom), frame.at(0, half, bottom), frame.at(0, half, top)}, {}, {});
}

static void drawHanging(const Hanging& hanging) {
    const Art& a = hanging.sign->art;
    const Corners corners = upright(hanging.left, hanging.right, hanging.bottom, hanging.bottom + hanging.metres);
    const Light light = shines(hanging.power, hanging.left) ? Light{} : Light{{}, 0.6, 0};
    hang(a, corners, light, light, game.view.column(spot(hanging.left, hanging.bottom)) > game.view.column(spot(hanging.right, hanging.bottom)));     // no mirror writing from behind
}

// A spot behind the exhausts: 0 is between the two, -1 and 1 are in line with them.
static Vector3 exhaust(double side, double behind = 0, double up = EXHAUST_HEIGHT) {
    return game.frame.at(EXHAUST_BACK - behind, side * EXHAUST_SIDE, up);
}

// Where a mini turbo is on the scale of colours, for sparks, smoke and flame. The colour
// deepens little by little, but jumps from one level to the next, as each is worth more.
static double turboShade(double saved) {
    const double blue = game.tuning.turboBlue, purple = game.tuning.turboPurple;
    switch (turboLevel(saved, game.tuning)) {
    case NO_TURBO: return 0;
    case YELLOW_TURBO: return 2 * saved / blue;
    case BLUE_TURBO: return 4 + 2 * (saved - blue) / (purple - blue);
    case PURPLE_TURBO: break;
    }
    return art::TURBO_STEPS - 1;
}

// The blue flame of nitrous, from the exhaust to a spot behind the car.
static void drawFlame(int index) {
    const View& view = game.view;
    const int side = index * 2 - 1;
    const double flicker = 0.85 + 0.3 * chance(), reach = 2.2 * game.feel.boost * flicker;
    const Vector3 pipe = exhaust(side), tip = exhaust(side, reach, EXHAUST_HEIGHT * 0.8);
    const double near = view.depth(tip), far = view.depth(pipe);
    const Vector2 a = {(float)view.column(pipe), (float)view.row(pipe)}, b = {(float)view.column(tip), (float)view.row(tip)};
    const Vector2 across = Vector2Scale(Vector2Normalize({b.y - a.y, a.x - b.x}), (float)(0.26 * view.focal / far));
    const auto at = [&](Vector2 p, float right, double depth) { return view.at(p.x + across.x * right, p.y + across.y * right, depth); };
    const Art& art = art::FLAME[((int)(game.feel.clock * 24) + index * 2) % std::size(art::FLAME)];
    hang(art, Corners{at(a, -1, far), at(b, -1, near), at(b, 1, near), at(a, 1, far)}, {}, {});
}

// Trains follow one another along each line, and between them there is a while without.
constexpr int TRAIN_CARS = 6;
constexpr double TRAIN_EVERY = 240;

struct TrainCar {
    Vector3 front, back;    // on the rails
    bool first, last;
};
static std::vector<TrainCar> trainCars;

static void findTrains() {
    trainCars.clear();
    for (size_t n = 0; n < world.trains.size(); n++) {
        const TrainLine& line = world.trains[n];
        const double moved = std::fmod(game.feel.clock * line.speed + n * 90, TRAIN_EVERY);
        for (double head = moved; head < line.length() + TRAIN_CARS * (art::TRAIN_CAR + 1); head += TRAIN_EVERY)
            for (int i = 0; i < TRAIN_CARS; i++) {
                const double front = head - i * (art::TRAIN_CAR + 1), back = front - art::TRAIN_CAR;
                if (back > 0 && front < line.length()) trainCars.push_back({line.at(front), line.at(back), i == 0, i + 1 == TRAIN_CARS});
            }
    }
}

static void drawTrainCar(const TrainCar& car) {
    const Vector3 eye = game.view.eye.pos;
    const double x = car.front.x - car.back.x, z = car.front.z - car.back.z, long_ = std::hypot(x, z), half = art::TRAIN_WIDTH / 2;
    const auto at = [&](const Vector3& end, double side, double up) { return Vector3{(float)(end.x - z / long_ * half * side), (float)(end.y + 0.1 + up), (float)(end.z + x / long_ * half * side)}; };
    const double tall = art::TRAIN_SIDE.metres, aside = (eye.z - car.back.z) * x - (eye.x - car.back.x) * z;
    const Light light = {{0.1, 0.1}, 1, 0.6};
    const int near = aside > 0 ? 1 : -1;
    hang(art::TRAIN_SIDE, Corners{at(car.back, near, tall), at(car.back, near, 0), at(car.front, near, 0), at(car.front, near, tall)}, light, light);
    const bool behind = (eye.x - car.back.x) * x + (eye.z - car.back.z) * z < 0;
    const Vector3& end = behind ? car.back : car.front;
    hang(art::TRAIN_END, Corners{at(end, -1, tall), at(end, -1, 0), at(end, 1, 0), at(end, 1, tall)}, light, light);
    if (eye.y > car.front.y + tall) hang(art::TRAIN_TOP, Corners{at(car.front, -1, tall), at(car.back, -1, tall), at(car.back, 1, tall), at(car.front, 1, tall)}, {}, {});
}

// Everything that stands up, from the furthest to the nearest.
enum Kind { PROP, LAMP, BUILDING, HANGING, TRAIN, PUFF, POST, BANNER, FLAME };
struct Item {
    double depth;
    Kind kind;
    int index;
};
static std::vector<Item> items;

// On the sidewalk the car drives past things that would then stand between it and us.
static bool inTheWay(Vector3 pos, const Art& art, double metres) {
    const View& view = game.view;
    const double aside = Vector3DotProduct(Vector3Subtract(pos, view.eye.pos), view.eye.right);
    return view.depth(pos) < view.depth(game.frame.pos) && std::fabs(aside) < 0.5 + metres * art.w / art.h / 2;
}

static void findItems() {
    const View& view = game.view;
    items.clear();
    const auto add = [&](Vector3 pos, Kind kind, int index, double nearest = 0.8) {
        const double depth = view.depth(pos);
        if (depth > nearest && depth < game.feel.clear * 1.6) items.push_back({depth, kind, index});
    };
    for (size_t i = 0; i < world.props.size(); i++)
        if (!inTheWay(world.props[i].pos, *world.props[i].art, world.props[i].metres)) add(world.props[i].pos, PROP, (int)i);
    for (size_t i = 0; i < world.lamps.size(); i++)
        if (!inTheWay(world.lamps[i].pos, art::LAMP, art::LAMP.metres)) add(world.lamps[i].pos, LAMP, (int)i);
    for (size_t i = 0; i < world.buildings.size(); i++) add(spot(world.buildings[i].centre, world.buildings[i].foot), BUILDING, (int)i, -art::BUILDING_WIDTH);
    for (size_t i = 0; i < world.hangings.size(); i++) add(spot(world.hangings[i].left, world.hangings[i].bottom), HANGING, (int)i);
    findTrains();
    for (size_t i = 0; i < trainCars.size(); i++) add(Vector3Lerp(trainCars[i].front, trainCars[i].back, 0.5f), TRAIN, (int)i, -art::TRAIN_CAR / 2);
    for (size_t i = 0; i < game.feel.puffs.size(); i++) add(game.feel.puffs[i].pos, PUFF, (int)i, 3.6);     // not in our face
    for (size_t i = 0; i < game.track.gates.size(); i++) {
        if (game.track.tunnel[game.track.gates[i].segment]) continue;
        add(gateFrame(game.track.gates[i]).pos, BANNER, (int)i);
        for (const int side : {0, 1}) add(gatePost(game.track.gates[i], side * 2 - 1), POST, (int)i * 2 + side);
    }
    if (game.feel.boost > 0.1)
        for (const int index : {0, 1}) add(exhaust(index * 2 - 1), FLAME, index);
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.depth > b.depth; });
}

static void drawItem(const Item& item) {
    const int gate = item.kind == POST ? item.index / 2 : item.index;
    const bool isFinish = gate + 1 == (int)game.track.gates.size(), done = gate < (int)game.run.splits.size();
    switch (item.kind) {
    case PROP: drawProp(world.props[item.index]); break;
    case LAMP: {
        const Lamp& lamp = world.lamps[item.index];
        const Light light = !lamp.lit ? Light{{}, 1, 0} : lamp.side < 0 ? Light{{0.4, 0}} : Light{{0, 0.4}};
        drawArt(art::LAMP, lamp.pos, art::LAMP.metres, light, game.view.column(lamp.head) < game.view.column(lamp.pos));
        break;
    }
    case BUILDING: drawBuilding(world.buildings[item.index]); break;
    case HANGING: drawHanging(world.hangings[item.index]); break;
    case TRAIN: drawTrainCar(trainCars[item.index]); break;
    case PUFF: {
        const Puff& puff = game.feel.puffs[item.index];
        const double t = puff.age / puff.life;
        const int frame = (int)(t * 4), step = (int)std::lround(turboShade(puff.charge));
        drawArt(puff.charge > 0 ? art::turboSmoke(step, frame) : art::SMOKE[frame], puff.pos, puff.size * (0.6 + t), {world.lamplight({puff.pos.x, puff.pos.z})});
        break;
    }
    case POST: {
        const Art& a = isFinish ? art::POST_FINISH : done ? art::POST_DONE : art::POST_NEXT;
        drawArt(a, gatePost(game.track.gates[gate], item.index % 2 * 2 - 1), a.metres, {});
        break;
    }
    case BANNER: drawBanner(game.track.gates[gate], isFinish ? art::BANNER_FINISH : done ? art::BANNER_DONE : art::BANNER_NEXT); break;
    case FLAME: drawFlame(item.index); break;
    }
}

template <typename Draw>
static void withSprites(const Shader& shader, Draw draw) {
    game.view.begin3D();
    BeginShaderMode(shader);
    rlSetTexture(sprites.id);
    rlBegin(RL_QUADS);
    draw();
    rlEnd();
    rlSetTexture(0);
    EndShaderMode();
    EndMode3D();
}

static void drawStanding(int carDrop) {
    const double carDepth = game.view.depth(game.frame.pos);
    const auto nearer = std::find_if(items.begin(), items.end(), [&](const Item& item) { return item.depth < carDepth; });
    withSprites(spriteShader, [&] { std::for_each(items.begin(), nearer, drawItem); });
    drawGhost();        // never in front of the player's car
    BeginShaderMode(outlineShader);
    DrawTextureRec(carPicture.texture, {0, 0, (float)game.view.width, (float)-game.view.height}, {std::round((float)game.view.column(game.frame.pos)) - game.view.width / 2, (float)carDrop}, WHITE);
    EndShaderMode();
    withSprites(spriteShader, [&] { std::for_each(nearer, items.end(), drawItem); });
}

// A soft ball of light, added to what is there. Close to the road it has to be brought
// nearer, or the road would cut it off.
static void drawGlow(Vector3 pos, double radius, Color color, double strength, double nearer = 0) {
    const View& view = game.view;
    const double depth = view.depth(pos);
    if (depth < 0.8) return;
    const double x = view.column(pos), y = view.row(pos), size = radius * view.focal / depth;
    const double clear = std::exp(-std::pow(depth / game.feel.clear, 2));   // what the haze leaves of it
    rlColor4ub(color.r, color.g, color.b, (unsigned char)(255 * clamp(strength * clear, 0, 1)));
    for (const auto& [u, v] : {std::pair{-1, -1}, {-1, 1}, {1, 1}, {1, -1}}) {
        const Vector3 p = view.at(x + u * size, y + v * size, depth - nearer);
        rlTexCoord2f((float)u, (float)v);
        rlVertex3f(p.x, p.y, p.z);
    }
}

// The same, but lying on the road, somewhere ahead of the car and beside its middle.
static void drawPool(double ahead, double aside, double length, double width, Color color, double strength) {
    rlColor4ub(color.r, color.g, color.b, (unsigned char)(255 * clamp(strength, 0, 1)));
    for (const auto& [u, v] : {std::pair{-1, -1}, {-1, 1}, {1, 1}, {1, -1}}) {
        const Vector3 p = game.frame.at(ahead + v * length / 2, aside + u * width / 2, 0.1);
        rlTexCoord2f((float)u, (float)v);
        rlVertex3f(p.x, p.y, p.z);
    }
}

// The two beams of a lighthouse, which go round and round.
static void drawBeams(const Prop& tower) {
    const View& view = game.view;
    const Vector3 lamp = Vector3Add(tower.pos, {0, (float)art::LIGHTHOUSE_LAMP, 0});
    const double near = view.depth(lamp), turn = game.feel.clock * 0.7;
    if (near < 5) return;
    const Vector2 a = {(float)view.column(lamp), (float)view.row(lamp)};
    for (const int side : {-1, 1}) {
        const Vector3 way = {(float)(side * std::cos(turn)), -0.03f, (float)(side * std::sin(turn))};
        double reach = 170;
        if (const double closing = -Vector3DotProduct(way, view.eye.forward); near - closing * reach < 5) reach = (near - 5) / closing;    // it ends in front of us
        const Vector3 tip = Vector3Add(lamp, Vector3Scale(way, (float)reach));
        const double far = view.depth(tip);
        const Vector2 b = {(float)view.column(tip), (float)view.row(tip)}, along = {b.x - a.x, b.y - a.y};
        const double long_ = std::fmax(Vector2Length(along), 0.01), wide = 9 * view.focal / far;
        const Vector2 across = {(float)(along.y / long_ * wide), (float)(-along.x / long_ * wide)};
        const Color color = rgb(0xFFC);
        rlColor4ub(color.r, color.g, color.b, 120);
        for (const auto& [t, v] : {std::pair{0.0f, -1.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, -1.0f}}) {
            const float k = v * (0.12f + 0.88f * t);
            const Vector3 p = view.at(a.x + along.x * t + across.x * k, a.y + along.y * t + across.y * k, near + (far - near) * t);
            rlTexCoord2f(t, v);
            rlVertex3f(p.x, p.y, p.z);
        }
        const double towards = Vector3DotProduct(way, Vector3Normalize(Vector3Subtract(view.eye.pos, lamp)));
        drawGlow(lamp, 5 + 16 * std::pow(std::fmax(towards, 0), 12), color, 3, 3);      // it shines through any haze
    }
}

// The colour of a mini turbo tells how much there is: from yellow to blue to
// purple, which is as much as fits. The smoke in art.h is a muted version.
static Color turboColor(double saved) {
    constexpr Color STEPS[art::TURBO_STEPS] = {rgb(0xFD2), rgb(0xFE4), rgb(0xFE8), rgb(0xCEF), rgb(0x4AF), rgb(0x37F), rgb(0x54F), rgb(0x73F), rgb(0x92F)};
    const double at = turboShade(saved);
    const size_t step = std::min((size_t)at, std::size(STEPS) - 2);
    return mix(STEPS[step], STEPS[step + 1], at - step);
}

// Sparks fly from the rear wheels as a drift saves up its turbo, more the more
// there is. When it goes off there is a short flame.
static void drawTurbo() {
    const Car& car = game.car;
    // Before the start they tell that the gas came at the right moment.
    if (const double saved = std::fmax(car.turboSaved(game.tuning), game.run.started ? 0 : game.run.startBoost()); saved > 0) {
        const Color color = turboColor(saved);
        for (const double side : {-WHEEL_SIDE, WHEEL_SIDE}) {
            drawPool(AXLE_REAR - 0.5, side, 2 + saved, 1.6 + 0.8 * saved, color, 0.35);
            for (int i = 0; i < 1 + 3 * saved; i++) {
                const double behind = chance() * (0.6 + 1.2 * saved);
                drawGlow(game.frame.at(AXLE_REAR - 0.5 - behind, side + (chance() - 0.5) * (0.4 + behind), chance() * (0.3 + 0.7 * saved)), 0.18, color, 1);
            }
        }
    }
    if (const double turbo = game.feel.turbo; turbo > 0.05) {
        const Color color = turboColor(game.feel.fired), hot = mix(color, WHITE, 0.5);
        const double reach = (0.8 + 3.2 * turbo) * (0.85 + 0.3 * chance());
        for (const int side : {-1, 1})
            for (int i = 0; i < 18; i++) drawGlow(exhaust(side, reach * i / 17), (0.45 - 0.018 * i) * (0.8 + 0.4 * turbo), i < 5 ? hot : color, 0.5);
        drawPool(EXHAUST_BACK - reach / 2, 0, 3 + 5 * turbo, 1.5 + 2.5 * turbo, color, 0.3 + 0.4 * turbo);
    }
}

// Light round everything that shines in the dark.
static void drawGlows() {
    game.view.begin3D();    // whatever stands in front still hides what is behind it
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ADDITIVE);
    BeginShaderMode(glowShader);
    rlBegin(RL_QUADS);
    for (const Lamp& lamp : world.lamps)
        if (lamp.lit && !inTheWay(lamp.pos, art::LAMP, art::LAMP.metres)) drawGlow(lamp.head, 2.8, lamp.side < 0 ? game.theme->left : game.theme->right, 0.8);
    for (const Hanging& hanging : world.hangings) {
        const float metres = hanging.sign->art.metres;
        if (metres <= 0 || !shines(hanging.power, hanging.left)) continue;
        const double x = hanging.right.x - hanging.left.x, z = hanging.right.z - hanging.left.z;
        const int count = (int)std::fmax(1, std::round(std::hypot(x, z) / metres / 1.6));       // one is enough unless it is wide
        for (int i = 0; i < count; i++) {
            const double along = (i + 0.5) / count;
            drawGlow(spot({hanging.left.x + x * along, hanging.left.z + z * along}, hanging.bottom + metres / 2), metres * 0.9, rgb(hanging.sign->glow), 0.35);
        }
    }
    for (const Vector3 lamp : world.tunnelLamps) drawGlow(lamp, 2.6, game.track.snow ? ICY : SODIUM, 0.75);
    for (const Vector3 beacon : world.beacons) drawGlow(beacon, 3, rgb(0xF23), 0.5 + 0.5 * std::sin(game.feel.clock * 2 + beacon.x));
    for (const Prop& prop : world.props) if (prop.art == &art::LIGHTHOUSE) drawBeams(prop);
    for (const Prop& prop : world.props)
        if (isFish(prop) && shines(prop.power, {prop.pos.x, prop.pos.z})) drawGlow(Vector3Add(prop.pos, {0, (float)prop.metres / 2, 0}), prop.metres * 0.9, prop.art == &art::KOI[0] ? rgb(0xF5B) : rgb(0x4DF), 0.4);
    for (const Prop& prop : world.props)
        if (prop.art == &art::BARREL[0]) drawGlow(Vector3Add(prop.pos, {0, 1.9f, 0}), 4, rgb(0xF82), 0.55 + 0.08 * std::sin(game.feel.clock * 11 + prop.pos.x) + 0.06 * std::sin(game.feel.clock * 17));
    for (const TrainCar& car : trainCars) {
        const Vector3 up = {0, 2, 0};
        drawGlow(Vector3Add(Vector3Lerp(car.front, car.back, 0.5f), up), 12, rgb(0x7AD), 0.35);
        if (car.first) drawGlow(Vector3Add(car.front, up), 5, rgb(0xFFC), 0.7);
        if (car.last) drawGlow(Vector3Add(car.back, up), 3, rgb(0xF23), 0.6);
    }
    for (const Vector3& home : world.fireflies) {
        const double t = game.feel.clock + home.x * 3.7 + home.z * 1.9, bright = std::sin(t * 1.7);
        if (bright > 0) drawGlow({home.x + (float)std::sin(t * 0.8), home.y + 0.6f * (float)std::sin(t * 1.1), home.z + (float)std::cos(t * 0.7)}, 0.45, rgb(0xDF6), bright);
    }
    const bool bright = game.feel.slowing;
    for (const double side : {-0.7, 0.7})
        drawGlow(game.frame.at(-2.2, side, 0.7), bright ? 1.4 : 0.8, rgb(0xF12), bright ? 0.8 : 0.45, 1.5);
    const double boost = game.feel.boost;
    if (boost > 0.1) {
        drawGlow(exhaust(0, 0.7 * boost), 0.9 * boost, BOOST, 0.7);
        drawPool(EXHAUST_BACK - 1.6 * boost, 0, 10 * boost, 5 * boost, BOOST, 0.7 + 0.2 * chance());
    }
    drawTurbo();
    rlEnd();
    EndShaderMode();
    EndBlendMode();
    rlEnableDepthMask();
    EndMode3D();
}

// Flakes of snow all round the camera. Each hangs in the world and slowly sinks, so the car
// really drives through them, and one that is left behind returns further ahead.
static void drawSnow() {
    constexpr int FLAKES = 600;
    constexpr double WIDE = 64, HIGH = 34, AHEAD = 27, FAR = 56;
    const View& view = game.view;
    const double clock = game.feel.clock;
    const Vector3 middle = view.eye.at(AHEAD, 0, 0), rush = Vector3Scale(game.frame.forward, (float)(game.calm ? 0 : speedOf(game.car) / 150));     // how far it goes while the picture is taken
    const Color color = mix(game.theme->light, WHITE, 0.8);
    const auto wrap = [](double v, double centre, double size) { return (float)(centre + std::remainder(v - centre, size)); };
    view.begin3D();
    rlDisableDepthMask();
    rlSetTexture(rlGetTextureIdDefault());
    rlBegin(RL_QUADS);
    for (int i = 0; i < FLAKES; i++) {
        const uint32_t n = scramble(90000 + (uint32_t)i), m = scramble(n);
        const double sway = 0.5 * std::sin(clock * (0.7 + (m & 7) / 10.0) + i);
        const Vector3 p = {wrap((n & 1023) / 1024.0 * WIDE + clock * 0.9 + sway, middle.x, WIDE), wrap((n >> 10 & 1023) / 1024.0 * HIGH - clock * (1.3 + (m >> 3 & 7) / 10.0), middle.y, HIGH),
                           wrap((n >> 20 & 1023) / 1024.0 * WIDE + clock * 0.4 - sway, middle.z, WIDE)};
        const double depth = view.depth(p);
        if (depth < 3 || depth > FAR || p.y < landUnder(p)) continue;      // it cannot get into a tunnel
        const double size = depth < 7 ? 3 : depth < 16 ? 2 : 1, x = std::floor(view.column(p)), y = std::floor(view.row(p));
        const Vector3 before = Vector3Add(p, rush);
        double dx = view.column(before) - view.column(p), dy = view.row(before) - view.row(p), long_ = std::hypot(dx, dy);
        const double most = 4 * size, strength = std::fmin(1, 2 * (1 - depth / FAR)) / (1 + long_ / 25);
        if (long_ > most) dx *= most / long_, dy *= most / long_, long_ = most;
        rlColor4ub(color.r, color.g, color.b, (unsigned char)(255 * strength));
        rlTexCoord2f(0, 0);
        const auto put = [&](double column, double row, double away) { const Vector3 v = view.at(column, row, away); rlVertex3f(v.x, v.y, v.z); };
        if (long_ < 1.5) {
            put(x, y, depth), put(x, y + size, depth), put(x + size, y + size, depth), put(x + size, y, depth);
        } else {
            const double u = -dy / long_ * size / 2, v = dx / long_ * size / 2, far = view.depth(before);
            put(x + u, y + v, depth), put(x - u, y - v, depth), put(x + dx - u, y + dy - v, far), put(x + dx + u, y + dy + v, far);
        }
    }
    rlEnd();
    rlSetTexture(0);
    rlEnableDepthMask();
    EndMode3D();
}

// --------------------------------------------------------------------- overlay

// Streaks of air rushing out from the horizon as the car nears top speed, and
// many more of them on nitrous. A mini turbo brings some out too. Where it snows the
// flakes tell the speed, and more of these would look like rain.
static void drawStreaks(double seconds) {
    static struct { double angle, distance; } streaks[48];
    const View& view = game.view;
    const double boost = game.feel.boost, turbo = game.feel.turbo, rush = std::fmax(boost, turbo), speed = shareOfTopSpeed() * (1 + 0.6 * rush);
    const double strength = game.calm ? 0 : std::fmax(game.track.snow ? 0 : clamp((speed - 0.62) / 0.38, 0, 1), rush);
    if (strength <= 0) return;
    const double reach = std::hypot(view.width, view.height) / 2;
    const Color color = turbo > boost ? mix(WHITE, turboColor(game.feel.fired), 0.6 * turbo) : mix(WHITE, rgb(0x4CF), 0.7 * boost);
    const int count = (int)(24 + 24 * rush);
    for (auto& streak : std::span(streaks).first(count)) {
        streak.distance += seconds * (0.5 + streak.distance * 4) * speed;
        if (streak.distance < 0.4 || streak.distance > 1.1) streak = {chance() * 2 * PI, 0.45 + chance() * 0.5};
        const double from = reach * streak.distance, to = from * (1 + (0.22 + 0.25 * rush) * strength);
        const double x = std::cos(streak.angle), y = std::sin(streak.angle);
        DrawLine((int)(view.width / 2.0 + x * from), (int)(view.horizon + y * from),
                 (int)(view.width / 2.0 + x * to), (int)(view.horizon + y * to), Fade(color, (float)((0.45 + 0.35 * rush) * strength)));
    }
}

static void drawMap() {
    // It stays put when the picture shakes.
    const int left = 8 + game.feel.shakeX, top = game.view.height - 8 - world.map.height + game.feel.shakeY;
    DrawTexture(world.map, left, top, WHITE);
    const auto dot = [&](Vec2 p, int size, Color color) {
        const Vector2 spot = world.onMap(p);
        const int x = left + (int)std::lround(spot.x) - size / 2, y = top + (int)std::lround(spot.y) - size / 2;
        DrawRectangle(x - 1, y - 1, size + 2, size + 2, rgb(0x213));
        DrawRectangle(x, y, size, size, color);
    };
    dot(game.track.gates.back().centre, 3, rgb(0xFC2));
    if (!game.ghost.poses.empty()) dot({game.ghost.frame.pos.x, game.ghost.frame.pos.z}, 3, rgb(0xBBC));
    dot(game.car.pos, 4, rgb(0xF34));
}

// ----------------------------------------------------------------------- whole

// Gets the ground and the pictures of what stands on it, with snow on them or without. Both
// kinds stay loaded once they have been needed, so that going from track to track is quick.
static void dress(bool snow) {
    struct Season { Texture2D sprites; Material ground[GROUNDS]; };
    static Season seasons[2];
    Season& season = seasons[snow];
    if (!season.sprites.id) {
        season.sprites = LoadTexture(snow ? "art/winter.png" : "art/sprites.png");
        const char* const PAINTS[GROUNDS] = {STONE_FRAGMENT, TARMAC_FRAGMENT, DIRT_FRAGMENT, TOWN_FRAGMENT, WILD_FRAGMENT, RIVER_FRAGMENT, SEA_FRAGMENT};
        for (int i = 0; i < GROUNDS; i++) {
            Material& material = season.ground[i] = LoadMaterialDefault();
            material.shader = LoadShaderFromMemory(GROUND_VERTEX, (std::string(snow ? GROUND_SNOW : GROUND_BARE) + PAINTS[i]).c_str());
            material.maps[0].texture = paving, material.maps[1].texture = asphalt;
        }
    }
    sprites = season.sprites;
    std::copy_n(season.ground, GROUNDS, groundMaterials);
    sceneRecolour();
}

void sceneInit() {
    const auto load = [](const char* path) {
        const Texture2D picture = LoadTexture(path);
        SetTextureWrap(picture, TEXTURE_WRAP_REPEAT);
        return picture;
    };
    sky = load("art/night.png");
    skyline = load("art/city.png");
    coastline = load("art/coast.png");
    snowline = load("art/frost.png");
    treeline = load("art/woods.png");
    paving = load("art/paving.png"), asphalt = load("art/asphalt.png");
    plainMaterial = LoadMaterialDefault();
    plainMaterial.shader = LoadShaderFromMemory(PLAIN_VERTEX, PLAIN_FRAGMENT);
    spriteShader = LoadShaderFromMemory(SPRITE_VERTEX, SPRITE_FRAGMENT);
    glowShader = LoadShaderFromMemory(nullptr, GLOW_FRAGMENT);
    outlineShader = LoadShaderFromMemory(nullptr, OUTLINE_FRAGMENT);
    ghostShader = LoadShaderFromMemory(nullptr, GHOST_FRAGMENT);
    screenShader = LoadShaderFromMemory(nullptr, SCREEN_FRAGMENT);
    carModel.build();
}

int sceneResize(int width, int height) {
    SetWindowSize(width, height);
    View& view = game.view;
    pixelSize = std::max(2, (int)std::lround(height / 340.0));
    view.width = (width + pixelSize - 1) / pixelSize;
    view.width += view.width & 1;       // even, so the car sits dead centre
    view.height = (height + pixelSize - 1) / pixelSize;
    for (RenderTexture2D* const texture : {&screen, &carPicture, &ghostPicture}) {
        if (texture->id) UnloadRenderTexture(*texture);
        *texture = LoadRenderTexture(view.width, view.height);
    }
    SetTextureWrap(screen.texture, TEXTURE_WRAP_CLAMP);     // repeats the edge when the picture shakes
    for (const Shader& shader : {outlineShader, ghostShader, screenShader}) set(shader, "size", Vector2{(float)view.width, (float)view.height});
    return pixelSize;
}

void sceneBuild() {
    dress(game.track.snow);
    world.build(game.track);
    setGround("halfWidth", (float)game.track.halfWidth);
}

Place placeOnGround(Vec2 pos, int segment) {
    Place place = game.track.place(pos, segment);
    place.y = world.floorAt(game.track, pos, segment);
    return place;
}

double landUnder(Vector3 pos) { return world.land.heightAt({pos.x, pos.z}); }

void sceneRecolour() {
    const Theme& theme = *game.theme;
    setWorld("light", theme.light);
    setWorld("left", theme.left);
    setWorld("right", theme.right);
    setWorld("haze", hazeNow());
    setGround("moonlight", mix(theme.moonTint, theme.low, 0.15));
}

void sceneDraw(double seconds) {
    setWorld("eye", game.view.eye.pos);
    setWorld("car", game.frame.pos);
    setWorld("nose", game.frame.forward);
    setWorld("wing", game.frame.right);
    setWorld("depth", (float)game.feel.clear);
    setGround("moon", wayBelow(MOON));
    setGround("city", wayBelow(CITY));
    setGround("focal", (float)game.view.focal);
    setGround("clock", (float)std::fmod(game.feel.clock, 1000));

    const int carDrop = drawCarPicture();
    drawGhostPicture();
    findItems();
    BeginTextureMode(screen);
    ClearBackground(game.theme->low);
    drawSky();
    drawGround();
    drawStanding(carDrop);
    drawGlows();
    if (game.track.snow) drawSnow();
    drawStreaks(seconds);
    if (game.showMap) drawMap();
    EndTextureMode();

    BeginDrawing();
    BeginShaderMode(screenShader);
    DrawTexturePro(screen.texture, {(float)game.feel.shakeX, (float)-game.feel.shakeY, (float)game.view.width, (float)-game.view.height},
                   {0, 0, (float)(game.view.width * pixelSize), (float)(game.view.height * pixelSize)}, {0, 0}, 0, WHITE);
    EndShaderMode();
    EndDrawing();
}
