#include "car_model.h"

#include <array>
#include <cmath>
#include <initializer_list>

#include "mesh.h"
#include "raymath.h"

constexpr Color PAINT[] = {rgb(0x611), rgb(0x911), rgb(0xB12), rgb(0xD22), rgb(0xE33), rgb(0xF65)};
constexpr Color CARBON = rgb(0x223), CARBON_LIT = rgb(0x445), SHADE = rgb(0x112);
constexpr Color GLASS = rgb(0x235), GLASS_SHINE = rgb(0x58B);

// One slice across the car. Its points run from the sill, up and over the
// shoulder, to the middle: each is a half width and a height.
struct Slice { float x; std::array<Vector2, 5> edge; };

// The paint is lighter the more it faces up and back, towards the player, and
// the same on both sides.
static Color paint(Vector3 a, Vector3 b, Vector3 c) {
    Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a)));
    if (n.y < 0) n = Vector3Negate(n);
    const float light = 0.08f + 0.68f * n.y + 0.55f * std::fmax(-n.x, 0) - 0.35f * std::fmax(n.x, 0);
    return PAINT[(int)Clamp(light * 6, 0, 5)];
}

static void skin(MeshBuilder& m, const Slice* slices, int count) {
    for (int i = 0; i + 1 < count; i++)
        for (size_t k = 0; k + 1 < slices[i].edge.size(); k++)
            for (const float side : {-1.0f, 1.0f}) {
                const auto at = [&](int slice, size_t point) {
                    const Vector2 p = slices[slice].edge[point];
                    return Vector3{slices[slice].x, p.y, side * p.x};
                };
                const Vector3 a = at(i, k), b = at(i, k + 1), c = at(i + 1, k + 1), d = at(i + 1, k);
                m.face({a, b, c, d}, paint(a, b, c));
            }
}

// Something flat on the sides of a skin, given as spots along it and how high up they
// are. A drift shows them well.
struct Spot { float x, y; };
static void onSides(MeshBuilder& m, const Slice* slices, std::initializer_list<Spot> spots, Color color, float lift = 0.02f) {
    for (const float side : {-1.0f, 1.0f}) {
        const auto at = [&](const Spot& p) {
            const Slice* s = slices;
            while (s[1].x < p.x) s++;
            const auto wide = [&p](const Slice& slice) {
                const size_t k = p.y > slice.edge[1].y ? 1 : 0;
                const Vector2 a = slice.edge[k], b = slice.edge[k + 1];
                return Lerp(a.x, b.x, Clamp((p.y - a.y) / (b.y - a.y), 0, 1));
            };
            return Vector3{p.x, p.y, side * (Lerp(wide(s[0]), wide(s[1]), (p.x - s[0].x) / (s[1].x - s[0].x)) + lift)};
        };
        const Spot* p = spots.begin();
        for (size_t i = 2; i < spots.size(); i++) m.face({at(p[0]), at(p[i - 1]), at(p[i])}, color);
    }
}

// Closes one end of the skin.
static void cap(MeshBuilder& m, const Slice& s, Color color) {
    const Vector3 middle = {s.x, s.edge[0].y, 0};
    for (size_t k = 0; k + 1 < s.edge.size(); k++)
        for (const float side : {-1.0f, 1.0f})
            m.face({middle, {s.x, s.edge[k].y, side * s.edge[k].x}, {s.x, s.edge[k + 1].y, side * s.edge[k + 1].x}}, color);
}

