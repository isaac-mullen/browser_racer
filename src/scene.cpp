#include "scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <span>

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
static Texture2D sprites, sky, skyline;
static Material groundMaterial, plainMaterial;
static Shader spriteShader, glowShader, outlineShader, screenShader;
static RenderTexture2D screen, carPicture;
static int pixelSize = 1;               // real pixels to one game pixel

constexpr double HAZE_DEPTH = 260;      // metres, the same as in shaders.h
constexpr Color BOOST = rgb(0x26F);     // the glow of burning nitrous

// The shaders that know about light and distance.
static Shader* const LIT[] = {&groundMaterial.shader, &spriteShader};

static void set(const Shader& shader, const char* name, float value) {
    SetShaderValue(shader, GetShaderLocation(shader, name), &value, SHADER_UNIFORM_FLOAT);
}
static void set(const Shader& shader, const char* name, Vector2 value) {
    SetShaderValue(shader, GetShaderLocation(shader, name), &value, SHADER_UNIFORM_VEC2);
}
static void set(const Shader& shader, const char* name, Color value) {
    const Vector3 rgb = {value.r / 255.0f, value.g / 255.0f, value.b / 255.0f};
    SetShaderValue(shader, GetShaderLocation(shader, name), &rgb, SHADER_UNIFORM_VEC3);
}

static Color mix(Color a, Color b, double t) {
    const auto one = [t](int p, int q) { return (unsigned char)std::lround(p + (q - p) * clamp(t, 0, 1)); };
    return {one(a.r, b.r), one(a.g, b.g), one(a.b, b.b), a.a};
}
static Color add(Color a, Color b, double share) {
    const auto one = [share](int p, int q) { return (unsigned char)std::lround(std::fmin(p + q * share, 255)); };
    return {one(a.r, b.r), one(a.g, b.g), one(a.b, b.b), a.a};
}

static Matrix standing(Vec2 p, double heading) {
    return MatrixMultiply(MatrixRotateY((float)-heading), MatrixTranslate((float)p.x, 0, (float)p.z));
}

static void drawPlain(const Mesh& mesh, Matrix transform, Color tint = WHITE) {
    plainMaterial.maps[MATERIAL_MAP_DIFFUSE].color = tint;
    DrawMesh(mesh, plainMaterial, transform);
}

// ------------------------------------------------------------------------- car

// The car is drawn on its own from one of 72 angles, a few leans and a few
// sizes, always centred the same way. Its pixels hold still between those
// steps, which makes it look like a sprite and not a tiny 3D model.
// Returns how far to move the picture down to put its tyres on the ground.
static int drawCarPicture() {
    const Car& car = game.car;
    const View& view = game.view;
    // Size and angle only change once they are clearly past the next step, so a
    // value resting between two steps cannot flicker.
    const auto settle = [](double& kept, double value, double size) {
        if (std::fabs(value - kept) > size * 0.7) kept = std::round(value / size) * size;
        return kept;
    };
    static double keptScale, keptAngle;
    constexpr double TURN = 2 * PI / 72;
    const auto step = [](double value, double size) { return std::round(value / size) * size; };
    const double depth = view.depth(car.pos), scale = std::exp(settle(keptScale, std::log(view.focal / depth), 0.03));

    View from = view;
    from.eye = {-CAMERA_BACK, 0};
    from.dir = {1, 0};
    from.focal = scale * CAMERA_BACK;

    const double angle = settle(keptAngle, car.heading - game.feel.heading, TURN), closer = -AXLE_REAR * std::fabs(std::cos(angle));
    const Matrix turn = MatrixRotateY((float)-angle);
    const double lean = -step(car.steer * std::fmin(speedOf(car) / 25, 1), 0.5) * 0.05, squat = step(game.feel.push, 0.34) * 0.035;
    const Matrix body = MatrixMultiply(MatrixMultiply(MatrixRotateX((float)lean), MatrixRotateZ((float)squat)), turn);
    // Even in the dark, the player must be able to see their own car.
    const Lamplight lamps = world.lamplight(car.pos);
    const Color light = add(add(mix(game.theme->light, WHITE, 0.3), game.theme->left, 0.5 * lamps.left), game.theme->right, 0.5 * lamps.right);

    BeginTextureMode(carPicture);
    ClearBackground(BLANK);
    from.begin3D(1, 60);
    drawPlain(carModel.shadow, turn);
    drawPlain(carModel.body, body, light);
    drawPlain(game.input & BRAKE ? carModel.brakeLights : carModel.tailLights, body);
    for (const float x : {AXLE_REAR, AXLE_FRONT})
        for (const float z : {-WHEEL_SIDE, WHEEL_SIDE}) {
            const Matrix steer = MatrixRotateY(x > 0 ? (float)-step(car.steer, 0.25) * 0.42f : 0);
            drawPlain(carModel.wheel, MatrixMultiply(MatrixMultiply(steer, MatrixTranslate(x, WHEEL_RADIUS, z)), turn), light);
        }
    EndMode3D();
    EndTextureMode();
    return (int)std::lround(view.row(depth - closer)) - (int)std::lround(from.row(CAMERA_BACK - closer));
}

