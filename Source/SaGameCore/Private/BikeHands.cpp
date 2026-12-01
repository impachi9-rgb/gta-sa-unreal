#include "BikeRiderAnims.h"

namespace sa {
namespace {
Vector3 Add(Vector3 a, Vector3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vector3 Subtract(Vector3 a, Vector3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vector3 Scale(Vector3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
Vector3 InverseRotate(const Matrix& m, Vector3 v) {
    return {(m.right.y * v.y + m.right.z * v.z) + m.right.x * v.x,
            (m.forward.y * v.y + m.forward.x * v.x) + m.forward.z * v.z,
            (m.up.y * v.y + m.up.x * v.x) + m.up.z * v.z};
}
}

void FixHandsToBars(int model, bool player, BikeRiderAnimsState& s, const Matrix& chassis,
                   Vector3 dummy, std::span<const int> ids, std::span<Matrix> bones) {
    if (!s.fixLeftHand && !s.fixRightHand) return;
    const auto bone = [&](int id) -> Matrix* {
        for (std::size_t i = 0; i < ids.size() && i < bones.size(); ++i)
            if (ids[i] == id) return &bones[i];
        return nullptr;
    };
    const auto translate = [&](int id, Vector3 delta) {
        if (auto* m = bone(id)) m->position = Add(m->position, delta);
    };
    Vector3 target = dummy;
    // ESP advances by four at 0x6B8077: the subsequent tests address y and z.
    if (dummy.x == 0.f && dummy.y == 0.f && dummy.z == 0.f) {
        target = model == 510 ? Vector3{0.25f, 0.29f, 0.525f}
                 : model == 509 ? Vector3{0.25f, 0.21f, 0.69f}
                                : Vector3{0.25f, 0.29f, 0.525f};
    } else if (const auto* hand = bone(24)) {
        target = Add(dummy, InverseRotate(chassis, Multiply3x3(*hand, {-0.075f, -0.03f, 0.f})));
    }
    if (s.fixRightHand) {
        if (const auto* hand = bone(24)) {
            const Vector3 delta = Subtract(TransformPoint(chassis, target), hand->position);
            for (int id : {24, 25, 26}) translate(id, delta);
            translate(23, Scale(delta, 0.667f));
            const Vector3 clavicle = Scale(delta, 0.333f);
            translate(22, clavicle);
            if (player) translate(301, clavicle);
        }
    }
    if (s.fixLeftHand) {
        target.x *= -1.f;
        if (const auto* hand = bone(34)) {
            const Vector3 delta = Subtract(TransformPoint(chassis, target), hand->position);
            for (int id : {34, 35, 36}) translate(id, delta);
            translate(33, Scale(delta, 0.75f));
            const Vector3 clavicle = Scale(delta, 0.4f);
            translate(32, clavicle);
            if (player) translate(302, clavicle);
        }
    }
    s.fixLeftHand = s.fixRightHand = false;
}
}