static void box(MeshBuilder& m, Vector3 lo, Vector3 hi, Color top, Color rear, Color side) {
    m.face({{lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}}, top);
    m.face({{lo.x, lo.y, lo.z}, {lo.x, lo.y, hi.z}, {lo.x, hi.y, hi.z}, {lo.x, hi.y, lo.z}}, rear);
    m.face({{hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {hi.x, hi.y, lo.z}}, rear);
    m.face({{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z}}, side);
    m.face({{lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}}, side);
}

// A strip lying across a slope that runs from (x0, y0) to (x1, y1), between two
// fractions of the way along it, with its own half width at each end.
struct Slope { float x0, y0, x1, y1; };
static void strip(MeshBuilder& m, Slope s, float from, float to, float half0, float half1, Color color, float lift = 0.012f) {
    const auto at = [&](float t, float z) { return Vector3{Lerp(s.x0, s.x1, t), Lerp(s.y0, s.y1, t) + lift, z}; };
    m.face({at(from, -half0), at(from, half0), at(to, half1), at(to, -half1)}, color);
}

// A patch on the flat tail panel.
static void onTail(MeshBuilder& m, float z0, float z1, float y0, float y1, Color color, float out = 0.01f) {
    const float x = -2.20f - out;
    m.face({{x, y0, z0}, {x, y0, z1}, {x, y1, z1}, {x, y1, z0}}, color);
}

void CarModel::build() {
    // Low nose, narrow waist and wide hips over the driven wheels.
    constexpr Slice hull[] = {
        {-2.20f, {{{0.84f, 0.44f}, {0.96f, 0.60f}, {0.94f, 0.80f}, {0.74f, 0.86f}, {0, 0.86f}}}},
        {-1.92f, {{{0.90f, 0.32f}, {1.01f, 0.56f}, {0.99f, 0.85f}, {0.77f, 0.91f}, {0, 0.90f}}}},
        {-1.36f, {{{0.92f, 0.26f}, {1.03f, 0.56f}, {1.00f, 0.88f}, {0.76f, 0.94f}, {0, 0.92f}}}},
        {-0.75f, {{{0.90f, 0.20f}, {0.98f, 0.50f}, {0.93f, 0.80f}, {0.72f, 0.86f}, {0, 0.86f}}}},
        {-0.05f, {{{0.88f, 0.18f}, {0.92f, 0.44f}, {0.89f, 0.70f}, {0.72f, 0.78f}, {0, 0.79f}}}},
        {0.75f, {{{0.88f, 0.18f}, {0.95f, 0.44f}, {0.92f, 0.70f}, {0.70f, 0.75f}, {0, 0.76f}}}},
        {1.34f, {{{0.90f, 0.20f}, {0.99f, 0.48f}, {0.94f, 0.75f}, {0.66f, 0.70f}, {0, 0.68f}}}},
        {1.90f, {{{0.86f, 0.20f}, {0.93f, 0.40f}, {0.86f, 0.60f}, {0.60f, 0.58f}, {0, 0.57f}}}},
        {2.30f, {{{0.66f, 0.20f}, {0.74f, 0.32f}, {0.66f, 0.42f}, {0.46f, 0.43f}, {0, 0.43f}}}},
    };
    constexpr Slice cabin[] = {
        {-1.70f, {{{0.60f, 0.88f}, {0.60f, 0.89f}, {0.58f, 0.90f}, {0.54f, 0.91f}, {0, 0.91f}}}},
        {-0.55f, {{{0.72f, 0.84f}, {0.66f, 0.98f}, {0.57f, 1.12f}, {0.48f, 1.16f}, {0, 1.16f}}}},
        {0.10f, {{{0.72f, 0.77f}, {0.67f, 0.95f}, {0.58f, 1.11f}, {0.49f, 1.15f}, {0, 1.15f}}}},
        {1.05f, {{{0.62f, 0.72f}, {0.61f, 0.73f}, {0.58f, 0.74f}, {0.54f, 0.75f}, {0, 0.75f}}}},
    };
    MeshBuilder m;
    skin(m, hull, std::size(hull));
    cap(m, hull[0], PAINT[2]);
    cap(m, hull[std::size(hull) - 1], SHADE);
    skin(m, cabin, std::size(cabin));

    // Glass, and a louvred cover over the engine between two buttresses.
    constexpr Slope cover = {-1.70f, 0.91f, -0.55f, 1.16f}, screen = {0.10f, 1.15f, 1.05f, 0.75f};
    strip(m, cover, 0.04f, 0.97f, 0.42f, 0.44f, SHADE);
    for (const float t : {0.10f, 0.27f, 0.44f}) strip(m, cover, t, t + 0.09f, 0.40f, 0.41f, CARBON_LIT, 0.02f);
    strip(m, cover, 0.62f, 0.94f, 0.41f, 0.43f, GLASS, 0.02f);
    strip(m, cover, 0.70f, 0.86f, 0.20f, 0.20f, GLASS_SHINE, 0.026f);
    strip(m, {-0.55f, 1.16f, 0.10f, 1.15f}, 0, 1, 0.45f, 0.46f, CARBON);
    strip(m, screen, 0.05f, 0.96f, 0.47f, 0.54f, GLASS_SHINE);
    for (const float side : {-1.0f, 1.0f}) {
        // Skirt and mirror.
        box(m, {-0.98f, 0.14f, side > 0 ? 0.80f : -0.97f}, {0.98f, 0.26f, side > 0 ? 0.97f : -0.80f}, CARBON, CARBON, CARBON);
        box(m, {0.50f, 0.84f, side > 0 ? 0.84f : -1.06f}, {0.66f, 0.95f, side > 0 ? 1.06f : -0.84f}, PAINT[5], PAINT[3], PAINT[2]);
        // The dark of each wheel arch.
        for (const float axle : {AXLE_REAR, AXLE_FRONT}) {
            const float z = side * (axle < 0 ? 1.036f : 1.0f);
            for (int i = 0; i < 6; i++) {
                const float a = PI * i / 6, b = PI * (i + 1) / 6, r = WHEEL_RADIUS + 0.05f;
                m.face({{axle, 0.20f, z}, {axle + r * cosf(a), WHEEL_RADIUS + r * sinf(a), z}, {axle + r * cosf(b), WHEEL_RADIUS + r * sinf(b), z}}, SHADE);
            }
        }
        // Bonnet vents.
        m.face({{1.22f, 0.71f, side * 0.18f}, {1.22f, 0.72f, side * 0.46f}, {1.52f, 0.67f, side * 0.40f}, {1.52f, 0.66f, side * 0.18f}}, SHADE);
    }

    // The doors: glass with the sky in it, a seam around them, a handle, and the air
    // intake behind.
    onSides(m, cabin, {{-1.10f, 0.91f}, {-0.55f, 0.89f}, {-0.55f, 1.09f}}, GLASS, 0.03f);
    onSides(m, cabin, {{-0.55f, 0.89f}, {0.10f, 0.83f}, {0.10f, 1.08f}, {-0.55f, 1.09f}}, GLASS, 0.03f);
    onSides(m, cabin, {{0.10f, 0.83f}, {0.78f, 0.79f}, {0.10f, 1.08f}}, GLASS, 0.03f);
    onSides(m, cabin, {{-0.36f, 0.88f}, {-0.16f, 0.87f}, {0.06f, 1.07f}, {-0.14f, 1.08f}}, GLASS_SHINE, 0.035f);
    onSides(m, hull, {{0.62f, 0.28f}, {0.68f, 0.28f}, {0.68f, 0.72f}, {0.62f, 0.72f}}, SHADE);
    onSides(m, hull, {{-0.26f, 0.28f}, {-0.20f, 0.28f}, {-0.30f, 0.70f}, {-0.36f, 0.70f}}, SHADE);
    onSides(m, hull, {{-0.22f, 0.60f}, {-0.04f, 0.59f}, {-0.04f, 0.63f}, {-0.22f, 0.64f}}, PAINT[5]);
    onSides(m, hull, {{-0.92f, 0.42f}, {-0.40f, 0.48f}, {-0.48f, 0.66f}, {-0.98f, 0.76f}}, SHADE);

    // The tail, which is what the player sees the whole time.
    onTail(m, -0.90f, 0.90f, 0.58f, 0.78f, SHADE);
    m.face({{-2.21f, 0.50f, -0.72f}, {-2.21f, 0.50f, 0.72f}, {-2.08f, 0.22f, 0.66f}, {-2.08f, 0.22f, -0.66f}}, SHADE);
    for (const float z : {-0.58f, -0.38f, 0.33f, 0.53f})
        m.face({{-2.215f, 0.48f, z}, {-2.215f, 0.48f, z + 0.05f}, {-2.125f, 0.30f, z + 0.05f}, {-2.125f, 0.30f, z}}, CARBON_LIT);
    for (const float side : {-1.0f, 1.0f})
        box(m, {EXHAUST_BACK, EXHAUST_HEIGHT - 0.06f, side * EXHAUST_SIDE - 0.07f},
            {-2.0f, EXHAUST_HEIGHT + 0.06f, side * EXHAUST_SIDE + 0.07f}, rgb(0xDDE), rgb(0x99A), rgb(0x667));

    // A low wing on two stays.
    for (const float side : {-1.0f, 1.0f}) {
        box(m, {-2.14f, 0.86f, side * 0.50f - 0.03f}, {-2.00f, 1.04f, side * 0.50f + 0.03f}, SHADE, SHADE, SHADE);
        box(m, {-2.34f, 0.98f, side * 0.93f - 0.03f}, {-1.96f, 1.12f, side * 0.93f + 0.03f}, CARBON, SHADE, CARBON);
    }
    box(m, {-2.32f, 1.04f, -0.92f}, {-2.02f, 1.08f, 0.92f}, PAINT[5], PAINT[1], PAINT[2]);
    m.upload(body);

    // A thin light bar with a brighter block at each end, and the headlights.
    MeshBuilder lit, braking;
    for (MeshBuilder* lights : {&lit, &braking})
        onSides(*lights, hull, {{1.92f, 0.46f}, {2.24f, 0.36f}, {2.24f, 0.41f}, {1.92f, 0.56f}}, rgb(0xDEF));
    onTail(lit, -0.86f, 0.86f, 0.67f, 0.71f, rgb(0xC12), 0.02f);
    onTail(braking, -0.86f, 0.86f, 0.65f, 0.73f, rgb(0xF45), 0.03f);
    for (const float side : {-1.0f, 1.0f}) {
        onTail(lit, side * 0.50f, side * 0.88f, 0.62f, 0.76f, rgb(0xF23), 0.025f);
        onTail(braking, side * 0.46f, side * 0.90f, 0.60f, 0.78f, rgb(0xF45), 0.035f);
        onTail(braking, side * 0.54f, side * 0.82f, 0.64f, 0.74f, rgb(0xFDC), 0.045f);
    }
    lit.upload(tailLights);
    braking.upload(brakeLights);

    // Short at the back, so it stays tucked in behind the tyres.
    MeshBuilder under;
    under.face({{-1.75f, 0, -0.92f}, {-1.55f, 0, -1.08f}, {1.8f, 0, -1.06f}, {2.25f, 0, -0.7f},
                {2.25f, 0, 0.7f}, {1.8f, 0, 1.06f}, {-1.55f, 0, 1.08f}, {-1.75f, 0, 0.92f}}, rgb(0x000, 150));
    under.upload(shadow);

    MeshBuilder w;
    constexpr int SIDES = 15;
    constexpr float HALF = 0.16f;
    for (int i = 0; i < SIDES; i++) {
        const float a = 2 * PI * i / SIDES, b = 2 * PI * (i + 1) / SIDES;
        const auto rim = [](float angle, float radius, float z) { return Vector3{radius * cosf(angle), radius * sinf(angle), z}; };
        w.face({rim(a, WHEEL_RADIUS, -HALF), rim(b, WHEEL_RADIUS, -HALF), rim(b, WHEEL_RADIUS, HALF), rim(a, WHEEL_RADIUS, HALF)}, i % 2 ? rgb(0x223) : rgb(0x334));
        for (const float z : {-HALF, HALF}) {
            w.face({rim(a, WHEEL_RADIUS, z), rim(b, WHEEL_RADIUS, z), {0, 0, z}}, rgb(0x223));
            w.face({rim(a, 0.27f, z * 1.05f), rim(b, 0.27f, z * 1.05f), {0, 0, z * 1.05f}}, rgb(0x889));
            w.face({rim(a, 0.22f, z * 1.1f), rim(b, 0.22f, z * 1.1f), {0, 0, z * 1.1f}}, i % 3 ? rgb(0x334) : rgb(0xCCD));
        }
    }
    w.upload(wheel);
}