// -------------------------------------------------------------- sky and ground

static void drawSky() {
    const Theme& theme = *game.theme;
    const View& view = game.view;
    const int middle = view.horizon * 6 / 10;
    DrawRectangleGradientV(0, 0, view.width, middle, theme.high, theme.middle);
    DrawRectangleGradientV(0, middle, view.width, view.horizon - middle, theme.middle, theme.low);

    // The moon is at this column of its picture. The start line faces a little to
    // the left of it, which keeps it clear of the clock.
    constexpr double MOON = 690;
    const double ahead = MOON - std::fmin(74, view.width * 0.3) - view.width / 2.0;
    const double turned = (game.feel.heading - std::atan2(game.track.startDir.z, game.track.startDir.x)) / (2 * PI);
    const double scroll = std::floor(ahead + turned * skyline.width);
    const auto strip = [&](const Texture2D& picture, int bottom, Color tint) {
        const Rectangle from = {(float)scroll, 0, (float)view.width, (float)picture.height};
        DrawTexturePro(picture, from, {0, (float)(bottom - picture.height), from.width, from.height}, {0, 0}, 0, tint);
    };
    strip(sky, view.horizon, theme.moonTint);
    strip(skyline, view.horizon + 2, theme.skylineTint);

    // Traffic in the air: white lights coming, red ones going.
    for (int i = 0; i < 42; i++) {
        const int lane = i % 3, height = 34 + lane * 13 + i * 7 % 4;
        const double along = i * 97.3 + game.feel.clock * (lane == 1 ? -1 : 1) * (7 + i % 5) - scroll;
        const int x = (int)std::floor(along - std::floor(along / skyline.width) * skyline.width);
        DrawRectangle(x, view.horizon - height, 2, 1, lane == 1 ? rgb(0xF45, 200) : rgb(0xFEC, 200));
    }
}

static void drawGround() {
    game.view.begin3D(0.5, 3000);
    rlDisableDepthTest();   // it is all flat, so painting in order is enough
    DrawMesh(world.ground, groundMaterial, MatrixIdentity());
    const Color light = mix(game.theme->light, WHITE, 0.35);
    drawPlain(world.startLine, standing(game.track.start, std::atan2(game.track.startDir.z, game.track.startDir.x)), light);
    for (size_t i = 0; i < game.track.gates.size(); i++) {
        const Gate& gate = game.track.gates[i];
        const Matrix place = standing(gate.centre, std::atan2(gate.dir.z, gate.dir.x));
        if (i + 1 == game.track.gates.size()) drawPlain(world.finishLine, place, light);
        else drawPlain(world.checkpointLine, place, i < game.run.splits.size() ? rgb(0x5E9) : rgb(0x4DF));
    }
    EndMode3D();
}

// ----------------------------------------------------------- what stands up on it

