// The camera: level, above flat ground, facing the horizon. This is the
// arithmetic of a Mode 7 console game, where size on screen is focal / depth.
#pragma once

#include <cmath>

#include "raymath.h"
#include "rlgl.h"
#include "sim.h"

struct View {
    int width = 2, height = 2;      // of the pixel screen
    int horizon = 1;                // row on it
    double focal = 1;               // in pixels
    double eyeHeight = 3;           // metres
    Vec2 eye, dir = {1, 0};

    double depth(Vec2 p) const { return (p.x - eye.x) * dir.x + (p.z - eye.z) * dir.z; }
    double column(Vec2 p) const { return width / 2.0 + focal * ((p.z - eye.z) * dir.x - (p.x - eye.x) * dir.z) / depth(p); }
    double row(double depth, double up = 0) const { return horizon + focal * (eyeHeight - up) / depth; }

    // The spot in the world that a point on the screen shows, this far away.
    Vector3 at(double column, double row, double depth) const {
        const double right = (column - width / 2.0) * depth / focal;
        return {(float)(eye.x + dir.x * depth - dir.z * right), (float)(eyeHeight - (row - horizon) * depth / focal),
                (float)(eye.z + dir.z * depth + dir.x * right)};
    }

    // Sends 3D drawing through this view until EndMode3D().
    void begin3D(double nearest, double furthest) const {
        BeginMode3D(Camera3D{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, 60, CAMERA_PERSPECTIVE});
        const double k = nearest / focal, side = width / 2.0 * k;
        const Vector3 from = {(float)eye.x, (float)eyeHeight, (float)eye.z};
        const Vector3 to = {(float)(eye.x + dir.x), (float)eyeHeight, (float)(eye.z + dir.z)};
        rlSetMatrixProjection(MatrixFrustum(-side, side, -(height - horizon) * k, horizon * k, nearest, furthest));
        rlSetMatrixModelview(MatrixLookAt(from, to, {0, 1, 0}));
        rlDisableBackfaceCulling();
    }
};
