// The camera. It does the arithmetic of a Mode 7 console game, where size on screen
// is focal / depth, and tilts a little with the road on a slope.
#pragma once

#include <cmath>

#include "raymath.h"
#include "rlgl.h"
#include "sim.h"

// Something in the world and the ways it faces.
struct Frame {
    Vector3 pos = {0, 0, 0}, forward = {1, 0, 0}, right = {0, 0, 1}, up = {0, 1, 0};

    // A spot some metres ahead, to the right and up from it.
    Vector3 at(double ahead, double aside, double above) const {
        const auto sum = [&](float p, float f, float r, float u) { return (float)(p + f * ahead + r * aside + u * above); };
        return {sum(pos.x, forward.x, right.x, up.x), sum(pos.y, forward.y, right.y, up.y), sum(pos.z, forward.z, right.z, up.z)};
    }
    Matrix matrix() const {
        return {forward.x, up.x, right.x, pos.x, forward.y, up.y, right.y, pos.y, forward.z, up.z, right.z, pos.z, 0, 0, 0, 1};
    }
};

// Standing on the road at `place` and facing `heading`, which is counted along the
// road's own surface.
inline Frame frameOf(const Place& place, double heading) {
    const double c = std::cos(place.pitch), s = std::sin(place.pitch), turn = heading - std::atan2(place.dir.z, place.dir.x);
    const Vector3 along = {(float)(place.dir.x * c), (float)s, (float)(place.dir.z * c)}, aside = {(float)-place.dir.z, 0, (float)place.dir.x};
    const auto mix = [](Vector3 a, double p, Vector3 b, double q) { return Vector3Add(Vector3Scale(a, (float)p), Vector3Scale(b, (float)q)); };
    return {{(float)place.x, (float)place.y, (float)place.z},
            mix(along, std::cos(turn), aside, std::sin(turn)), mix(aside, std::cos(turn), along, -std::sin(turn)),
            {(float)(-place.dir.x * s), (float)c, (float)(-place.dir.z * s)}};
}

constexpr double CAMERA_HEIGHT = 6;     // metres above the road the car is on

struct View {
    int width = 2, height = 2;      // of the pixel screen
    int horizon = 1;                // row on it that is straight ahead
    double focal = 1;               // in pixels
    double pitch = 0;               // how far it looks up
    Frame eye;

    double depth(Vector3 p) const { return Vector3DotProduct(Vector3Subtract(p, eye.pos), eye.forward); }
    double column(Vector3 p) const { return width / 2.0 + focal * Vector3DotProduct(Vector3Subtract(p, eye.pos), eye.right) / depth(p); }
    double row(Vector3 p) const { return horizon - focal * Vector3DotProduct(Vector3Subtract(p, eye.pos), eye.up) / depth(p); }
    // The row of the road under the car, this far away.
    double roadRow(double depth) const { return horizon + focal * CAMERA_HEIGHT / depth; }

    // The spot in the world that a point on the screen shows, this far away.
    Vector3 at(double column, double row, double depth) const {
        return eye.at(depth, (column - width / 2.0) * depth / focal, (horizon - row) * depth / focal);
    }

    // Sends 3D drawing through this view until EndMode3D(). The nearer it begins, the
    // less well it can tell apart what is far away.
    void begin3D(double nearest = 1.5, double furthest = 6000) const {
        BeginMode3D(Camera3D{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, 60, CAMERA_PERSPECTIVE});
        const double k = nearest / focal, side = width / 2.0 * k;
        rlSetMatrixProjection(MatrixFrustum(-side, side, -(height - horizon) * k, horizon * k, nearest, furthest));
        rlSetMatrixModelview(MatrixLookAt(eye.pos, Vector3Add(eye.pos, eye.forward), eye.up));
        rlDisableBackfaceCulling();
    }
};