// How a corner of a picture is lit: by street lamps, and by the sky. Haze and
// headlights are added by the shader, and `carries` is how well what shines by
// itself gets through the haze.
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

// The corners of something flat between two spots on the ground.
static Corners upright(Vec2 left, Vec2 right, double bottom, double top) {
    const auto at = [](Vec2 p, double y) { return Vector3{(float)p.x, (float)y, (float)p.z}; };
    return {at(left, top), at(left, bottom), at(right, bottom), at(right, top)};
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

static void drawArt(const Art& a, Vec2 pos, double up, double metres, Light light, bool flip = false) {
    const View& view = game.view;
    const double depth = view.depth(pos), scale = view.focal / depth * metres / a.h;
    drawFacing(a, depth, view.column(pos), view.row(depth, up), a.w * scale, a.h * scale, light, flip);
}

static void drawProp(const Prop& prop) {
    const View& view = game.view;
    const Art* a = prop.art;
    if (a == &art::BOARD && prop.facing.x * view.dir.x + prop.facing.z * view.dir.z < -0.3) a = &art::BOARD_BACK;
    drawArt(*a, prop.pos, 0, a->metres, {prop.lit}, prop.flip);
}

static void drawBuilding(const Building& building) {
    const double half = art::BUILDING_WIDTH / 2;
    // Nothing stops the car from driving into one. It is then left out, so the
    // player can always see where they are.
    for (double back = 0; back <= CAMERA_BACK; back += 2) {
        const Vec2 p = offset(game.car.pos, game.feel.heading, -back, 0);
        const double x = p.x - building.centre.x, z = p.z - building.centre.z;
        const double along = x * building.dir.x + z * building.dir.z, across = z * building.dir.x - x * building.dir.z;
        if (std::fmax(std::fabs(along), std::fabs(across)) < half + 1) return;
    }
    const bool near = game.view.depth(building.centre) < 75;
    Art front = near ? building.front->near : building.front->far;
    const int rows = (int)std::lround(building.height * front.h / front.metres);
    front.y += front.h - rows, front.h = rows;
    // The street lights up the foot of the houses, each side in its own colour.
    const double glow = building.row ? 0.12 : 0.4;
    const Lamplight street = building.side < 0 ? Lamplight{glow, 0} : Lamplight{0, glow};
    for (const Vec2 out : {building.dir, Vec2{-building.dir.x, -building.dir.z}, Vec2{-building.dir.z, building.dir.x}, Vec2{building.dir.z, -building.dir.x}}) {
        const Vec2 wall = {building.centre.x + out.x * half, building.centre.z + out.z * half};
        if ((game.view.eye.x - wall.x) * out.x + (game.view.eye.z - wall.z) * out.z <= 0) continue;     // faces away
        const Vec2 left = {wall.x - out.z * half, wall.z + out.x * half}, right = {wall.x + out.z * half, wall.z - out.x * half};
        // Walls facing different ways differ a little, or corners would not show.
        const Light top = {{}, 0.72 + 0.28 * (out.x * 0.8 + out.z * 0.6), 0.25}, bottom = {street, top.sky, top.carries};
        hang(front, upright(left, right, 0, building.height), top, bottom);
        const Art& roof = building.front->roof;
        hang(roof, upright(left, right, building.height, building.height + roof.metres), top, top);
    }
}

static Vec2 gatePost(const Gate& gate, int side) {
    return {gate.centre.x - gate.dir.z * gate.halfWidth * side, gate.centre.z + gate.dir.x * gate.halfWidth * side};
}

static void drawBanner(const Gate& gate, const Art& a) {
    const double top = art::POST_NEXT.metres - 0.1;
    hang(a, upright(gatePost(gate, -1), gatePost(gate, 1), top - a.metres, top), {}, {});
}

static void drawHanging(const Hanging& hanging) {
    const Art& a = hanging.sign->art;
    const Corners corners = upright(hanging.left, hanging.right, hanging.bottom, hanging.bottom + a.metres);
    hang(a, corners, {}, {}, game.view.column(hanging.left) > game.view.column(hanging.right));     // no mirror writing from behind
}

// A spot behind the exhausts: 0 is between the two, -1 and 1 are in line with them.
static Vec2 exhaust(double side, double behind = 0) {
    return offset(game.car.pos, game.car.heading, EXHAUST_BACK - behind, side * EXHAUST_SIDE);
}

// The blue flame of nitrous, from the exhaust to a spot behind the car.
static void drawFlame(int index) {
    const View& view = game.view;
    const int side = index * 2 - 1;
    const double flicker = 0.85 + 0.3 * chance(), reach = 2.2 * game.feel.boost * flicker;
    const Vec2 pipe = exhaust(side), tip = exhaust(side, reach);
    const double near = view.depth(tip), far = view.depth(pipe);
    const Vector2 a = {(float)view.column(pipe), (float)view.row(far, EXHAUST_HEIGHT)}, b = {(float)view.column(tip), (float)view.row(near, EXHAUST_HEIGHT * 0.8)};
    const Vector2 across = Vector2Scale(Vector2Normalize({b.y - a.y, a.x - b.x}), (float)(0.26 * view.focal / far));
    const auto at = [&](Vector2 p, float right, double depth) { return view.at(p.x + across.x * right, p.y + across.y * right, depth); };
    const Art& art = art::FLAME[((int)(game.feel.clock * 24) + index * 2) % std::size(art::FLAME)];
    hang(art, Corners{at(a, -1, far), at(b, -1, near), at(b, 1, near), at(a, 1, far)}, {}, {});
}

// Everything that stands up, from the furthest to the nearest.
enum Kind { PROP, LAMP, BUILDING, HANGING, PUFF, POST, BANNER, FLAME };
struct Item {
    double depth;
    Kind kind;
    int index;
};
static std::vector<Item> items;

// On the sidewalk the car drives past things that would then stand between it and us.
static bool inTheWay(Vec2 pos, const Art& art) {
    const View& view = game.view;
    const double aside = (pos.z - view.eye.z) * view.dir.x - (pos.x - view.eye.x) * view.dir.z;
    return view.depth(pos) < view.depth(game.car.pos) && std::fabs(aside) < 0.5 + art.metres * art.w / art.h / 2;
}

static void findItems() {
    const View& view = game.view;
    items.clear();
    const auto add = [&](Vec2 pos, Kind kind, int index, double nearest = 0.8) {
        const double depth = view.depth(pos);
        if (depth > nearest && depth < HAZE_DEPTH * 1.6) items.push_back({depth, kind, index});
    };
    for (size_t i = 0; i < world.props.size(); i++)
        if (!inTheWay(world.props[i].pos, *world.props[i].art)) add(world.props[i].pos, PROP, (int)i);
    for (size_t i = 0; i < world.lamps.size(); i++)
        if (!inTheWay(world.lamps[i].pos, art::LAMP)) add(world.lamps[i].pos, LAMP, (int)i);
    for (size_t i = 0; i < world.buildings.size(); i++) add(world.buildings[i].centre, BUILDING, (int)i, -art::BUILDING_WIDTH);
    for (size_t i = 0; i < world.hangings.size(); i++) add(world.hangings[i].left, HANGING, (int)i);
    for (size_t i = 0; i < game.feel.puffs.size(); i++) add(game.feel.puffs[i].pos, PUFF, (int)i, 3.6);     // not in our face
    for (size_t i = 0; i < game.track.gates.size(); i++) {
        add(game.track.gates[i].centre, BANNER, (int)i);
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
        drawArt(art::LAMP, lamp.pos, 0, art::LAMP.metres, {lamp.side < 0 ? Lamplight{0.4, 0} : Lamplight{0, 0.4}}, game.view.column(lamp.head) < game.view.column(lamp.pos));
        break;
    }
    case BUILDING: drawBuilding(world.buildings[item.index]); break;
    case HANGING: drawHanging(world.hangings[item.index]); break;
    case PUFF: {
        const Puff& puff = game.feel.puffs[item.index];
        const double t = puff.age / puff.life;
        const int frame = (int)(t * 4), step = (int)std::lround(puff.charge * (art::TURBO_STEPS - 1));
        drawArt(puff.charge > 0 ? art::turboSmoke(step, frame) : art::SMOKE[frame], puff.pos, t * 0.3, puff.size * (0.6 + t), {world.lamplight(puff.pos)});
        break;
    }
    case POST: {
        const Art& a = isFinish ? art::POST_FINISH : done ? art::POST_DONE : art::POST_NEXT;
        drawArt(a, gatePost(game.track.gates[gate], item.index % 2 * 2 - 1), 0, a.metres, {});
        break;
    }
    case BANNER: drawBanner(game.track.gates[gate], isFinish ? art::BANNER_FINISH : done ? art::BANNER_DONE : art::BANNER_NEXT); break;
    case FLAME: drawFlame(item.index); break;
    }
}

