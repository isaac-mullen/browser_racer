#include "ghost.h"

#include <algorithm>
#include <cstring>

#include "game.h"
#include "scene.h"

bool Ghost::load(const std::vector<uint8_t>& recording) {
    *this = {};
    uint32_t format;
    if (recording.size() < sizeof format + 2 * sizeof(Pose)) return false;
    std::memcpy(&format, recording.data(), sizeof format);
    if (format != RECORDING_FORMAT) return false;
    poses.resize((recording.size() - sizeof format) / sizeof(Pose));
    std::memcpy(poses.data(), recording.data() + sizeof format, poses.size() * sizeof(Pose));
    // The track may have become shorter since.
    if (std::any_of(poses.begin(), poses.end(), [](const Pose& pose) { return pose.segment + 1u >= game.track.line.size(); })) poses.clear();
    return !poses.empty();
}

void Ghost::update(double ticks, double seconds) {
    if (poses.empty()) return;
    const double at = std::fmin(ticks / POSE_TICKS, poses.size() - 1.0);        // it stays at the last
    const size_t i = std::min((size_t)at, poses.size() - 2);
    const Pose &a = poses[i], &b = poses[i + 1];
    const double t = at - i;
    const auto mix = [t](double p, double q) { return p + (q - p) * t; };
    const double speed = t < 1 ? std::hypot((double)b.x - a.x, (double)b.z - a.z) / 1000 / (POSE_TICKS * DT) : 0;
    stance.update(t < 0.5 ? a.side : b.side, mix(a.turning, b.turning) / 127, mix(a.steer, b.steer) / 127, speed, seconds);
    heading = mix(a.heading, a.heading + (int16_t)(b.heading - a.heading)) * HEADING_STEP;
    // Both are on the ground, and so is everything in between.
    const auto stand = [&](const Pose& pose) { return frameOf(placeOnGround({pose.x / 1000.0, pose.z / 1000.0}, pose.segment), heading + stance.hang.at); };
    const Frame from = stand(a), to = stand(b);
    const auto blend = [t](Vector3 p, Vector3 q) { return Vector3Lerp(p, q, (float)t); };
    frame = {blend(from.pos, to.pos), blend(from.forward, to.forward), blend(from.right, to.right), blend(from.up, to.up)};
}
