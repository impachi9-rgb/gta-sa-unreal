#include "ObjectPhysicsInternal.h"
#include "ObjectDamage.h"

#include <algorithm>
#include <bit>
#include <cmath>

// A CObject's own physics and the CWorld::Process step over the moving list, from the
// gta_sa.exe 1.0 US disassembly: CObject::ProcessControl (0x5A2130), CPhysical::ProcessControl
// (0x5485E0), ProcessCollision (0x54DFB0), CheckCollision (0x54D920),
// ProcessCollisionSectorList (0x54BA60), ProcessEntityCollision (0x546D00),
// CObject::SpecialEntityPreCollisionStuff (0x59FEE0) and SpecialEntityCalcCollisionSteps
// (0x5A02E0), ProcessShift (0x54DB10) / ProcessShiftSectorList (0x546670) and CWorld::Process
// (0x5684A0). The world holds buildings, objects and the peds of the ped lists; no vehicles.
namespace sa {

using namespace objphys;

namespace {

constexpr float kMinStep = std::bit_cast<float>(0x3727C5ACu); // 1e-5
constexpr float kPi = std::bit_cast<float>(0x40490FDBu);
constexpr float kTwoPi = std::bit_cast<float>(0x40C90FDBu);
constexpr std::uint8_t kStatusSimple = 2;
constexpr std::uint8_t kWeaponUnidentified = 0x37;
constexpr std::uint8_t kSurfaceWheelBase = 0x3C;

bool InRange(std::uint8_t piece) {
    return piece >= 13 && piece <= 16;
}

void SetSafe(std::uint32_t& flags) {
    flags = (flags & ~PedEntityFlag::kIsStuck) | PedEntityFlag::kIsInSafePosition;
}

bool IsStatic(const PedPhysicsObject& o) {
    return (o.entityFlags & (PedEntityFlag::kIsStatic | PedEntityFlag::kIsStaticWaitingForCollision)) != 0;
}

float MovedDistance(const Vector3& now, const Vector3& before) {
    const double dx = X(double{now.x} - before.x), dy = X(double{now.y} - before.y), dz = X(double{now.z} - before.z);
    return static_cast<float>(X(std::sqrt(X(X(X(dx * dx) + X(dy * dy)) + X(dz * dz)))));
}

// The entity of a sector list as the object's collision sees it.
struct Other {
    std::int32_t id{-1};
    bool building{};
    bool ped{};
};

}

// ---------------------------------------------------------------- moving list and the ped

void PedPhysicsAccess::RemoveMoving(PedPhysicsWorld& w, std::int32_t e) {
    auto& list = w.moving_;
    list.erase(std::remove(list.begin(), list.end(), e), list.end());
    if (e >= 0) {
        w.Object(e).inMovingList = false;
    }
}

void PedPhysicsWorld::AddToMovingList(std::int32_t entity) {
    PedPhysicsObject& o = Object(entity);
    if (o.inMovingList || (o.entityFlags & PedEntityFlag::kIsStaticWaitingForCollision) != 0) {
        return;
    }
    moving_.insert(moving_.begin(), entity);
    o.inMovingList = true;
}

void PedPhysicsWorld::RemoveFromMovingList(std::int32_t entity) {
    PedPhysicsAccess::RemoveMoving(*this, entity);
}

std::vector<std::int32_t> PedPhysicsWorld::MovingList() const {
    return moving_;
}

const Matrix& PedPhysicsWorld::ObjectMatrix(std::int32_t entity) const {
    return world_.BuildingAt(entity).matrix;
}

// ---------------------------------------------------------------- The peds of the world

PedPhysicsState* PedPhysicsWorld::PedAt(std::int32_t entity) {
    if (!IsPedPhysicsPed(entity)) {
        return nullptr;
    }
    const auto slot = static_cast<std::size_t>(PedPhysicsPedSlot(entity));
    return slot < peds_.size() ? peds_[slot].state : nullptr;
}

bool PedPhysicsWorld::PedInWorld(const PedPhysicsState& ped) const {
    if (!IsPedPhysicsPed(ped.worldId)) {
        return false;
    }
    const auto slot = static_cast<std::size_t>(PedPhysicsPedSlot(ped.worldId));
    return slot < peds_.size() && peds_[slot].state == &ped;
}

std::uint16_t& PedPhysicsWorld::PedScanCode(std::int32_t entity) {
    return peds_[static_cast<std::size_t>(PedPhysicsPedSlot(entity))].scanCode;
}

std::vector<PedPhysicsState*> PedPhysicsWorld::Peds() {
    std::vector<PedPhysicsState*> result;
    for (const PedSlot& slot : peds_) {
        if (slot.state) {
            result.push_back(slot.state);
        }
    }
    return result;
}

const std::vector<std::int32_t>& PedPhysicsWorld::RepeatSectorPeds(std::int32_t x, std::int32_t y) const {
    return pedSectors_[static_cast<std::size_t>((y & 15) * 16 + (x & 15))];
}

void PedPhysicsWorld::UnlinkPed(std::int32_t entity) {
    for (auto& list : pedSectors_) {
        list.erase(std::remove(list.begin(), list.end(), entity), list.end());
    }
}

void PedPhysicsWorld::PedRemoveAndAdd(const PedPhysicsState& ped) {
    // CPhysical::RemoveAndAdd (0x542560) for a ped: the entry nodes are reused list by list, but
    // every CRepeatSector ped list of the new CPhysical::GetBoundRect ends up with the ped at
    // its head and every other list loses it.
    if (!PedInWorld(ped)) {
        return;
    }
    UnlinkPed(ped.worldId);
    const auto rect = pedphys::PedBoundRect(*this, ped);
    for (std::int32_t y = CollisionWorld::SectorY(rect.bottom); y <= CollisionWorld::SectorY(rect.top); ++y) {
        for (std::int32_t x = CollisionWorld::SectorX(rect.left); x <= CollisionWorld::SectorX(rect.right); ++x) {
            pedSectors_[static_cast<std::size_t>((y & 15) * 16 + (x & 15))].push_back(ped.worldId);
        }
    }
}

void PedPhysicsWorld::RegisterPed(PedPhysicsState& ped, std::int32_t slot) {
    if (static_cast<std::size_t>(slot) >= peds_.size()) {
        peds_.resize(static_cast<std::size_t>(slot) + 1);
    }
    peds_[static_cast<std::size_t>(slot)] = {&ped, 0};
    ped.worldId = PedPhysicsPedId(slot);
}

void PedPhysicsWorld::PlacePed(PedPhysicsState& ped) {
    if (!PedInWorld(ped)) {
        if (peds_[0].state) {
            UnlinkPed(kPedPhysicsPed);
        }
        RegisterPed(ped, 0);
    }
    PedRemoveAndAdd(ped);
    if (ped.worldId == kPedPhysicsPed &&
        std::find(moving_.begin(), moving_.end(), kPedPhysicsPed) == moving_.end()) {
        moving_.push_back(kPedPhysicsPed);
    }
}

std::int32_t PedPhysicsWorld::AddPed(PedPhysicsState& ped) {
    if (!PedInWorld(ped)) {
        std::int32_t slot = 1;
        while (static_cast<std::size_t>(slot) < peds_.size() && peds_[static_cast<std::size_t>(slot)].state) {
            ++slot;
        }
        RegisterPed(ped, slot);
    }
    PedRemoveAndAdd(ped);
    return ped.worldId;
}

void PedPhysicsWorld::RemovePed(PedPhysicsState& ped) {
    if (!PedInWorld(ped)) {
        return;
    }
    const std::int32_t id = ped.worldId;
    UnlinkPed(id);
    peds_[static_cast<std::size_t>(PedPhysicsPedSlot(id))].state = nullptr;
    if (id == kPedPhysicsPed) {
        moving_.erase(std::remove(moving_.begin(), moving_.end(), kPedPhysicsPed), moving_.end());
    }
    // CEntity::CleanUpOldReference / the checks of a deleted entity's pointers: nothing keeps
    // naming a ped that left the world (its slot may be taken by another ped).
    const auto forget = [id](std::int32_t& reference) {
        if (reference == id) {
            reference = -1;
        }
    };
    const auto forgetRecord = [&](auto& state) {
        for (auto& e : state.collidedEntities) {
            forget(e);
        }
        forget(state.damageEntity);
        forget(state.entityIgnoredCollision);
    };
    for (const PedSlot& slot : peds_) {
        if (slot.state) {
            forgetRecord(*slot.state);
            forget(slot.state->contactEntity);
            forget(slot.state->standingOnEntity);
            forget(slot.state->lastDamageEntity);
        }
    }
    for (std::size_t i = 0; i < objects_.size(); ++i) {
        if (hasObject_[i]) {
            forgetRecord(objects_[i]);
        }
    }
    for (auto& vehicle : vehicles_) {
        forgetRecord(vehicle);
    }
    ped.worldId = kPedPhysicsPed;
}

void PedPhysicsWorld::RemovePed() {
    pedRemoved_ = true;
    if (peds_[0].state) {
        RemovePed(*peds_[0].state);
    }
}

void PedPhysicsWorld::ReturnPed(PedPhysicsState& ped) {
    pedRemoved_ = false;
    PlacePed(ped);
}

// ---------------------------------------------------------------- CObject::ProcessControl

namespace {

// CPhysical::ApplyFriction() (0x5483D0) for an object.
void ObjectApplyFrictionSpeeds(PedPhysicsWorld& world, std::int32_t entity) {
    Body b = ObjectBody(world, entity);
    PedPhysicsObject& o = *b.object;
    if (b.Has(PedPhysicalFlag::kDisableZ)) {
        // A pool ball rolls on the table: friction at its lowest point and a spin decay.
        const ColModel& col = world.World().Model(world.World().BuildingAt(entity).model);
        const float r = col.sphereRadius;
        const float zero = 0.0f * r;
        ColPoint point{};
        point.point = {b.m->position.x - zero, b.m->position.y - zero, b.m->position.z - r};
        point.normal = {0.0f, 0.0f, 1.0f};
        ApplyFriction(world, b, world.timeStep * 0.001f, point);
        o.turnSpeed.z = pedphys::MulPow(pedphys::PowDouble(0.98f, world.timeStep), o.turnSpeed.z);
    }
    o.moveSpeed = {o.frictionMoveSpeed.x + o.moveSpeed.x, o.frictionMoveSpeed.y + o.moveSpeed.y,
                   o.frictionMoveSpeed.z + o.moveSpeed.z};
    o.turnSpeed = {o.frictionTurnSpeed.x + o.turnSpeed.x, o.frictionTurnSpeed.y + o.turnSpeed.y,
                   o.frictionTurnSpeed.z + o.turnSpeed.z};
    o.frictionMoveSpeed = {};
    o.frictionTurnSpeed = {};
}

// CPhysical::ApplyGravity (0x542FE0).
void ObjectApplyGravity(PedPhysicsWorld& world, std::int32_t entity) {
    Body b = ObjectBody(world, entity);
    if (!b.Has(PedPhysicalFlag::kApplyGravity) || b.Has(PedPhysicalFlag::kDisableMoveForce)) {
        return;
    }
    if (b.Has(PedPhysicalFlag::kInfiniteMass)) {
        // A hanging object swings about its centre of mass.
        const float fz = (world.timeStep * *b.mass) * std::bit_cast<float>(0xBC03126Fu);  // -0.008
        ApplyForce(b, {0.0f, 0.0f, fz}, CentreOfMassWorld(b), true);
        return;
    }
    if ((*b.entityFlags & PedEntityFlag::kUsesCollision) != 0) {
        b.move->z = b.move->z - world.timeStep * 0.008f;
    }
}

// CPhysical::ApplyAirResistance (0x544C40) for an object.
void ObjectApplyAirResistance(PedPhysicsWorld& world, PedPhysicsObject& o) {
    using pedphys::MulPow;
    using pedphys::PowDouble;
    if (o.airResistance > 0.1f) {
        const double factor = PowDouble(o.airResistance, world.timeStep);
        o.moveSpeed = {MulPow(factor, o.moveSpeed.x), MulPow(factor, o.moveSpeed.y), MulPow(factor, o.moveSpeed.z)};
        o.turnSpeed = {MulPow(factor, o.turnSpeed.x), MulPow(factor, o.turnSpeed.y), MulPow(factor, o.turnSpeed.z)};
        return;
    }
    const Vector3& v = o.moveSpeed;
    const double length = X(std::sqrt(X(X(X(double{v.x} * v.x) + X(double{v.y} * v.y)) + X(double{v.z} * v.z))));
    const float drag = static_cast<float>(X(length * o.airResistance));
    const double factor = PowDouble(static_cast<float>(X(1.0 - drag)), world.timeStep);
    o.moveSpeed = {MulPow(factor, o.moveSpeed.x), MulPow(factor, o.moveSpeed.y), MulPow(factor, o.moveSpeed.z)};
    o.turnSpeed = {o.turnSpeed.x * 0.99f, o.turnSpeed.y * 0.99f, o.turnSpeed.z * 0.99f};
}

// CPhysical::ProcessControl (0x5485E0) for an object that is not attached.
void PhysicalProcessControl(PedPhysicsWorld& world, std::int32_t entity) {
    PedPhysicsObject& o = world.Object(entity);
    o.physicalFlags &= ~PedPhysicalFlag::kSubmergedInWater;
    o.entityFlags &= 0xFFFFEF97u;  // has contacted, safe, postponed, hit wall
    if (o.status == kStatusSimple) {
        return;
    }
    o.physicalFlags &= 0xBFFFFDFFu;  // door hit end stop, on solid surface
    o.numEntitiesCollided = 0;
    o.pieceType = 0;
    o.damageIntensity = 0.0f;
    o.damageEntity = -1;
    ObjectApplyFrictionSpeeds(world, entity);
    ObjectApplyGravity(world, entity);
    ObjectApplyAirResistance(world, o);
}

void ZeroSpeeds(PedPhysicsObject& o) {
    o.moveSpeed = {};
    o.frictionMoveSpeed = {};
    o.turnSpeed = {};
    o.frictionTurnSpeed = {};
}

// CObject::LockDoor (0x59F5C0) with ResetDoorAngle (0x59F4B0).
void LockDoor(PedPhysicsObject& o, Matrix& m) {
    o.physicalFlags |= PedPhysicalFlag::kDisableCollisionForce | PedPhysicalFlag::kCollidable;
    o.objectFlags &= ~PedObjectFlag::kIsDoorOpen;
    if ((o.physicalFlags & PedPhysicalFlag::kDisableMoveForce) != 0 && o.doorStartAngle > -1000.0f) {
        SetRotateZOnly(m, o.doorStartAngle);
        ObjectSetIsStatic(o, m, true);
        ZeroSpeeds(o);
    }
}

}

void PedPhysicsWorld::ProcessObjectControl(std::int32_t entity) {
    PedPhysicsObject& o = Object(entity);
    Matrix& m = world_.MutableMatrix(entity);
    { Body tb = ObjectBody(*this, entity); Trace("Control", tb); }
    // 0x5A2167: an object a forklift or dumper is carrying (damage entity a vehicle) is not
    // reachable without vehicles.
    o.objectFlags &= ~0x80000u;  // bDamaged
    if ((o.entityFlags & (PedEntityFlag::kIsStuck | PedEntityFlag::kIsStatic |
                          PedEntityFlag::kIsStaticWaitingForCollision)) == 0 &&
        (o.physicalFlags & (PedPhysicalFlag::kDisableMoveForce | PedPhysicalFlag::kInfiniteMass |
                            PedPhysicalFlag::kDisableZ)) == 0) {
        // 0x5A234C: an object that has barely moved for ten frames goes static.
        const auto average = [](Vector3& a, const Vector3& v) {
            a = {(a.x + v.x) * 0.5f, (a.y + v.y) * 0.5f, (a.z + v.z) * 0.5f};
        };
        // Sim-rate (docs/notes/sim-rate.ru.md): the average halves once a frame and the frames are
        // counted at 30 FPS against the 30 FPS frame's limit (HighFpsFixes physicsSleepRate).
        if (stepRate.scaled) {
            const float k = stepRate.Share(0.5f);
            const auto blend = [k](Vector3& a, const Vector3& v) {
                a = {a.x + (v.x - a.x) * k, a.y + (v.y - a.y) * k, a.z + (v.z - a.z) * k};
            };
            blend(o.averageMoveSpeed, o.moveSpeed);
            blend(o.averageTurnSpeed, o.turnSpeed);
        } else {
            average(o.averageMoveSpeed, o.moveSpeed);
            average(o.averageTurnSpeed, o.turnSpeed);
        }
        const float t = (stepRate.scaled ? timeStep / stepRate.frames : timeStep) * 0.003f;
        const double limit = X(double{t} * t);
        const auto squared = [](const Vector3& v) {
            return X(X(X(double{v.x} * v.x) + X(double{v.y} * v.y)) + X(double{v.z} * v.z));
        };
        if (limit > squared(o.averageMoveSpeed) && limit > squared(o.averageTurnSpeed)) {
            if (stepRate.Tick()) {
                ++o.fakePhysics;
            }
            if (o.fakePhysics > 10 && (o.physicalFlags & 0x2000000u) == 0) {  // not bAttachedToEntity
                o.fakePhysics = 10;
                if (!o.animated) {
                    ObjectSetIsStatic(o, m, true);
                }
                ZeroSpeeds(o);
                return;
            }
        } else {
            o.fakePhysics = 0;
        }
    }
    if (!IsStatic(o)) {
        PhysicalProcessControl(*this, entity);
    }
    if (o.animated) {
        ObjectSetIsStatic(o, m, false);
    }
    // 0x5A2502: mod_Buoyancy finds no water here (water is not ported); bTouchingWater clears
    // (the buoy model keeps it).
    o.physicalFlags &= ~0x8000000u;
    // 0x5A25EB: an exploded object with m_bCausesExplosion vanishes at random (1 in 32 frames)
    // and 0x5A2644 steers the RC bomb; neither applies to walking-ped scenes.
    if ((o.entityFlags & 0x100u) != 0) {  // bIsBIGBuilding
        o.entityFlags |= PedEntityFlag::kIsInSafePosition;
    }
    if ((o.physicalFlags & PedPhysicalFlag::kDisableMoveForce) == 0 || !(o.doorStartAngle > -1000.0f)) {
        return;
    }
    // 0x5A274C: a door swings back towards its start angle and settles there.
    const float start = o.doorStartAngle;
    double heading = std::atan2(-static_cast<double>(m.forward.x), static_cast<double>(m.forward.y));
    if (!(heading <= X(double{start} + kPi))) {
        heading = X(heading - kTwoPi);
    } else if (!(heading >= X(double{start} - kPi))) {
        heading = X(heading + kTwoPi);
    }
    float difference = static_cast<float>(X(start - heading));
    if (std::fabs(difference) > std::bit_cast<float>(0x3F060A92u)) {  // 30 degrees
        o.objectFlags |= PedObjectFlag::kIsDoorOpen;
    }
    const float maxDifference = std::bit_cast<float>(0x3E99999Au);  // 0.3
    if (difference > maxDifference) {
        difference = maxDifference;
    } else if (!(difference >= -maxDifference)) {
        difference = -maxDifference;
    }
    const float cutoff = std::bit_cast<float>(0x3CA3D70Au);  // 0.02
    if ((difference > 0.0f && o.turnSpeed.z < cutoff) || (difference < 0.0f && -cutoff < o.turnSpeed.z)) {
        o.turnSpeed.z = (timeStep * std::bit_cast<float>(0x3B03126Fu)) * difference + o.turnSpeed.z;  // 0.002
    }
    // CAudioEngine::ReportDoorMovement for a moving door is the host's.
    if ((o.entityFlags & (PedEntityFlag::kIsStuck | PedEntityFlag::kIsStatic |
                          PedEntityFlag::kIsStaticWaitingForCollision)) == 0 &&
        std::fabs(difference) < 0.01f &&
        ((o.objectFlags & PedObjectFlag::kIsDoorMoving) != 0 || std::fabs(o.turnSpeed.z) < 0.01f)) {
        ObjectSetIsStatic(o, m, true);
        ZeroSpeeds(o);
        if ((o.objectFlags & PedObjectFlag::kIsDoorMoving) != 0 && (o.objectFlags & PedObjectFlag::kIsDoorOpen) != 0) {
            LockDoor(o, m);
        }
    }
}

// ---------------------------------------------------------------- collision of an object

namespace {

struct ObjectContext {
    PedPhysicsWorld& world;
    std::int32_t entity;
    float thisIntensity{-1.0f};    // ProcessCollisionSectorList's [esp+0x14], kept across entities
    float entityIntensity{-1.0f};  // [esp+0x1c]
};

const ColModel& ModelOf(PedPhysicsWorld& world, std::int32_t entity) {
    auto& collision = world.World();
    return collision.Model(collision.BuildingAt(entity).model);
}

// CObject::SpecialEntityCalcCollisionSteps (0x5A02E0).
std::uint8_t ObjectCollisionSteps(PedPhysicsWorld& world, std::int32_t entity) {
    Body b = ObjectBody(world, entity);
    const PedPhysicsObject& o = *b.object;
    const ColModel& col = ModelOf(world, entity);
    const double ts = world.timeStep;
    const auto squaredOf = [](const Vector3& v) {
        return X(X(X(double{v.x} * v.x) + X(double{v.y} * v.y)) + X(double{v.z} * v.z));
    };
    const auto steps = [](double value) {
        return static_cast<std::uint8_t>(static_cast<int>(std::ceil(value)));
    };
    if (b.Has(PedPhysicalFlag::kDisableZ) || o.info.specialColResponseCase == 5) {
        const float moved = static_cast<float>(X(X(squaredOf(o.moveSpeed) * ts) * ts));
        const double r = col.sphereRadius;
        if (moved < X(r * r)) {
            return 1;
        }
        return steps(X(X(std::sqrt(double{moved})) / r));
    }
    if (b.Has(PedPhysicalFlag::kDisableMoveForce)) {
        // A door: the turn of its farthest edge.
        float longest = col.boxMax.y >= col.boxMax.x ? col.boxMax.y : col.boxMax.x;
        const float least = col.boxMin.y <= col.boxMin.x ? col.boxMin.y : col.boxMin.x;
        if (!(-least <= longest)) {
            longest = least;  // 0x5A0384 keeps the negative minimum; fabs below hides the sign
        }
        const double turned = std::fabs(X(double{longest} * o.turnSpeed.z));
        if (!(turned > 0.1)) {
            return 1;
        }
        return steps(X(turned * 10.0f));
    }
    if (b.Has(PedPhysicalFlag::kInfiniteMass)) {
        const Vector3 low = GetSpeed(b, Multiply3x3(*b.m, col.boxMin));
        const double moved = X(X(X(X(X(double{low.z} * low.z) + X(double{low.y} * low.y)) + X(double{low.x} * low.x)) * ts) * ts);
        if (moved < std::bit_cast<float>(0x3CB851ECu)) {  // 0.0225
            return 1;
        }
        return steps(static_cast<float>(X(X(std::sqrt(moved)) * std::bit_cast<float>(0x40D55555u))));
    }
    if (o.objectType == 3 && (o.objectFlags & 0x2000u) == 0) {
        return 1;  // a temporary object that cannot be lifted
    }
    if (o.info.specialColResponseCase == 1) {
        // A lamp post: the faster of its top and bottom.
        const Vector3 top = GetSpeed(b, Multiply3x3(*b.m, {0.0f, 0.0f, col.boxMax.z}));
        const Vector3 bottom = GetSpeed(b, Multiply3x3(*b.m, {0.0f, 0.0f, col.boxMin.z}));
        const float a = static_cast<float>(squaredOf(top));
        const double c = squaredOf(bottom);
        const double moved = X(X((c < a ? double{a} : c) * ts) * ts);
        if (moved < std::bit_cast<float>(0x3DB851ECu)) {  // 0.09
            return 1;
        }
        return steps(static_cast<float>(X(X(std::sqrt(moved)) * std::bit_cast<float>(0x40555555u))));
    }
    const double moved = X(X(squaredOf(o.moveSpeed) * ts) * ts);
    if ((o.objectFlags & 0x2000u) != 0 || o.info.specialColResponseCase == 2 || o.info.specialColResponseCase == 4) {
        // 0x5A0646: half the smallest box side (gta-reversed takes the largest).
        double edge = X(double{col.boxMax.x} - col.boxMin.x);
        const float dy = col.boxMax.y - col.boxMin.y;
        if (!(dy >= edge)) {
            edge = dy;
        }
        const float dz = col.boxMax.z - col.boxMin.z;
        if (!(dz >= edge)) {
            edge = dz;
        }
        const float half = static_cast<float>(X(0.5 * edge));
        if (moved < X(double{half} * half)) {
            return 1;
        }
        return steps(static_cast<float>(X(X(std::sqrt(moved)) / half)));
    }
    if (moved < std::bit_cast<float>(0x3DB851ECu)) {
        return 1;
    }
    return steps(static_cast<float>(X(X(std::sqrt(moved)) * std::bit_cast<float>(0x40555555u))));
}

// CEntity::GetIsTouching (0x5344B0) for any entity of the lists.
bool Touching(PedPhysicsWorld& world, const Other& other, const Vector3& centre, float radius) {
    if (other.ped) {
        PedPhysicsState& ped = *world.PedAt(other.id);
        const ColModel& col = world.PedColModel();
        const Vector3 c = TransformPoint(ped.matrix, col.sphereCentre);
        const float total = col.sphereRadius + radius;
        const float dx = c.x - centre.x, dy = c.y - centre.y, dz = c.z - centre.z;
        return dz * dz + dx * dx + dy * dy < total * total;
    }
    return pedphys::BuildingIsTouching(world.World(), other.id, centre, radius);
}

bool UsesCollision(PedPhysicsWorld& world, const Other& other) {
    if (other.ped) {
        return (world.PedAt(other.id)->entityFlags & PedEntityFlag::kUsesCollision) != 0;
    }
    if (!world.World().BuildingAt(other.id).usesCollision) {
        return false;
    }
    return other.building || (world.Object(other.id).entityFlags & PedEntityFlag::kUsesCollision) != 0;
}

bool ScanCurrent(PedPhysicsWorld& world, const Other& other) {
    if (other.ped) {
        return world.PedScanCode(other.id) == PedPhysicsAccess::ScanCode(world);
    }
    return pedphys::ScanCodeCurrent(world, other.id);
}

void SetScan(PedPhysicsWorld& world, const Other& other) {
    if (other.ped) {
        world.PedScanCode(other.id) = PedPhysicsAccess::ScanCode(world);
    } else {
        pedphys::SetScanCode(world, other.id);
    }
}

Body BodyOf(PedPhysicsWorld& world, const Other& other) {
    return other.ped ? PedBody(*world.PedAt(other.id)) : ObjectBody(world, other.id);
}

// CPhysical::ProcessEntityCollision (0x546D00) with an object as `this`.
int ObjectEntityCollision(PedPhysicsWorld& world, std::int32_t entity, const Other& other,
                          std::array<ColPoint, 32>& points) {
    auto& collision = world.World();
    const auto& self = collision.BuildingAt(entity);
    ColModel& model = collision.Model(self.model);
    int count;
    if (other.ped) {
        count = ProcessColModels(self.matrix, model, world.PedAt(other.id)->matrix, world.PedColModel(), points, nullptr,
                                 nullptr, false);
    } else {
        const auto& placed = collision.BuildingAt(other.id);
        count = ProcessColModels(self.matrix, model, placed.matrix, collision.Model(placed.model), points, nullptr,
                                 nullptr, false);
    }
    if (count > 0) {
        Body b = ObjectBody(world, entity);
        AddCollisionRecord(world, b, other.id);
        if (!other.building) {
            Body e = BodyOf(world, other);
            AddCollisionRecord(world, e, entity);
        }
        if (other.building || (!other.ped && IsStatic(world.Object(other.id)))) {
            world.Object(entity).entityFlags |= PedEntityFlag::kHasHitWall;
        }
    }
    return count;
}

// CObject::SpecialEntityPreCollisionStuff (0x59FEE0) against an object or the ped.
pedphys::PreCollision ObjectPreCollision(PedPhysicsWorld& world, std::int32_t entity, const Other& other,
                                         bool ignoreStuck) {
    pedphys::PreCollision r;
    PedPhysicsObject& o = world.Object(entity);
    const Matrix& m = world.World().BuildingAt(entity).matrix;
    Body e = BodyOf(world, other);
    const std::int32_t otherId = other.id;
    const std::int32_t otherIgnored = other.ped ? -1 : world.Object(other.id).entityIgnoredCollision;
    if (o.entityIgnoredCollision == otherId || otherIgnored == entity) {
        r.collisionIgnored = true;
        return r;
    }
    const bool thisStuck = (o.entityFlags & PedEntityFlag::kIsStuck) != 0;
    const bool otherStuck = (*e.entityFlags & PedEntityFlag::kIsStuck) != 0;
    const std::uint32_t pf = o.physicalFlags;
    if ((pf & PedPhysicalFlag::kDisableZ) != 0 && (pf & PedPhysicalFlag::kApplyGravity) == 0 &&
        !e.Has(PedPhysicalFlag::kDisableZ)) {
        r.collisionDisabled = true;
    } else if ((pf & PedPhysicalFlag::kDisableZ) != 0) {
        if (ignoreStuck) {
            r.collisionDisabled = true;
        } else if (thisStuck || otherStuck) {
            r.stuck = true;
        }
    } else if ((pf & (PedPhysicalFlag::kDisableMoveForce | PedPhysicalFlag::kInfiniteMass)) != 0) {
        if (ignoreStuck || thisStuck) {
            r.collisionDisabled = true;
        } else if (otherStuck) {
            if ((*e.entityFlags & PedEntityFlag::kHasHitWall) == 0) {
                r.stuck = true;
            } else {
                r.unableToMove = true;
            }
        }
    } else if ((o.objectFlags & PedObjectFlag::kIsLampPost) != 0 && (m.up.z < 0.66f || thisStuck) && other.ped) {
        // 0x59FFDD: a knocked-down lamp post lets peds walk through it. Only a vehicle is
        // remembered in m_pEntityIgnoredCollision (gta-reversed has the two cases swapped).
        r.collisionIgnored = true;
        return r;
    } else if (o.modelId == 0x156 && other.ped && m.position.z < e.m->position.z) {
        r.collisionDisabled = true;  // a grenade below the ped
    } else if (!other.ped) {
        const PedPhysicsObject& eo = *e.object;
        if (eo.info.uprootLimit > 0.0f &&
            (!e.Has(PedPhysicalFlag::kDisableCollisionForce) || e.Has(PedPhysicalFlag::kCollidable)) &&
            *e.mass * 10.0f > o.mass) {
            r.unableToMove = true;
        }
    }
    if (!r.collisionIgnored && (ignoreStuck || thisStuck)) {
        r.stuck = true;
    }
    return r;
}

// The one-body response (0x54C94B) with an object as `this`.
bool OneBody(ObjectContext& c, const Other& other, const pedphys::PreCollision& pre, bool& result) {
    auto& world = c.world;
    SetScan(world, other);
    const int count = ObjectEntityCollision(world, c.entity, other, world.colPoints);
    if (count <= 0) {
        return false;
    }
    Body b = ObjectBody(world, c.entity);
    std::uint8_t accepted = 0;
    float maxIntensity = 0.0f;
    Vector3 outMove{}, outTurn{};
    const std::int32_t with = other.id;
    Body e = other.building ? Body{} : BodyOf(world, other);
    const Body* otherBody = other.building ? nullptr : &e;
    const bool contacted = (*b.entityFlags & PedEntityFlag::kHasContacted) != 0;
    for (int i = 0; i < count; ++i) {
        const ColPoint& point = world.colPoints[static_cast<std::size_t>(i)];
        if (pre.stuck || InRange(point.pieceA)) {
            const bool soft = ApplySoftCollisionOne(world, b, point, c.thisIntensity);
            if (!contacted && soft && !(point.surfaceA == kSurfaceWheelBase && point.surfaceB == kSurfaceWheelBase)) {
                const float friction = world.Surfaces().GetAdhesiveLimit(point.surfaceA, point.surfaceB);
                if (ApplyFriction(world, b, friction, point)) {
                    *b.entityFlags |= PedEntityFlag::kHasContacted;
                }
            }
            continue;
        }
        if (!ApplyCollisionAlt(world, b, point, c.thisIntensity, outMove, outTurn)) {
            continue;
        }
        ++accepted;
        if (c.thisIntensity > maxIntensity) {
            maxIntensity = c.thisIntensity;
        }
        if (contacted) {
            SetDamagedPieceRecord(world, b, c.thisIntensity, with, otherBody, point, 1.0f);
            continue;
        }
        float friction = world.Surfaces().GetAdhesiveLimit(point.surfaceA, point.surfaceB) / static_cast<float>(count);
        friction = 150.0f * friction * c.thisIntensity;
        SetDamagedPieceRecord(world, b, c.thisIntensity, with, otherBody, point, 1.0f);
        if (ApplyFriction(world, b, friction, point)) {
            *b.entityFlags |= PedEntityFlag::kHasContacted;
        }
    }
    if (accepted == 0) {
        return false;
    }
    const float inverse = 1.0f / static_cast<float>(accepted);
    Vector3& v = *b.move;
    v = {outMove.x * inverse + v.x, outMove.y * inverse + v.y, outMove.z * inverse + v.z};
    Vector3& t = *b.turn;
    t = {outTurn.x * inverse + t.x, outTurn.y * inverse + t.y, outTurn.z * inverse + t.z};
    if (!other.building && !other.ped) {
        const PedPhysicsObject& eo = world.Object(other.id);
        if (eo.colDamageEffect != 0 && maxIntensity > 20.0f) {
            ReportObjectDamage(world, {other.id, maxIntensity, world.colPoints[0].point, world.colPoints[0].normal,
                                       kWeaponUnidentified, b.id});
        }
    }
    if (!world.secondShift) {
        return true;
    }
    result = true;
    return false;
}

// The two-body response (0x54BD19..0x54C944) with an object as `this`.
bool TwoBody(ObjectContext& c, const Other& other, const pedphys::PreCollision& pre, bool& result) {
    auto& world = c.world;
    SetScan(world, other);
    const int count = ObjectEntityCollision(world, c.entity, other, world.colPoints);
    if (count <= 0) {
        return false;
    }
    Body b = ObjectBody(world, c.entity);
    Body e = BodyOf(world, other);
    const std::int32_t with = other.id;
    float thisMax = 0.0f, entityMax = 0.0f;
    int soft = 0;
    const auto soften = [&](ColPoint& point) {
        ++soft;
        ApplySoftCollisionTwo(world, b, e, point, c.thisIntensity, c.entityIntensity);
        if (InRange(point.pieceB)) {
            SetDamagedPieceRecord(world, e, c.entityIntensity, c.entity, &b, point, -1.0f);
        }
    };
    const auto collide = [&](ColPoint& point) {
        if (!ApplyCollisionTwo(world, b, e, point, c.thisIntensity, c.entityIntensity)) {
            return false;
        }
        if (c.thisIntensity > thisMax) {
            thisMax = c.thisIntensity;
        }
        if (c.entityIntensity > entityMax) {
            entityMax = c.entityIntensity;
        }
        SetDamagedPieceRecord(world, b, c.thisIntensity, with, &e, point, 1.0f);
        SetDamagedPieceRecord(world, e, c.entityIntensity, c.entity, &b, point, -1.0f);
        return true;
    };
    const auto rub = [&](const ColPoint& point) {
        const float friction = world.Surfaces().GetAdhesiveLimit(point.surfaceA, point.surfaceB) / static_cast<float>(count);
        if (e.Static()) {
            if (ApplyFriction(world, b, friction, point)) {
                *b.entityFlags |= PedEntityFlag::kHasContacted;
            }
        } else if (ApplyFrictionTwo(world, b, e, friction, point)) {
            *b.entityFlags |= PedEntityFlag::kHasContacted;
            *e.entityFlags |= PedEntityFlag::kHasContacted;
        }
    };
    const bool thisContacted = (*b.entityFlags & PedEntityFlag::kHasContacted) != 0;
    const bool entityContacted = (*e.entityFlags & PedEntityFlag::kHasContacted) != 0;
    if (thisContacted && entityContacted) {
        for (int i = 0; i < count; ++i) {
            ColPoint& point = world.colPoints[static_cast<std::size_t>(i)];
            if (pre.stuck || InRange(point.pieceA) || InRange(point.pieceB)) {
                soften(point);
                continue;
            }
            collide(point);
        }
    } else if (thisContacted || entityContacted) {
        Body& side = thisContacted ? b : e;
        const Vector3 savedMove = *side.frictionMove, savedTurn = *side.frictionTurn;
        *side.entityFlags &= ~PedEntityFlag::kHasContacted;
        *side.frictionMove = {};
        *side.frictionTurn = {};
        for (int i = 0; i < count; ++i) {
            ColPoint& point = world.colPoints[static_cast<std::size_t>(i)];
            if (pre.stuck || InRange(point.pieceA) || InRange(point.pieceB)) {
                soften(point);
                continue;
            }
            if (collide(point)) {
                rub(point);
            }
        }
        if ((*side.entityFlags & PedEntityFlag::kHasContacted) == 0) {
            *side.entityFlags |= PedEntityFlag::kHasContacted;
            *side.frictionMove = savedMove;
            *side.frictionTurn = savedTurn;
        }
    } else {
        for (int i = 0; i < count; ++i) {
            ColPoint& point = world.colPoints[static_cast<std::size_t>(i)];
            if (pre.stuck || InRange(point.pieceA)) {  // 0x54C40C: pieceA twice, pieceB never
                soften(point);
                continue;
            }
            if (collide(point)) {
                rub(point);
            }
        }
    }
    // 0x54C586: the car branches (KillPedWithCar, ObjectDamage by cars) do not apply.
    if (!other.ped) {
        PedPhysicsObject& eo = world.Object(other.id);
        if (eo.status == kStatusSimple) {
            eo.status = 3;
        }
    }
    if (world.secondShift) {
        result = true;
        return false;
    }
    return count > soft;
}

bool ObjectSectorList(ObjectContext& c, std::int32_t sectorX, std::int32_t sectorY) {
    auto& world = c.world;
    auto& collision = world.World();
    PedPhysicsObject& o = world.Object(c.entity);
    const ColModel& col = ModelOf(world, c.entity);
    const float radius = col.sphereRadius;
    const Vector3 centre = TransformPoint(collision.BuildingAt(c.entity).matrix, col.sphereCentre);
    bool result = false;
    const auto visit = [&](const Other& other) -> int {
        if (!UsesCollision(world, other) || (!other.ped && !other.building && other.id == c.entity) ||
            ScanCurrent(world, other)) {
            return 0;
        }
        if (!Touching(world, other, centre, radius)) {
            const std::int32_t otherId = other.id;
            if (o.entityIgnoredCollision == otherId) {
                o.entityIgnoredCollision = -1;
            }
            if (!other.building && !other.ped && world.Object(other.id).entityIgnoredCollision == c.entity) {
                world.Object(other.id).entityIgnoredCollision = -1;
            }
            return 0;
        }
        o.physicalFlags &= ~PedPhysicalFlag::kSkipLineCol;
        pedphys::PreCollision pre;
        if (other.building) {
            pre.stuck = (o.physicalFlags & PedPhysicalFlag::kInfiniteMass) != 0 &&
                (o.entityFlags & PedEntityFlag::kIsStuck) != 0;
            if ((o.physicalFlags & PedPhysicalFlag::kDisableCollisionForce) != 0 ||
                o.entityIgnoredCollision == other.id ||
                ((o.physicalFlags & PedPhysicalFlag::kDisableZ) != 0 &&
                 (o.physicalFlags & PedPhysicalFlag::kApplyGravity) == 0)) {
                pre.collisionDisabled = true;
            }
        } else {
            pre = ObjectPreCollision(world, c.entity, other, false);
        }
        if ((o.entityFlags & PedEntityFlag::kUsesCollision) == 0 || pre.collisionIgnored || pre.collisionDisabled) {
            SetScan(world, other);
            if (!pre.collisionDisabled) {
                const int count = ObjectEntityCollision(world, c.entity, other, world.colPoints);
                if ((o.physicalFlags & PedPhysicalFlag::kForceHitReturnFalse) != 0 && !pre.collisionIgnored &&
                    count > 0) {
                    return 1;
                }
            }
            return 0;
        }
        const bool collidable = !other.building && !other.ped &&
            (world.Object(other.id).physicalFlags & PedPhysicalFlag::kCollidable) != 0;
        if (other.building || collidable || pre.unableToMove) {
            return OneBody(c, other, pre, result) ? 1 : 0;
        }
        return TwoBody(c, other, pre, result) ? 1 : 0;
    };
    // The lists in the exe's order (jump table 0x54CFE0): buildings, vehicles, objects, peds.
    const auto& buildings = collision.SectorBuildings(sectorX, sectorY);
    for (auto it = buildings.rbegin(); it != buildings.rend(); ++it) {
        if (visit({*it, true, false}) == 1) {
            return true;
        }
    }
    const std::vector<std::int32_t> objects = collision.RepeatSectorObjects(sectorX, sectorY);
    for (auto it = objects.rbegin(); it != objects.rend(); ++it) {
        if (visit({*it, false, false}) == 1) {
            return true;
        }
    }
    const std::vector<std::int32_t> peds = world.RepeatSectorPeds(sectorX, sectorY);
    for (auto it = peds.rbegin(); it != peds.rend(); ++it) {
        if (visit({*it, false, true}) == 1) {
            return true;
        }
    }
    return result;
}

bool ObjectCheckCollision(PedPhysicsWorld& world, std::int32_t entity) {
    PedPhysicsObject& o = world.Object(entity);
    o.entityFlags &= ~PedEntityFlag::kCollisionProcessed;
    pedphys::AdvanceScanCode(world);
    float left, right, bottom, top;
    world.World().PhysicalBoundRect(entity, left, right, bottom, top);
    ObjectContext c{world, entity};
    for (std::int32_t y = CollisionWorld::SectorY(bottom); y <= CollisionWorld::SectorY(top); ++y) {
        for (std::int32_t x = CollisionWorld::SectorX(left); x <= CollisionWorld::SectorX(right); ++x) {
            if (ObjectSectorList(c, x, y)) {
                return true;
            }
        }
    }
    return false;
}

bool ObjectShiftSectorList(PedPhysicsWorld& world, std::int32_t entity, std::int32_t sectorX, std::int32_t sectorY) {
    auto& collision = world.World();
    PedPhysicsObject& o = world.Object(entity);
    const ColModel& col = ModelOf(world, entity);
    const float radius = col.sphereRadius;
    const Vector3 centre = TransformPoint(collision.BuildingAt(entity).matrix, col.sphereCentre);
    float maxDepth = 0.0f;
    Vector3 shift{};
    std::uint32_t accepted = 0;
    const auto visit = [&](const Other& other) {
        // 0x5467A2: after hitting a wall only buildings and objects with
        // bDisableCollisionForce are shifted against.
        const bool afterWall = other.building ||
            (!other.ped && (world.Object(other.id).physicalFlags & PedPhysicalFlag::kDisableCollisionForce) != 0);
        if ((!other.ped && !other.building && other.id == entity) || ScanCurrent(world, other) ||
            !UsesCollision(world, other)) {
            return;
        }
        if ((o.entityFlags & PedEntityFlag::kHasHitWall) != 0 && !afterWall) {
            return;
        }
        if (!Touching(world, other, centre, radius)) {
            return;
        }
        pedphys::PreCollision pre;
        if (other.building) {
            if ((o.physicalFlags & PedPhysicalFlag::kDisableCollisionForce) != 0 ||
                o.entityIgnoredCollision == other.id ||
                ((o.physicalFlags & PedPhysicalFlag::kDisableZ) != 0 &&
                 (o.physicalFlags & PedPhysicalFlag::kApplyGravity) == 0)) {
                pre.collisionDisabled = true;
            }
        } else {
            pre = ObjectPreCollision(world, entity, other, true);
        }
        if (pre.collisionIgnored || pre.collisionDisabled) {
            return;
        }
        SetScan(world, other);
        const int count = ObjectEntityCollision(world, entity, other, world.shiftColPoints);
        for (int i = 0; i < count; ++i) {
            const ColPoint& point = world.shiftColPoints[static_cast<std::size_t>(i)];
            if (!(point.depth > 0.0f) || InRange(point.pieceB)) {
                continue;
            }
            ++accepted;
            shift = {shift.x + point.normal.x, shift.y + point.normal.y, shift.z + point.normal.z};
            if (point.depth > maxDepth) {
                maxDepth = point.depth;
            }
        }
    };
    // The lists in the exe's order (jump table 0x546CF0): objects, peds, vehicles, buildings.
    const std::vector<std::int32_t> objects = collision.RepeatSectorObjects(sectorX, sectorY);
    for (auto it = objects.rbegin(); it != objects.rend(); ++it) {
        visit({*it, false, false});
    }
    const std::vector<std::int32_t> peds = world.RepeatSectorPeds(sectorX, sectorY);
    for (auto it = peds.rbegin(); it != peds.rend(); ++it) {
        visit({*it, false, true});
    }
    const auto& buildings = collision.SectorBuildings(sectorX, sectorY);
    for (auto it = buildings.rbegin(); it != buildings.rend(); ++it) {
        visit({*it, true, false});
    }
    if (accepted == 0) {
        return false;
    }
    const float length = std::sqrt(shift.x * shift.x + shift.z * shift.z + shift.y * shift.y);
    if (length > 1.0f) {
        const float inverse = 1.0f / length;
        shift = {shift.x * inverse, shift.y * inverse, shift.z * inverse};
    }
    const float k = shift.z < -0.5f ? 0.75f : 1.5f;
    const Vector3 delta{shift.x * maxDepth * k, shift.y * maxDepth * k, shift.z * maxDepth * k};
    Vector3& p = collision.MutableMatrix(entity).position;
    p = {delta.x + p.x, delta.y + p.y, delta.z + p.z};
    return true;
}

}

void PedPhysicsWorld::ProcessObjectCollision(std::int32_t entity) {
    PedPhysicsObject& o = Object(entity);
    Matrix& m = world_.MutableMatrix(entity);
    { Body tb = ObjectBody(*this, entity); Trace("ProcessCollision", tb); }
    o.movingSpeed = 0.0f;
    o.physicalFlags &= 0xFFFF6FFFu;  // processing shift, skip line collision
    if ((o.entityFlags & PedEntityFlag::kUsesCollision) == 0 ||
        (o.physicalFlags & PedPhysicalFlag::kDisableSimpleCollision) != 0) {
        SetSafe(o.entityFlags);
        world_.RemoveAndAddObject(entity);
        return;
    }
    if (o.status == kStatusSimple) {
        // CheckCollision_SimpleCar is for cars; a simple object would only turn physical.
        ++unportedResponses;
        SetSafe(o.entityFlags);
        world_.RemoveAndAddObject(entity);
        return;
    }
    const float oldTimeStep = timeStep;
    const float oldElasticity = o.elasticity;
    const Matrix oldMatrix = m;
    const std::uint8_t steps = ObjectCollisionSteps(*this, entity);
    const float step = oldTimeStep / static_cast<float>(steps);
    for (std::uint32_t i = 1; i < steps; ++i) {
        const float partial = static_cast<float>(i) * step;
        timeStep = partial > kMinStep ? partial : kMinStep;
        ObjectApplySpeed(*this, entity);
        const bool hit = ObjectCheckCollision(*this, entity);
        m = oldMatrix;
        timeStep = oldTimeStep > kMinStep ? oldTimeStep : kMinStep;
        if (hit) {
            o.elasticity = oldElasticity;
            return;
        }
    }
    ObjectApplySpeed(*this, entity);
    Reorthogonalise(m);
    o.physicalFlags &= 0xFFFF6FFFu;
    const bool moving = o.moveSpeed.x != 0.0f || o.moveSpeed.y != 0.0f || o.moveSpeed.z != 0.0f ||
        o.turnSpeed.x != 0.0f || o.turnSpeed.y != 0.0f || o.turnSpeed.z != 0.0f;
    if (moving || (o.physicalFlags & PedPhysicalFlag::kProcessCollisionEvenIfStationary) != 0 || o.status == 0) {
        if (ObjectCheckCollision(*this, entity)) {
            m = oldMatrix;
            o.elasticity = oldElasticity;
            return;
        }
    }
    SetSafe(o.entityFlags);
    o.physicalFlags &= ~(PedPhysicalFlag::kProcessCollisionEvenIfStationary | PedPhysicalFlag::kSkipLineCol);
    o.elasticity = oldElasticity;
    o.movingSpeed = MovedDistance(m.position, oldMatrix.position);
    world_.RemoveAndAddObject(entity);
}

void PedPhysicsWorld::ProcessObjectShift(std::int32_t entity) {
    PedPhysicsObject& o = Object(entity);
    Matrix& m = world_.MutableMatrix(entity);
    { Body tb = ObjectBody(*this, entity); Trace("ProcessShift", tb); }
    float left, right, bottom, top;
    world_.PhysicalBoundRect(entity, left, right, bottom, top);
    o.movingSpeed = 0.0f;
    const std::uint32_t limits = PedPhysicalFlag::kDisableMoveForce | PedPhysicalFlag::kInfiniteMass |
        PedPhysicalFlag::kDisableZ;
    if (o.status == kStatusSimple || (o.physicalFlags & limits) != 0) {
        if ((o.physicalFlags & limits) != 0) {
            o.turnSpeed = {};
        }
        SetSafe(o.entityFlags);
        world_.RemoveAndAddObject(entity);
        return;
    }
    if ((o.entityFlags & PedEntityFlag::kHasHitWall) != 0 && secondShift) {
        const float move = pedphys::Pow(0.707f, timeStep);
        o.moveSpeed = {o.moveSpeed.x * move, o.moveSpeed.y * move, o.moveSpeed.z * move};
        const float turn = pedphys::Pow(0.707f, timeStep);
        o.turnSpeed = {o.turnSpeed.x * turn, o.turnSpeed.y * turn, o.turnSpeed.z * turn};
    }
    const Matrix oldMatrix = m;
    ObjectApplySpeed(*this, entity);
    Reorthogonalise(m);
    pedphys::AdvanceScanCode(*this);
    bool shifted = false;
    for (std::int32_t y = CollisionWorld::SectorY(bottom); y <= CollisionWorld::SectorY(top); ++y) {
        for (std::int32_t x = CollisionWorld::SectorX(left); x <= CollisionWorld::SectorX(right); ++x) {
            if (ObjectShiftSectorList(*this, entity, x, y)) {
                shifted = true;
            }
        }
    }
    o.physicalFlags &= ~PedPhysicalFlag::kProcessingShift;
    if (shifted) {
        pedphys::AdvanceScanCode(*this);
        ObjectContext c{*this, entity};
        bool hit = false;
        for (std::int32_t y = CollisionWorld::SectorY(bottom); y <= CollisionWorld::SectorY(top); ++y) {
            for (std::int32_t x = CollisionWorld::SectorX(left); x <= CollisionWorld::SectorX(right); ++x) {
                if (ObjectSectorList(c, x, y)) {
                    if (!secondShift) {
                        m = oldMatrix;
                        return;
                    }
                    hit = true;
                }
            }
        }
        if (hit) {
            m = oldMatrix;
            return;
        }
    }
    SetSafe(o.entityFlags);
    o.movingSpeed = MovedDistance(m.position, oldMatrix.position);
    world_.RemoveAndAddObject(entity);
}

// ---------------------------------------------------------------- CWorld::Process

void PedPhysicsWorld::ProcessWorldFrame(PedPhysicsState& ped, const PedPhysicsFrameInput& input,
                                        const PedIntelligenceHook& intelligence) {
    timeStep = input.timeStep;
    stepRate = input.rate;
    timeInMilliseconds = input.timeInMilliseconds;
    if (!PedInWorld(ped) && !pedRemoved_) {
        PlacePed(ped);
    }
    const auto safe = [&](std::int32_t id) {
        const std::uint32_t flags = id == kPedPhysicsPed ? ped.entityFlags : Object(id).entityFlags;
        return (flags & PedEntityFlag::kIsInSafePosition) != 0;
    };
    const auto flagsOf = [&](std::int32_t id) -> std::uint32_t& {
        return id == kPedPhysicsPed ? ped.entityFlags : Object(id).entityFlags;
    };
    const auto control = [&](std::int32_t id) {
        if (id == kPedPhysicsPed) {
            ProcessControl(ped, input, intelligence);
            return;
        }
        ProcessObjectControl(id);
        if (IsStatic(Object(id))) {
            PedPhysicsAccess::RemoveMoving(*this, id);
        }
    };
    // 0x5685C4: ProcessControl of every moving entity, static ones leave the list.
    for (const std::int32_t id : std::vector<std::int32_t>(moving_)) {
        control(id);
    }
    // 0x56865F: the postponed ones again with bForceProcessControl.
    forceProcessControl = true;
    for (const std::int32_t id : std::vector<std::int32_t>(moving_)) {
        if ((flagsOf(id) & PedEntityFlag::kWasPostponed) != 0) {
            control(id);
        }
    }
    forceProcessControl = false;
    const auto collide = [&](std::int32_t id) {
        if (id == kPedPhysicsPed) {
            ProcessCollision(ped);
        } else {
            ProcessObjectCollision(id);
        }
    };
    const auto shift = [&](std::int32_t id) {
        if (id == kPedPhysicsPed) {
            ProcessShift(ped);
        } else {
            ProcessObjectShift(id);
        }
    };
    // 0x56874F: the collision passes, each over the whole list.
    noMoreCollisionTorque = false;
    for (const std::int32_t id : std::vector<std::int32_t>(moving_)) {
        if (!safe(id)) {
            collide(id);
        }
    }
    noMoreCollisionTorque = true;
    for (int pass = 0; pass < 4; ++pass) {
        for (const std::int32_t id : std::vector<std::int32_t>(moving_)) {
            if (!safe(id)) {
                collide(id);
            }
        }
    }
    for (const std::int32_t id : std::vector<std::int32_t>(moving_)) {
        if (!safe(id)) {
            flagsOf(id) |= PedEntityFlag::kIsStuck;
            collide(id);
            if (!safe(id)) {
                flagsOf(id) |= PedEntityFlag::kIsStuck;
            }
        }
    }
    secondShift = false;
    for (const std::int32_t id : std::vector<std::int32_t>(moving_)) {
        if (!safe(id)) {
            shift(id);
            if (!safe(id)) {
                flagsOf(id) |= PedEntityFlag::kIsStuck;
            }
        }
    }
    secondShift = true;
    for (const std::int32_t id : std::vector<std::int32_t>(moving_)) {
        if (!safe(id)) {
            shift(id);
            if (!safe(id)) {
                flagsOf(id) |= PedEntityFlag::kIsStuck;
                if (id == kPedPhysicsPed && ped.status == 0) {
                    const double damp = pedphys::PowDouble(0.707f, timeStep);
                    ped.moveSpeed = {pedphys::MulPow(damp, ped.moveSpeed.x), pedphys::MulPow(damp, ped.moveSpeed.y),
                                     pedphys::MulPow(damp, ped.moveSpeed.z)};
                    pedphys::Context c{*this, ped};
                    pedphys::ApplyMoveSpeed(c);
                    pedphys::ApplyTurnSpeed(c);
                }
            }
        }
    }
}

}