template <typename Draw>
static void withSprites(const Shader& shader, Draw draw) {
    game.view.begin3D(0.5, 700);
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
    const double carDepth = game.view.depth(game.car.pos);
    const auto nearer = std::find_if(items.begin(), items.end(), [&](const Item& item) { return item.depth < carDepth; });
    withSprites(spriteShader, [&] { std::for_each(items.begin(), nearer, drawItem); });
    BeginShaderMode(outlineShader);
    DrawTextureRec(carPicture.texture, {0, 0, (float)game.view.width, (float)-game.view.height}, {0, (float)carDrop}, WHITE);
    EndShaderMode();
    withSprites(spriteShader, [&] { std::for_each(nearer, items.end(), drawItem); });
}

// A soft ball of light, added to what is there. `up` and `radius` are in metres.
static void drawGlow(Vec2 pos, double up, double radius, Color color, double strength) {
    const View& view = game.view;
    const double depth = view.depth(pos);
    if (depth < 0.8) return;
    const double x = view.column(pos), y = view.row(depth, up), size = radius * view.focal / depth;
    const double clear = std::exp(-std::pow(depth / HAZE_DEPTH, 2));    // what the haze leaves of it
    rlColor4ub(color.r, color.g, color.b, (unsigned char)(255 * clamp(strength * clear, 0, 1)));
    for (const auto& [u, v] : {std::pair{-1, -1}, {-1, 1}, {1, 1}, {1, -1}}) {
        const Vector3 p = view.at(x + u * size, y + v * size, depth);
        rlTexCoord2f((float)u, (float)v);
        rlVertex3f(p.x, p.y, p.z);
    }
}

