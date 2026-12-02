#include "PedOutOfCollision.h"

#include "PedPhysicsInternal.h"

#include <bit>
#include <cmath>

// CTaskSimpleCarSetPedOut::PositionPedOutOfCollision (0x6479B0) and CPed::PositionPedOutOfCollision
// (0x5E0820), written from the executable's instructions. The x87 runs at single precision (control
// word 0x7F), so each operation rounds as a float operation does; the order below is the
// instructions' order.
namespace sa {
namespace {

constexpr float kSideGap = std::bit_cast<float>(0x3EB5C28Fu);   // 0x86C300: 0.355
constexpr float kThird = std::bit_cast<float>(0x3EAAAAABu);     // 0x859040
constexpr float kOne = 1.0f;                                    // 0x858624
constexpr float kPushDown = std::bit_cast<float>(0x3D4CCCCDu);  // 0x858C28: 0.05
constexpr float kLift = std::bit_cast<float>(0x3CA3D70Au);      // 0x858B38: 0.02
constexpr float kSphereDrop = std::bit_cast<float>(0x3E4CCCCDu); // 0x858CC4: 0.2
constexpr float kSphereRadius = std::bit_cast<float>(0x3ECCCCCDu); // 0x647C02: 0.4
constexpr std::int32_t kAutomobile = 0, kBoat = 5, kBike = 9;

// fpatan rounded to the float the instructions store (FSTP).
float Heading(const Matrix& m) {
    return static_cast<float>(std::atan2(static_cast<double>(-m.forward.x), static_cast<double>(m.forward.y)));
}

Vector3 Add(const Vector3& a, const Vector3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vector3 Scale(float k, const Vector3& v) { return {k * v.x, k * v.y, k * v.z}; }

}

bool VehicleIsOnItsSide(const Matrix& m) {
    return m.right.z >= std::bit_cast<float>(0x3F4CCCCDu) || m.right.z <= std::bit_cast<float>(0xBF4CCCCDu); // 0x858C98/9C
}

bool CheckPedCollision(PedPhysicsWorld& world, PedPhysicsState& ped) {
    pedphys::Context physics{world, ped};
    return pedphys::CheckCollision(physics);
}

bool PositionPedOutOfCollision(PedPhysicsState& ped, OutOfCollisionVehicle& vehicle, std::int32_t door,
                               bool findClosestNode, OutOfCollisionWorld& world) {
    if ((ped.pedFlags[2] & kPedDonePositionOutOfCollision) != 0) {
        return true; // 0x5E083F
    }
    bool found = false;
    const Matrix& m = vehicle.matrix;
    const Vector3 p = m.position;          // [esp+0x2C]
    const Vector3 q = ped.matrix.position; // [esp+0x44]
    // 0x5E08A5..0x5E08FE: bForceHitReturnFalse on, the ped's move speed cleared and its
    // bUsesCollision off for the tests.
    const std::uint32_t uses = ped.entityFlags & PedEntityFlag::kUsesCollision;
    ped.physicalFlags |= PedPhysicalFlag::kForceHitReturnFalse;
    ped.moveSpeed = {};
    ped.entityFlags &= ~PedEntityFlag::kUsesCollision;
    // CPlaceable::SetPosn, CheckCollision and the line from the vehicle (0x5E0947..0x5E0A60).
    const auto tryAt = [&](const Vector3& at) {
        ped.matrix.position = at;
        return !world.CheckCollision(ped) && world.LineOfSightClear(p, at);
    };
    const Vector3& min = vehicle.boxMin;
    const Vector3& max = vehicle.boxMax;
    if (vehicle.onItsSide && vehicle.vehicleType != kBike) {
        // 0x5E0917: above the vehicle by the box's max.x and 1.
        found = tryAt({p.x, p.y, (p.z + max.x) + kOne});
    } else if (door != 0) {
        found = tryAt(world.PositionToOpenCarDoor(door));
        if (!found && vehicle.vehicleType == kBike && (door == 10 || door == 11)) {
            // 0x5E09F5: a bike's other side.
            found = tryAt(world.PositionToOpenCarDoor(door == 11 ? 9 : 8));
        }
    }
    // 0x5E0A67: the distance of the side from the centre along the vehicle's right.
    const float tilt = max.z > -min.z ? max.z : -min.z;
    float side = std::fabs(m.right.z) * tilt + (min.x - kSideGap);
    if (door == 8 || door == 9) {
        side = max.x + kSideGap;
    }
    if (!found) {
        // 0x5E0AC2: the ped's own place moved onto that side.
        const float along = ((q.z - p.z) * m.right.z + (q.y - p.y) * m.right.y) + (q.x - p.x) * m.right.x;
        const float d = side - along;
        found = tryAt({d * m.right.x + q.x, d * m.right.y + q.y, d * m.right.z + q.z});
    }
    if (!found) {
        // 0x5E0B7B: four places along the side, from the back of the box.
        const float step = (max.y - min.y) * kThird;
        const Vector3 base = Add(Scale(side, m.right), p);
        for (std::int32_t i = 0; i < 4 && !found; ++i) {
            const float f = static_cast<float>(i) * step + min.y;
            found = tryAt(Add(base, Scale(f, m.forward)));
        }
    }
    if (!found) {
        found = tryAt(Add(Scale(min.y - kSideGap, m.forward), p)); // 0x5E0CA2: behind
    }
    if (!found) {
        found = tryAt(Add(Scale(max.y + kSideGap, m.forward), p)); // 0x5E0D5B: in front
    }
    if (!found) {
        // 0x5E0E1C, 0x5E0F0D: the other side, at the back and at the front.
        const Vector3 sideOffset = Scale(side, m.right);
        const Vector3 base{p.x - sideOffset.x, p.y - sideOffset.y, p.z - sideOffset.z};
        found = tryAt(Add(base, Scale(min.y, m.forward)));
        if (!found) {
            found = tryAt(Add(base, Scale(max.y, m.forward)));
        }
    }
    if (!found && vehicle.vehicleType == kAutomobile) {
        // 0x5E100C: on the roof.
        const Vector3 top = Add(Scale(max.z, m.up), p);
        found = tryAt({top.x, top.y, top.z + kOne});
    }
    // 0x5E10D6: the flags back.
    ped.physicalFlags &= ~PedPhysicalFlag::kForceHitReturnFalse;
    ped.entityFlags = (ped.entityFlags & ~PedEntityFlag::kUsesCollision) | uses;
    if (found) {
        ped.moveSpeed = {};
        ped.pedFlags[2] |= kPedDonePositionOutOfCollision;
        ped.turnSpeed = {};
        if (vehicle.vehicleType != kBike || findClosestNode) {
            vehicle.moveSpeed = {0.0f, 0.0f, 0.0f - kPushDown};
            vehicle.turnSpeed = {};
        }
        return true;
    }
    if (!findClosestNode) {
        return false;
    }
    // 0x5E1189: the nearer of the closest ped and car path nodes, else the last place tried.
    Vector3 at = ped.matrix.position;
    Vector3 node{};
    const bool pedNode = world.ClosestPathNode(p, true, node);
    if (pedNode) {
        at = node;
    }
    Vector3 carNode{};
    if (world.ClosestPathNode(p, false, carNode)) {
        const float nx = carNode.x - p.x, ny = carNode.y - p.y;
        const float ax = at.x - p.x, ay = at.y - p.y;
        if (std::sqrt(ay * ay + ax * ax) > std::sqrt(nx * nx + ny * ny)) {
            at = carNode;
        }
    } else if (!pedNode) {
        return false;
    }
    world.FindZCoorForPed(at);
    ped.matrix.position = at;
    SetRotateZOnly(ped.matrix, Heading(m)); // 0x5E1309
    ped.pedFlags[2] |= kPedDonePositionOutOfCollision;
    ped.moveSpeed = {};
    ped.turnSpeed = {};
    vehicle.turnSpeed = {};
    vehicle.moveSpeed = {0.0f, 0.0f, 0.0f + kLift};
    return true;
}

bool CarSetPedOutPositionPedOutOfCollision(PedPhysicsState& ped, OutOfCollisionVehicle& vehicle, std::int32_t door,
                                           OutOfCollisionWorld& world) {
    if (vehicle.vehicleType == kBoat) {
        return false; // 0x647A25: the boat branch is not ported
    }
    // 0x6479D0: the vehicle's heading.
    const float heading = Heading(vehicle.matrix);
    ped.aimingRotation = heading;  // m_fHeadingGoal (+0x55C)
    ped.currentRotation = heading; // m_fCurrentRotation (+0x558)
    SetRotateZOnly(ped.matrix, heading);
    // 0x647BD2: spheres 0.2 below and above the ped, then the line from the vehicle.
    const Vector3 at = ped.matrix.position;
    bool blocked = false;
    const std::int32_t below = world.TestSphereAgainstWorld({at.x, at.y, at.z - kSphereDrop}, kSphereRadius);
    if (below >= 0 && below != vehicle.attachedTo) {
        blocked = true;
    }
    const std::int32_t above = world.TestSphereAgainstWorld({at.x, at.y, at.z + kSphereDrop}, kSphereRadius);
    if (above >= 0 && above != vehicle.attachedTo) {
        blocked = true;
    }
    if (!world.LineOfSightClear(vehicle.matrix.position, ped.matrix.position) || blocked) {
        PositionPedOutOfCollision(ped, vehicle, door, true, world);
    }
    return true;
}

}
