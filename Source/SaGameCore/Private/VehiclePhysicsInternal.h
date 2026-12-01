#pragma once

#include "PedPhysicsInternal.h"

#include <array>
#include "VehiclePhysics.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace sa {
struct VehiclePhysicsAccess {
    static std::uint16_t& ScanCode(VehiclePhysicsWorld& w) { return w.scanCode_; }
    static std::vector<std::uint16_t>& ScanCodes(VehiclePhysicsWorld& w) { return w.scanCodes_; }
    static std::uint16_t& PedScanCode(VehiclePhysicsWorld& w, std::int32_t ped) {
        const auto slot = static_cast<std::size_t>(PedPhysicsPedSlot(ped));
        if (slot >= w.pedScanCodes_.size()) {
            w.pedScanCodes_.resize(slot + 1, 0);
        }
        return w.pedScanCodes_[slot];
    }
    static void ClearPedScanCodes(VehiclePhysicsWorld& w) {
        std::fill(w.pedScanCodes_.begin(), w.pedScanCodes_.end(), std::uint16_t{0});
    }
};
}

// Shared pieces of the automobile port (VehiclePhysics*.cpp). The arithmetic helpers of the
// walking-ped port (PowDouble, MulPow, CrossProduct, Round24) are reused from
// PedPhysicsInternal.h; the ped's CPhysical routines are specialised for peds (no turn
// force, no centre of mass), so the general forms live here.
namespace sa::vehphys {

using pedphys::CrossProduct;
using pedphys::MulPow;
using pedphys::PowDouble;

constexpr std::uint8_t kStatusPlayer = 0;
constexpr std::uint8_t kStatusSimple = 2;
constexpr std::uint8_t kStatusPhysics = 3;
constexpr std::uint8_t kSurfaceWheelBase = 0x3C;
constexpr std::uint8_t kSurfaceTarmac = 1;
constexpr std::uint8_t kSurfaceRailTrack = 0xB2;

struct Context {
    VehiclePhysicsWorld& world;
    VehiclePhysicsState& car;
    // CPhysical::ProcessCollisionSectorList's [esp+0x14] and [esp+0x1c] for the two-body responses
    // of its walk (set to -1 on entry, kept from one entity to the next).
    float thisIntensity{-1.0f};
    bool objectTouched{};  // TwoBody found collision points with the object (0x54BD3C)
    float entityIntensity{-1.0f};
    float ts() const { return world.timeStep; }
    // Not in the exe: this step as a share of a 30 FPS frame (docs/notes/sim-rate.ru.md).
    const StepRate& rate() const { return world.stepRate; }
};

inline Vector3 Add(const Vector3& a, const Vector3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vector3 Sub(const Vector3& a, const Vector3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vector3 Scale(const Vector3& v, float s) { return {v.x * s, v.y * s, v.z * s}; }
inline Vector3 Neg(const Vector3& v) { return {-v.x, -v.y, -v.z}; }

// (a.z*b.z + a.y*b.y) + a.x*b.x: DotProduct (0x40FDB0) and most inlined dot products.
inline float DotZYX(const Vector3& a, const Vector3& b) { return a.z * b.z + a.y * b.y + a.x * b.x; }
// (a.y*b.y + a.z*b.z) + a.x*b.x: the other inlined order.
inline float DotYZX(const Vector3& a, const Vector3& b) { return a.y * b.y + a.z * b.z + a.x * b.x; }
// (x*x + y*y) + z*z.
inline float SquaredXYZ(const Vector3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }

// CVector::Normalise (0x59C910): a zero vector becomes (1, y, z).
inline void Normalise(Vector3& v) {
    const float squared = SquaredXYZ(v);
    if (!(squared > 0.0f)) {
        v.x = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    v = {inverse * v.x, inverse * v.y, inverse * v.z};
}

// CVector * (1 / f) (0x4119D0): the reciprocal is rounded first.
inline Vector3 DivideByReciprocal(const Vector3& v, float f) {
    const float inverse = 1.0f / f;
    return {inverse * v.x, inverse * v.y, inverse * v.z};
}

// The centre of mass in world axes (Multiply3x3), zero for infinite mass.
inline Vector3 WorldCentreOfMass(const VehiclePhysicsState& car) {
    if ((car.physicalFlags & VehiclePhysicalFlag::kInfiniteMass) != 0) {
        return {};
    }
    return Multiply3x3(car.matrix, car.centreOfMass);
}

// 1 / (|cross(r, dir)|^2 / turnMass + 1 / mass): CPhysical's effective mass along dir at r.
inline float EffectiveMass(const VehiclePhysicsState& car, const Vector3& r, const Vector3& dir) {
    const Vector3 c = CrossProduct(r, dir);
    return 1.0f / (SquaredXYZ(c) / car.turnMass + 1.0f / car.mass);
}

// CWorld::AdvanceCurrentScanCode (0x4072E0, ClearScanCodes on wrap) and the scan code tests
// of the sector walks, for the world's buildings.
inline void AdvanceScanCode(VehiclePhysicsWorld& world) {
    auto& code = VehiclePhysicsAccess::ScanCode(world);
    if (code >= 0xFFFF) {
        auto& codes = VehiclePhysicsAccess::ScanCodes(world);
        std::fill(codes.begin(), codes.end(), std::uint16_t{0});
        VehiclePhysicsAccess::ClearPedScanCodes(world);
        code = 1;
    } else {
        ++code;
    }
}
inline bool ScanCodeCurrent(VehiclePhysicsWorld& world, std::int32_t building) {
    const auto& codes = VehiclePhysicsAccess::ScanCodes(world);
    const auto index = static_cast<std::size_t>(building);
    return index < codes.size() && codes[index] == VehiclePhysicsAccess::ScanCode(world);
}
inline void SetScanCode(VehiclePhysicsWorld& world, std::int32_t building) {
    auto& codes = VehiclePhysicsAccess::ScanCodes(world);
    const auto index = static_cast<std::size_t>(building);
    if (index >= codes.size()) {
        codes.resize(index + 1, 0);
    }
    codes[index] = VehiclePhysicsAccess::ScanCode(world);
}

// CPhysical helpers (VehiclePhysicsCollision.cpp).
void ApplyMoveForce(VehiclePhysicsState& car, const Vector3& force);                 // 0x5429F0
void ApplyTurnForce(VehiclePhysicsState& car, Vector3 force, Vector3 point);         // 0x542A50
void ApplyForce(VehiclePhysicsState& car, Vector3 force, Vector3 point, bool turn);  // 0x542B50
void ApplyFrictionForce(VehiclePhysicsState& car, Vector3 force, Vector3 point);     // 0x543220
Vector3 GetSpeed(const VehiclePhysicsState& car, const Vector3& point);               // 0x542CE0
void FlyingResistance(VehiclePhysicsState& v, const FlyingHandling& h, float ts, float exponent);
void PlaneProcessControlInputs(Context& c, const VehicleFrameInput& input);
void PlaneProcessFlyingCarStuff(Context& c, const VehicleFrameInput& input);
void PlanePreRender(Context& c);
void HeliProcessControlInputs(Context& c, const VehicleFrameInput& input);
void HeliProcessFlyingCarStuff(Context& c, const VehicleFrameInput& input);
void HeliPreRender(Context& c);
void PhysicalProcessControl(Context& c, bool extraAirResistance);                     // 0x5485E0
// CAutomobile::ProcessBuoyancy (0x6A8C00) with cBuoyancy's vehicle branch (VehicleBuoyancy.cpp).
void AutomobileProcessBuoyancy(Context& c, const VehicleFrameInput& input);
// CBoat::ProcessControl (0x6F1770), the physics part (BoatPhysics.cpp).
void BoatProcessControl(Context& c, const VehicleFrameInput& input);
// CPhysical::ProcessEntityCollision (0x546D00): a boat's collision with an entity.
int PhysicalProcessEntityCollision(Context& c, std::int32_t entity, std::array<ColPoint, 32>& points);
void ApplyMoveSpeed(Context& c);                                                      // 0x542DD0
void ApplyTurnSpeed(Context& c);                                                      // 0x542E20
void ApplySpeed(Context& c);                                                          // 0x547B80
void SkipPhysics(VehiclePhysicsState& car);                                           // 0x5433B0
bool CheckCollision(Context& c);                                                      // 0x54D920
void AddCollisionRecord(Context& c, std::int32_t entity);                            // 0x543490

// The id a vehicle has in the collision records of objects (CollisionWorld entities are >= 0,
// a ped is its PedPhysicsState::worldId).
constexpr std::int32_t kVehiclePhysicsVehicle = -3;

// CAutomobile::ProcessEntityCollision (0x6ACE70) against a building or object entity.
int ProcessEntityCollision(Context& c, std::int32_t entity, std::array<ColPoint, 32>& points);
// The one-body response of ProcessCollisionSectorList (0x54C94B) to a building or an object
// that cannot move; maxIntensity is the largest accepted intensity.
bool OneBodyResponse(Context& c, std::int32_t entity, bool stuck, bool& result, float& maxIntensity);
bool OneBodyPoints(Context& c, int count, std::int32_t entity, bool stuck, bool& result, float& maxIntensity);
// The object list of ProcessCollisionSectorList (0x54BA60, +8) for the car
// (VehiclePhysicsObjects.cpp): 1 to stop the walk with true, 0 to go on.
int VisitObject(Context& c, std::int32_t entity, const Vector3& centre, float radius, bool& result);
// The object part of ProcessShiftSectorList (0x546670) for the car: adds the object's
// contacts to the shift.
void ShiftObject(Context& c, std::int32_t entity, const Vector3& centre, float radius, Vector3& shift,
                 float& maxDepth, std::uint32_t& accepted);

// A ped of the ped lists (VehiclePhysicsPeds.cpp): the ped list of ProcessCollisionSectorList
// (+4; 1 to stop the walk with true, 0 to go on) and of ProcessShiftSectorList for the car.
int VisitPed(Context& c, PedPhysicsState& ped, const Vector3& centre, float radius, bool& result);
void ShiftPed(Context& c, PedPhysicsState& ped, const Vector3& centre, float radius, Vector3& shift,
              float& maxDepth, std::uint32_t& accepted);

// Another vehicle of the vehicle lists (VehiclePhysicsVehicles.cpp): the vehicle list of
// ProcessCollisionSectorList (+0; 1 to stop the walk with true, 0 to go on) and of
// ProcessShiftSectorList for the car. OtherVehicle is the state of a vehicle entity, null when
// the entity is no vehicle or the world knows no vehicles.
VehiclePhysicsState* OtherVehicle(VehiclePhysicsWorld& world, std::int32_t entity);
int VisitVehicle(Context& c, std::int32_t entity, const Vector3& centre, float radius, bool& result);
void ShiftVehicle(Context& c, std::int32_t entity, const Vector3& centre, float radius, Vector3& shift,
                  float& maxDepth, std::uint32_t& accepted);

// x87 arithmetic at precision control 24 (VehiclePhysicsControl.cpp): one rounding to 24 bits
// with the extended exponent, and a binary64 numerator divided once to float.
float DivRound24(double numerator, float denominator);
double Add24(double a, double b);
double Mul24(double a, double b);
// CPhysical::ProcessControl (0x5485E0) for a vehicle that is not attached.
void PhysicalProcessControl(Context& c, bool extraAirResistance);
// CPhysical::ApplySpringCollisionAlt (0x543D60) and ApplySpringDampening (0x543E90)
// (VehiclePhysicsWheels.cpp).
void ApplySpringCollisionAlt(Context& c, float forceLevel, const Vector3& direction, const Vector3& point,
                             float springLength, float bias, Vector3& normal, float& dampingLimit);
void ApplySpringDampening(Context& c, float damping, float springLimit, const Vector3& direction,
                          const Vector3& point, const Vector3& contactSpeed);
// CVehicle::ProcessWheelRotation (0x6D1230) and the fsin / fcos of a stored angle.
float ProcessWheelRotation(std::uint32_t state, const Vector3& fwd, const Vector3& speed, float radius);
void Steer(float angle, float& sine, float& cosine);

// CAutomobile::ProcessControlCollisionCheck (0x6A29C0).
void ProcessControlCollisionCheck(Context& c, bool applySpeed);

// Wheels and suspension (VehiclePhysicsWheels.cpp).
void ProcessSuspension(Context& c);                                                   // 0x6AFB10
void ProcessCarWheelPair(Context& c, int left, int right, float steer, Vector3* contactSpeeds,
                         Vector3* contactPoints, float traction, float acceleration, float brake,
                         bool front);                                                 // 0x6A4EC0
float CalculateDriveAcceleration(VehiclePhysicsState& car, float timeStep, const float& gas, std::uint8_t& gear,
                                 float& velocity, float* inertia1, float* inertia2, std::uint8_t driveWheels,
                                 std::uint8_t cheat, const StepRate& rate = {});      // 0x6D05E0
void DoBurstAndSoftGroundRatios(Context& c);                                          // 0x6A47F0

// Bikes (BikePhysicsWheels.cpp, BikePhysicsControl.cpp).
constexpr std::int32_t kVehicleTypeBike = 9;
constexpr std::int32_t kVehicleTypeBmx = 10;
inline bool IsBike(const VehiclePhysicsState& v) { return v.kind == VehicleKind::Bike || v.kind == VehicleKind::Bmx; }
// CVector * CMatrix (0x59C810): the vector in the matrix's axes.
inline Vector3 VectorTimesMatrix(const Vector3& v, const Matrix& m) {
    return {(m.right.y * v.y + m.right.z * v.z) + v.x * m.right.x,
            (m.forward.y * v.y + m.forward.x * v.x) + m.forward.z * v.z,
            (m.up.y * v.y + m.up.x * v.x) + m.up.z * v.z};
}
// CPhysical::ApplySpringCollision (0x543C90).
void ApplySpringCollision(Context& c, float forceLevel, const Vector3& direction, const Vector3& point,
                          float springLength, float bias, float& dampingLimit);
// CVehicle::ProcessBikeWheel (0x6D73B0).
void ProcessBikeWheel(Context& c, const Vector3& wheelFwd, const Vector3& wheelRight, const Vector3& contactSpeed,
                      const Vector3& contactPoint, std::int32_t wheelsOnGround, float thrust, float brake,
                      float adhesion, float destabTraction, std::int32_t wheelId, float& wheelSpeed,
                      std::uint32_t& state, std::int32_t special, std::uint16_t wheelStatus);
// CBike::ProcessEntityCollision (0x6BDEA0) against a building or object entity.
int BikeProcessEntityCollision(Context& c, std::int32_t entity, std::array<ColPoint, 32>& points);
// The same against another vehicle; wheels: the lines that came to rest on it.
int BikeProcessVehicleCollision(Context& c, VehiclePhysicsState& other, std::array<ColPoint, 32>& points,
                                int& wheels);
void BikeDoSoftGroundResistance(Context& c, std::uint32_t& extraFlags);  // 0x6B6D40
void BikeDoBurstAndSoftGroundRatios(Context& c);                          // 0x6B6950
void BikeProcessControl(Context& c, const VehicleFrameInput& input);      // 0x6B9250 (CBmx: 0x6BFA30)
void BikePreRender(Context& c);                                           // 0x6BD090, physics part

}