// The colour of a mini turbo tells how much there is: from yellow to blue to
// purple, which is as much as fits. The smoke in art.h is a muted version.
static Color turboColor(double amount) {
    constexpr Color STEPS[art::TURBO_STEPS] = {rgb(0xFD2), rgb(0xFE4), rgb(0xFE8), rgb(0xCEF), rgb(0x4AF), rgb(0x37F), rgb(0x54F), rgb(0x73F), rgb(0x92F)};
    const double at = clamp(amount, 0, 1) * (std::size(STEPS) - 1);
    const size_t step = std::min((size_t)at, std::size(STEPS) - 2);
    return mix(STEPS[step], STEPS[step + 1], at - step);
}

// Sparks fly from the rear wheels as a drift saves up its turbo, more the more
// there is. When it goes off there is a short flame.
static void drawTurbo() {
    const Car& car = game.car;
    if (const double saved = car.turboSaved(game.tuning); saved > 0) {
        const Color color = turboColor(saved);
        for (const double side : {-WHEEL_SIDE, WHEEL_SIDE}) {
            const Vec2 wheel = offset(car.pos, car.heading, AXLE_REAR - 0.5, side);
            drawGlow(wheel, 0.1, 0.8 + 0.4 * saved, color, 0.25);
            for (int i = 0; i < 1 + 3 * saved; i++) {
                const double behind = chance() * (0.6 + 1.2 * saved);
                drawGlow(offset(wheel, car.heading, -behind, (chance() - 0.5) * (0.4 + behind)), chance() * (0.3 + 0.7 * saved), 0.18, color, 1);
            }
        }
    }
    if (const double turbo = game.feel.turbo; turbo > 0.05) {
        const Color color = turboColor(game.feel.fired), hot = mix(color, WHITE, 0.5);
        const double reach = (0.6 + 1.6 * turbo) * (0.85 + 0.3 * chance());
        for (const int side : {-1, 1})
            for (int i = 0; i < 12; i++) drawGlow(exhaust(side, reach * i / 11), EXHAUST_HEIGHT, 0.4 - 0.02 * i, i < 3 ? hot : color, 0.5);
        drawGlow(exhaust(0, reach / 2), 0.1, 1 + 2 * turbo, color, 0.3 + 0.3 * turbo);
    }
}

