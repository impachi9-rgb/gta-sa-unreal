#include "AnimClip.h"

#include <cmath>
#include <iostream>

// Keyframe sampling of the converted clips: clamped ends, linear translations and
// shortest-arc spherical rotations. Not yet compared with CAnimBlendNode in the exe.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool Near(float a, float b) {
    return std::fabs(a - b) < 1e-5f;
}

}

int main() {
    const float s = std::sqrt(0.5f);
    sa::AnimTrack track;
    track.rotationTimes = {0.0f, 1.0f};
    track.rotations = {{0, 0, 0, 1}, {0, 0, s, s}}; // identity to 90 degrees about z
    track.translationTimes = {0.0f, 2.0f};
    track.translations = {{0, 0, 0}, {2, 4, -6}};

    sa::Quaternion q;
    Check(sa::SampleRotation(track, 0.5f, q), "rotation keys present");
    const float half = std::sin(3.14159265f / 8);
    Check(Near(q.z, half) && Near(q.w, std::cos(3.14159265f / 8)) && Near(q.x, 0) && Near(q.y, 0),
        "half way is 45 degrees about z");
    Check(sa::SampleRotation(track, -1.0f, q) && Near(q.w, 1), "before the first key holds the first");
    Check(sa::SampleRotation(track, 5.0f, q) && Near(q.z, s), "after the last key holds the last");

    const sa::Quaternion flipped = sa::Slerp({0, 0, 0, 1}, {0, 0, -s, -s}, 0.5f);
    Check(Near(flipped.z, half) && Near(flipped.w, std::cos(3.14159265f / 8)), "slerp takes the shorter arc");

    sa::Vector3 t;
    Check(sa::SampleTranslation(track, 0.5f, t) && Near(t.x, 0.5f) && Near(t.y, 1) && Near(t.z, -1.5f),
        "translations interpolate linearly");
    const sa::Vector3 gta = sa::GltfToGta(sa::Vector3{1, 2, 3});
    Check(gta.x == 1 && gta.y == -3 && gta.z == 2, "GTA (x, y, z) = glTF (x, -z, y)");
    const sa::Vector3 back = sa::GtaToGltf(gta);
    Check(back.x == 1 && back.y == 2 && back.z == 3, "and back");
    const sa::Quaternion axes = sa::GltfToGta(sa::Quaternion{0.1f, 0.2f, 0.3f, 0.9f});
    Check(axes.x == 0.1f && axes.y == -0.3f && axes.z == 0.2f && axes.w == 0.9f, "rotation axes follow the vectors");
    sa::AnimTrack empty;
    Check(!sa::SampleTranslation(empty, 0.0f, t) && !sa::SampleRotation(empty, 0.0f, q), "no keys, no sample");
    return failures == 0 ? 0 : 1;
}
