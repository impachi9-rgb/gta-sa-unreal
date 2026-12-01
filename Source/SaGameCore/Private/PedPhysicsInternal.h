#pragma once

#include "PedPhysics.h"

#include <bit>
#include <cmath>

namespace sa {

struct PedPhysicsAccess {
    static std::array<ColLine, 2>& Lines(PedPhysicsWorld& w) { return w.pedLines_; }
    static std::uint16_t& ScanCode(PedPhysicsWorld& w) { return w.scanCode_; }
    static std::vector<std::uint16_t>& ScanCodes(PedPhysicsWorld& w) { return w.scanCodes_; }
    // CPhysical::RemoveFromMovingList (0x542860).
    static void RemoveMoving(PedPhysicsWorld& w, std::int32_t entity);
    static void ClearPedScanCodes(PedPhysicsWorld& w) {
        for (auto& slot : w.peds_) {
            slot.scanCode = 0;
        }
    }
};

namespace pedphys {

// CTimer::ms_fTimeStep and friends live in the world object while a frame runs.
struct Context {
    PedPhysicsWorld& world;
    PedPhysicsState& ped;
    // CPhysical::ProcessCollisionSectorList's [esp+0x14] and [esp+0x1c]: the damage intensities
    // of `this` and of the entity. The function sets them to -1 on entry and hands the same two to
    // every response of its walk, so a response that leaves one unwritten keeps the last entity's.
    float thisIntensity{-1.0f};
    float entityIntensity{-1.0f};
    float& timeStep() { return world.timeStep; }
};

inline bool IsPlayer(const PedPhysicsState& ped) { return ped.pedType == 0 || ped.pedType == 1; }

// CRT pow (0x822130). On SSE2 processors it takes its SSE2 path (0x829B80), which returns a
// binary64 on the x87 stack. The UCRT pow differs from it by one binary64 ulp in about 0.1% of
// calls, which changes a float result only when the value sits within that ulp of a float
// rounding boundary.
inline double PowDouble(float base, float exponent) {
    return std::pow(static_cast<double>(base), static_cast<double>(exponent));
}

// pow stored to a float first (fstp dword), as callers that pass it on as a float do.
inline float Pow(float base, float exponent) {
    return static_cast<float>(PowDouble(base, exponent));
}

inline double Round24(double x);

// fmul of the binary64 pow result by a float at x87 precision control 24: the exact product
// rounded once to a 24-bit mantissa (round-to-odd in binary64 keeps that rounding exact), with
// the stack's exponent range; the store to float rounds a subnormal result a second time, as
// fstp does (an abandoned bike's speed decaying to nothing, bug 128).
inline float MulPow(double factor, float value) {
    const double v = static_cast<double>(value);
    double product = factor * v;
    const double error = std::fma(factor, v, -product);
    if (error != 0.0) {
        auto bits = std::bit_cast<std::uint64_t>(product);
        if ((bits & 1u) == 0) {
            product = std::nextafter(product, error > 0.0 ? HUGE_VAL : -HUGE_VAL);
        }
    }
    return static_cast<float>(Round24(product));
}

// CrossProduct (0x59C730) with its operand order.
inline Vector3 CrossProduct(const Vector3& a, const Vector3& b) {
    return {b.z * a.y - a.z * b.y, a.z * b.x - b.z * a.x, a.x * b.y - b.x * a.y};
}

// An x87 result at precision control 24: the mantissa rounds to 24 bits but the exponent
// keeps the extended range, so squares of tiny speeds do not underflow on the stack.
inline double Round24(double x) {
    if (x == 0.0 || !std::isfinite(x)) {
        return x;
    }
    int exponent = 0;
    const double mantissa = std::frexp(x, &exponent);
    return std::ldexp(static_cast<double>(static_cast<float>(mantissa)), exponent);
}

// sqrt((a*a + b*b) + c*c) kept on the x87 stack, then stored as a float.
inline float StackLength(float a, float b, float c) {
    const double da = a, db = b, dc = c;
    const double sum = Round24(Round24(Round24(da * da) + Round24(db * db)) + Round24(dc * dc));
    return static_cast<float>(Round24(std::sqrt(sum)));
}

// sqrt of three squares in the operand order the exe uses: (x*x + y*y) + z*z.
inline float Magnitude(const Vector3& v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

// CWorld::AdvanceCurrentScanCode (0x4072E0) and ClearScanCodes on wrap.
void AdvanceScanCode(PedPhysicsWorld& world);
bool ScanCodeCurrent(PedPhysicsWorld& world, std::int32_t building);
void SetScanCode(PedPhysicsWorld& world, std::int32_t building);

// CEntity::GetBoundCentre (0x534250) / GetIsTouching (0x5344B0) for a building.
Vector3 BuildingBoundCentre(CollisionWorld& world, std::int32_t building);
bool BuildingIsTouching(CollisionWorld& world, std::int32_t building, const Vector3& centre, float radius);

// The ped's CPhysical::GetBoundRect (0x5449B0): left, max y, right, min y.
struct BoundRect {
    float left, top, right, bottom;
};
BoundRect PedBoundRect(PedPhysicsWorld& world, const PedPhysicsState& ped);
std::int32_t Sector(float coordinate);

// CPhysical helpers.
void ApplyMoveSpeed(Context& c);                       // 0x542DD0
void ApplyTurnSpeed(Context& c);                       // 0x542E20
void ApplySpeed(Context& c);                           // 0x547B80 without the disable-Z table
void AddCollisionRecord(Context& c, std::int32_t building); // 0x543490
void SetDamagedPieceRecord(Context& c, float intensity, std::int32_t building, const ColPoint& point,
                           float distanceMult);        // 0x5428C0
bool ApplyCollisionAlt(Context& c, const ColPoint& point, float& intensity, Vector3& outMove,
                       Vector3& outTurn);              // 0x544D50, building case
bool ApplyFriction(Context& c, float friction, const ColPoint& point); // 0x5454C0

// The entity kinds the sector lists hold (CEntity::m_nType: 1 building, 2 vehicle, 3 ped,
// 4 object). A ped of the ped lists is named by its negative id (IsPedPhysicsPed).
inline bool IsPed(std::int32_t entity) {
    return IsPedPhysicsPed(entity);
}
inline bool IsObject(PedPhysicsWorld& world, std::int32_t entity) {
    return entity >= 0 && world.World().KindAt(entity) == CollisionWorld::EntityKind::Object;
}
inline bool IsVehicle(PedPhysicsWorld& world, std::int32_t entity) {
    return entity >= 0 && world.World().KindAt(entity) == CollisionWorld::EntityKind::Vehicle;
}
// A CPhysical (CEntity::IsPhysical: a vehicle, a ped or an object).
inline bool IsPhysical(PedPhysicsWorld& world, std::int32_t entity) {
    return IsPed(entity) || IsObject(world, entity) || IsVehicle(world, entity);
}
// The matrix, collision model and bUsesCollision of any entity of the lists. Every ped has
// CTempColModels::ms_colModelPed1, the one model the ped being stepped edits.
inline const Matrix& EntityMatrix(PedPhysicsWorld& world, std::int32_t entity) {
    return IsPed(entity) ? world.PedAt(entity)->matrix : world.World().BuildingAt(entity).matrix;
}
inline ColModel& EntityModel(PedPhysicsWorld& world, std::int32_t entity) {
    return IsPed(entity) ? world.PedColModel() : world.World().Model(world.World().BuildingAt(entity).model);
}
inline bool EntityUsesCollision(PedPhysicsWorld& world, std::int32_t entity) {
    return IsPed(entity) ? (world.PedAt(entity)->entityFlags & PedEntityFlag::kUsesCollision) != 0
                         : world.World().BuildingAt(entity).usesCollision;
}
// CEntity::GetIsTouching (0x5344B0) for any entity of the lists.
bool EntityIsTouching(PedPhysicsWorld& world, std::int32_t entity, const Vector3& centre, float radius);
// The CPhysical move speed and m_nPhysicalFlags of a vehicle or object entity.
inline const Vector3& PhysicalMoveSpeed(PedPhysicsWorld& world, std::int32_t entity) {
    return IsVehicle(world, entity) ? world.Vehicle(entity).moveSpeed : world.Object(entity).moveSpeed;
}
inline std::uint32_t PhysicalFlags(PedPhysicsWorld& world, std::int32_t entity) {
    return IsVehicle(world, entity) ? world.Vehicle(entity).physicalFlags : world.Object(entity).physicalFlags;
}

// The four answers of CPed::SpecialEntityPreCollisionStuff (0x5E3C30), named as in
// gta-reversed: skip the entity, skip only the response, treat it as unable to move (the
// building response) and use the soft response.
struct PreCollision {
    bool collisionDisabled{};
    bool collisionIgnored{};
    bool unableToMove{};
    bool stuck{};
};
PreCollision SpecialEntityPreCollisionStuff(Context& c, std::int32_t object, bool doingShift);

// CPhysical::GetSpeed (0x542CE0) of an object at a point relative to its position.
Vector3 ObjectSpeed(const PedPhysicsObject& object, const Matrix& matrix, const Vector3& offset);

// The response to an object, vehicle or ped that can move (ProcessCollisionSectorList 0x54BD19..0x54C944):
// CPhysical::ApplyCollision with two bodies (0x548680) and the friction between them
// (0x545980). Returns true when the sector list returns true.
bool TwoBodyResponse(Context& c, std::int32_t object, const PreCollision& pre, bool& result);

// The building-side checks of ProcessCollisionSectorList (0x54BC0F) and
// ProcessShiftSectorList (0x546844).
bool BuildingCollisionDisabled(const PedPhysicsState& ped);

int ProcessEntityCollision(Context& c, std::int32_t entity, std::array<ColPoint, 32>& points); // 0x5E2530
// The landing damage events of ProcessEntityCollision (0x5E2D06..0x5E3094), PedFallDamage.cpp.
// physicalSpeed is the move speed of a vehicle or object landed on (null for a building).
void LandingDamage(Context& c, std::int32_t entity, const Vector3* physicalSpeed, std::uint8_t surface);
// CPed::ProcessBuoyancy (0x5E1FA0), PedBuoyancy.cpp.
void ProcessBuoyancy(Context& c, const PedPhysicsFrameInput& input);
// CPed::GetLocalDirection (0x5DEF60): the quadrant of a vector relative to the ped's heading.
std::uint8_t GetLocalDirection(float x, float y, float currentRotation);
bool ProcessCollisionSectorList(Context& c, std::int32_t sectorX, std::int32_t sectorY);        // 0x54BA60
bool CheckCollision(Context& c);                                                              // 0x54D920
bool ProcessShiftSectorList(Context& c, std::int32_t sectorX, std::int32_t sectorY);          // 0x546670

}
}
