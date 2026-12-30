// Collects coloured triangles and hands them to the GPU.
#pragma once

#include <cstring>
#include <initializer_list>
#include <vector>

#include "raylib.h"

class MeshBuilder {
    std::vector<Vector3> points, normals;
    std::vector<Vector2> coords;
    std::vector<Color> colors;

public:
    void vertex(Vector3 point, Color color, Vector2 coord = {0, 0}, Vector3 normal = {0, 1, 0}) {
        points.push_back(point);
        normals.push_back(normal);
        coords.push_back(coord);
        colors.push_back(color);
    }

    // A flat shape with its corners in order round the edge.
    void face(std::initializer_list<Vector3> corners, Color color) {
        const Vector3* c = corners.begin();
        for (size_t i = 2; i < corners.size(); i++)
            for (const Vector3 p : {c[0], c[i - 1], c[i]}) vertex(p, color);
    }

    // Replaces whatever `mesh` held before. Without any triangles that leaves it empty.
    void upload(Mesh& mesh) {
        if (mesh.vertexCount) UnloadMesh(mesh);
        mesh = {};
        if (points.empty()) return;
        mesh.vertexCount = (int)points.size();
        mesh.triangleCount = mesh.vertexCount / 3;
        const auto give = [](auto*& to, const auto& from) {
            const size_t bytes = from.size() * sizeof from[0];
            to = static_cast<std::remove_reference_t<decltype(to)>>(MemAlloc((unsigned)bytes));
            std::memcpy(to, from.data(), bytes);
        };
        give(mesh.vertices, points);
        give(mesh.normals, normals);
        give(mesh.texcoords, coords);
        give(mesh.colors, colors);
        UploadMesh(&mesh, false);
    }
};

// Colours are written the way the art is drawn: four bits each of red, green and
// blue, so rgb(0xF80) is orange. The final shader keeps the whole screen to these.
constexpr Color rgb(unsigned hex, unsigned char alpha = 255) {
    return {(unsigned char)((hex >> 8 & 15) * 17), (unsigned char)((hex >> 4 & 15) * 17),
            (unsigned char)((hex & 15) * 17), alpha};
}