// Light round everything that shines in the dark.
static void drawGlows() {
    game.view.begin3D(0.5, 700);    // buildings still hide what is behind them
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ADDITIVE);
    BeginShaderMode(glowShader);
    rlBegin(RL_QUADS);
    for (const Lamp& lamp : world.lamps)
        if (!inTheWay(lamp.pos, art::LAMP)) drawGlow(lamp.head, 7.4, 2.8, lamp.side < 0 ? game.theme->left : game.theme->right, 0.8);
    for (const Hanging& hanging : world.hangings) {
        const float metres = hanging.sign->art.metres;
        const double x = hanging.right.x - hanging.left.x, z = hanging.right.z - hanging.left.z;
        const int count = (int)std::fmax(1, std::round(std::hypot(x, z) / metres / 1.6));       // one is enough unless it is wide
        for (int i = 0; i < count; i++) {
            const double along = (i + 0.5) / count;
            drawGlow({hanging.left.x + x * along, hanging.left.z + z * along}, hanging.bottom + metres / 2, metres * 0.9, rgb(hanging.sign->glow), 0.35);
        }
    }
    const bool braking = game.input & BRAKE;
    for (const double side : {-0.7, 0.7})
        drawGlow(offset(game.car.pos, game.car.heading, -2.2, side), 0.7, braking ? 1.4 : 0.8, rgb(0xF12), braking ? 0.8 : 0.45);
    const double boost = game.feel.boost;
    if (boost > 0.1) {
        drawGlow(exhaust(0, 0.7 * boost), 0.3, 1.6 * boost, BOOST, 0.6);
        drawGlow(exhaust(0, 1.4 * boost), 0, 4 * boost, BOOST, 0.4 + 0.2 * chance());
    }
    drawTurbo();
    rlEnd();
    EndShaderMode();
    EndBlendMode();
    rlEnableDepthMask();
    EndMode3D();
}

// --------------------------------------------------------------------- overlay

