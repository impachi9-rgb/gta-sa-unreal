#pragma once

#include "PedPhysicsInternal.h"

#include <bit>
#include <cmath>

// The offsets and angle arithmetic CTaskSimpleClimb repeats, with the exe's rounding.
namespace sa::jumptask::climbmath {

// ms_fHangingOffsetHorz/Vert (0x8D2F1C, 0x8D2F20), ms_fAtEdgeOffset (0x8D2F24, 0xC18F78),
// ms_fStandUpOffset (0x8D2F28, 0x8D2F2C), ms_fVaultOffset (0x8D2F30, 0xC18F7C). The two
// vertical ones in .bss are never written: zero.
inline constexpr float kHangingHorz = -0.4f, kHangingVert = -1.1f, kAtEdgeHorz = -0.4f, kAtEdgeVert = 0.0f,
    kStandUpHorz = 0.15f, kStandUpVert = 1.0f, kVaultHorz = 0.5f, kVaultVert = 0.0f;

// fsin/fcos of a float angle (binary64 in Unicorn and the C runtime) times a float, rounded once.
inline float SinTimes(float angle, float value) {
    return pedphys::MulPow(std::sin(static_cast<double>(angle)), value);
}
inline float CosTimes(float angle, float value) {
    return pedphys::MulPow(std::cos(static_cast<double>(angle)), value);
}

// CPlaceable::GetHeading with a matrix: fpatan(-forward.x, forward.y), unrounded.
inline double Heading(const Matrix& m) {
    return std::atan2(-static_cast<double>(m.forward.x), static_cast<double>(m.forward.y));
}

// GetHandholdPosAndAngleForEntity: a physical's handhold is kept in its space.
inline void Handhold(CollisionWorld& world, std::int32_t entity, Vector3& pos, float& angle) {
    if (entity >= 0 && world.KindAt(entity) == CollisionWorld::EntityKind::Object) {
        const Matrix& m = world.BuildingAt(entity).matrix;
        pos = TransformPoint(m, pos);
        angle = static_cast<float>(Heading(m) + static_cast<double>(angle));
    }
}

// The point offset from the handhold: horz along the heading's forward, vert up
// (x - sin(a) * horz, cos(a) * horz + y, z + vert).
inline Vector3 Offset(const Vector3& hand, float angle, float horz, float vert) {
    return {hand.x - SinTimes(angle, horz), CosTimes(angle, horz) + hand.y, vert + hand.z};
}

// CPlaceable::SetOrientation(0, 0, angle) (0x439A80) through CMatrix::SetRotate (0x59B120): the
// x and y rotations of zero leave signed zeros in the matrix; the position is kept.
inline void SetOrientationZ(Matrix& m, float angle) {
    const double a = static_cast<double>(angle);
    const float c = static_cast<float>(std::cos(a));
    const float s = static_cast<float>(std::sin(a));
    const float cz0 = c * 0.0f, sz0 = s * 0.0f;
    m.right = {c, s, -0.0f};
    m.forward = {-s, c, 0.0f};
    m.up = {cz0 + sz0, sz0 - cz0, 1.0f};
    m.position = {0.0f + m.position.x, 0.0f + m.position.y, 0.0f + m.position.z};
}

}