// Streaks of air rushing out from the horizon as the car nears top speed, and
// many more of them on nitrous. A mini turbo brings some out too.
static void drawStreaks(double seconds) {
    static struct { double angle, distance; } streaks[48];
    const View& view = game.view;
    const double boost = game.feel.boost, speed = shareOfTopSpeed() * (1 + 0.6 * boost);
    const double strength = game.calm ? 0 : std::fmax(clamp((speed - 0.62) / 0.38, 0, 1), std::fmax(boost, 0.8 * game.feel.turbo));
    if (strength <= 0) return;
    const double reach = std::hypot(view.width, view.height) / 2;
    const Color color = mix(WHITE, rgb(0x4CF), 0.7 * boost);
    const int count = (int)(24 + 24 * boost);
    for (auto& streak : std::span(streaks).first(count)) {
        streak.distance += seconds * (0.5 + streak.distance * 4) * speed;
        if (streak.distance < 0.4 || streak.distance > 1.1) streak = {chance() * 2 * PI, 0.45 + chance() * 0.5};
        const double from = reach * streak.distance, to = from * (1 + (0.22 + 0.25 * boost) * strength);
        const double x = std::cos(streak.angle), y = std::sin(streak.angle);
        DrawLine((int)(view.width / 2.0 + x * from), (int)(view.horizon + y * from),
                 (int)(view.width / 2.0 + x * to), (int)(view.horizon + y * to), Fade(color, (float)((0.45 + 0.35 * boost) * strength)));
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
    dot(game.car.pos, 4, rgb(0xF34));
}

// ----------------------------------------------------------------------- whole

void sceneInit() {
    const auto load = [](const char* path) {
        const Texture2D picture = LoadTexture(path);
        SetTextureWrap(picture, TEXTURE_WRAP_REPEAT);
        return picture;
    };
    sprites = LoadTexture("art/sprites.png");
    sky = load("art/night.png");
    skyline = load("art/city.png");
    plainMaterial = LoadMaterialDefault();
    plainMaterial.shader = LoadShaderFromMemory(PLAIN_VERTEX, PLAIN_FRAGMENT);
    groundMaterial = LoadMaterialDefault();
    groundMaterial.shader = LoadShaderFromMemory(GROUND_VERTEX, GROUND_FRAGMENT);
    groundMaterial.maps[0].texture = load("art/paving.png");
    groundMaterial.maps[1].texture = load("art/asphalt.png");
    spriteShader = LoadShaderFromMemory(SPRITE_VERTEX, SPRITE_FRAGMENT);
    glowShader = LoadShaderFromMemory(nullptr, GLOW_FRAGMENT);
    outlineShader = LoadShaderFromMemory(nullptr, OUTLINE_FRAGMENT);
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
    if (screen.id) UnloadRenderTexture(screen), UnloadRenderTexture(carPicture);
    screen = LoadRenderTexture(view.width, view.height);
    carPicture = LoadRenderTexture(view.width, view.height);
    SetTextureWrap(screen.texture, TEXTURE_WRAP_CLAMP);     // repeats the edge when the picture shakes
    for (const Shader& shader : {outlineShader, screenShader}) set(shader, "size", Vector2{(float)view.width, (float)view.height});
    return pixelSize;
}

void sceneBuild() {
    world.build(game.track);
    set(groundMaterial.shader, "halfWidth", (float)game.track.halfWidth);
}

void sceneRecolour() {
    const Theme& theme = *game.theme;
    for (const Shader* shader : LIT) {
        set(*shader, "light", theme.light);
        set(*shader, "left", theme.left);
        set(*shader, "right", theme.right);
        set(*shader, "haze", theme.haze);
    }
}

void sceneDraw(double seconds) {
    const Car& car = game.car;
    const Vector3 eye = {(float)game.view.eye.x, (float)game.view.eyeHeight, (float)game.view.eye.z};
    const Vector4 place = {(float)car.pos.x, (float)car.pos.z, (float)std::cos(car.heading), (float)std::sin(car.heading)};
    for (const Shader* shader : LIT) {
        SetShaderValue(*shader, GetShaderLocation(*shader, "eye"), &eye, SHADER_UNIFORM_VEC3);
        SetShaderValue(*shader, GetShaderLocation(*shader, "car"), &place, SHADER_UNIFORM_VEC4);
    }
    set(groundMaterial.shader, "focal", (float)game.view.focal);

    const int carDrop = drawCarPicture();
    findItems();
    BeginTextureMode(screen);
    ClearBackground(game.theme->low);
    drawSky();
    drawGround();
    drawStanding(carDrop);
    drawGlows();
    drawStreaks(seconds);
    drawMap();
    EndTextureMode();

    BeginDrawing();
    BeginShaderMode(screenShader);
    DrawTexturePro(screen.texture, {(float)game.feel.shakeX, (float)-game.feel.shakeY, (float)game.view.width, (float)-game.view.height},
                   {0, 0, (float)(game.view.width * pixelSize), (float)(game.view.height * pixelSize)}, {0, 0}, 0, WHITE);
    EndShaderMode();
    EndDrawing();
}
