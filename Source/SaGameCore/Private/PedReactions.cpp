// The reaction events of gta_sa.exe 1.0 US and what CEventHandler answers them with, from the
// disassembly. The game thread runs the x87 unit at single precision: every operation rounds
// to float in the order written here.
#include "PedReactions.h"

#include "PlayerControl.h"

#include <cmath>

namespace sa {
namespace {

constexpr std::int32_t kPedStateDie = 0x36, kPedStateDead = 0x37;
constexpr float kPedNominalRadius = 0.35f; // CPedGeometryAnalyser::ms_fPedNominalRadius

struct Vector2 {
    float x{}, y{};
};

float Dot(Vector2 a, Vector2 b) {
    return a.x * b.x + a.y * b.y;
}

// CVector2D::Normalise (0x420860 family): a zero vector becomes (1, 0).
Vector2 Normalized(Vector2 v) {
    const float squared = v.x * v.x + v.y * v.y;
    if (squared > 0.0f) {
        const float inverse = 1.0f / std::sqrt(squared);
        return {v.x * inverse, v.y * inverse};
    }
    return {1.0f, 0.0f};
}

// CGeneral::GetRandomNumberInRange(float, float) (0x41BD90) and (int, int) (0x407180).
float RandomFloat(CrtRandom& random, float low, float high) {
    const float roll = static_cast<float>(random.Next()) * 3.0518509e-05f; // 1 / 32767
    return roll * (high - low) + low;
}
std::int32_t RandomInt(CrtRandom& random, std::int32_t low, std::int32_t high) {
    const float roll = static_cast<float>(random.Next()) * 3.0517578e-05f; // 1 / 32768
    return static_cast<std::int32_t>(roll * static_cast<float>(high - low)) + low;
}

}

std::int32_t PedEventPriority(std::int32_t type) {
    switch (type) {
    case ped_event::PotentialGetRunOver: return 51; // 0x4AE260
    case ped_event::ShotFired: return 35;           // 0x4AC710
    case ped_event::GunAimedAt: return 50;          // 0x4B07A0
    case ped_event::ShotFiredWhizzedBy: return 36;  // 0x4B2060
    case 7: return 40;                              // CEventDraggedOutCar 0x4AD320
    case 17: return 39;                             // CEventPedEnteredMyVehicle 0x4AEB80
    case ped_event::Damage: return 65;
    case ped_event::InAir: return 61;
    case ped_event::InWater: return 62;
    case ped_event::AcquaintancePedHate: return 26; // CEventAcquaintancePedHate 0x420FD0
    default: return 0;
    }
}

bool AcquaintancePedAffectsPed(const PedReactionProfile& ped, bool pedAlive, bool acquaintanceExists,
                               const PedThreatState& acquaintance) { // 0x4AFA30
    if (!acquaintanceExists || ped.onFire || !pedAlive || !acquaintance.alive) {
        return false;
    }
    return !(ped.group >= 0 && ped.group == acquaintance.group);
}

bool IsTemporaryPedEvent(std::int32_t type) {
    switch (type) {
    case 1: case 2: case 3: case 4: case 5: case 6: // the collision events
    case ped_event::InAir:
    case ped_event::PotentialWalkIntoVehicle:
    case 60: case 44: case 13: case 46:             // walk into building, object, ped, fire
    case 67: case 93:                               // area codes, stuck in air
    case ped_event::PotentialGetRunOver:
    case 74: case 59:                               // on escalator, fire nearby
        return true;
    default:
        return false;
    }
}

PedEventSource ComputeEventSourceType(const PedReactionProfile& ped, std::int32_t pedType, bool sourceIsPed,
                                      std::int32_t sourcePedType) {
    if (!sourceIsPed) {
        return PedEventSource::Neutral;
    }
    const std::uint32_t flag = PedTypes::GetPedFlag(sourcePedType);
    const auto mask = [&](AcquaintanceKind kind) { return ped.acquaintances.masks[static_cast<std::size_t>(kind)]; };
    // CPedIntelligence::IsThreatenedBy (0x601C30): dislike or hate.
    if ((mask(AcquaintanceKind::Dislike) & flag) != 0 || (mask(AcquaintanceKind::Hate) & flag) != 0) {
        return PedEventSource::Threat;
    }
    // CPedIntelligence::IsFriendlyWith (0x601BC0): the same ped type, respect or like.
    if (pedType == sourcePedType || (mask(AcquaintanceKind::Respect) & flag) != 0 ||
        (mask(AcquaintanceKind::Like) & flag) != 0) {
        return PedEventSource::Friend;
    }
    return sourcePedType == 0 || sourcePedType == 1 ? PedEventSource::Player : PedEventSource::Neutral;
}

bool IsInSeeingRange(const Vector3& pedPosition, const Vector3& pedForward, float seeingRange, const Vector3& point) {
    const float dx = point.x - pedPosition.x, dy = point.y - pedPosition.y, dz = point.z - pedPosition.z;
    const float squared = dy * dy + dx * dx + dz * dz;
    if (!(seeingRange * seeingRange > squared)) {
        return false;
    }
    return dz * pedForward.z + dy * pedForward.y + dx * pedForward.x > 0.0f;
}

bool GunShotAffectsPed(const PedGunShotInputs& in,
                       const std::function<bool(const Vector3&, const Vector3&)>& lineOfSightClear) {
    if (in.inVehicleWithDriver) {
        return false;
    }
    if (in.pedState == kPedStateDie || in.pedState == kPedStateDead || in.firedBySelf || in.pedIsPlayer) {
        return false;
    }
    // CEventGunShot::ms_fGunShotSenseRangeForRiot2 is not set outside the riot mission.
    const float range = in.createdByMission ? in.seeingRange : 45.0f;
    const float dx = in.firedByPosition.x - in.pedPosition.x, dy = in.firedByPosition.y - in.pedPosition.y,
                dz = in.firedByPosition.z - in.pedPosition.z;
    if (!(dx * dx + dy * dy + dz * dz <= range * range)) {
        return false;
    }
    if (!in.noSound) {
        return true;
    }
    // A silent shot is noticed when it starts in front of the ped and in its sight.
    const float sx = in.start.x - in.pedPosition.x, sy = in.start.y - in.pedPosition.y, sz = in.start.z - in.pedPosition.z;
    if (sx * in.pedForward.x + sy * in.pedForward.y + sz * in.pedForward.z > 0.0f) {
        return !lineOfSightClear || lineOfSightClear(in.start, in.pedPosition);
    }
    return false;
}

PedDangerResult ScanPedDanger(const PedThreatState& vehicle, const Vector3& ped, bool pedUsesCollision) {
    PedDangerResult out;
    if (!pedUsesCollision) {
        return out; // 0x425549: CEntity::m_bUsesCollision
    }
    const Matrix& m = vehicle.matrix;
    const Vector3& speed = vehicle.moveSpeed;
    // CCarCtrl::ScanForPedDanger: the sectors and the box around the vehicle.
    const float radius = PedDangerRadius(vehicle);
    const float minX = m.position.x - radius, maxX = radius + m.position.x;
    const float minY = m.position.y - radius, maxY = radius + m.position.y;
    if (!(ped.x > minX && ped.x < maxX && ped.y > minY && ped.y < maxY)) {
        return out;
    }
    float boxMaxX = vehicle.boxMax.x;
    const float boxMaxY = vehicle.boxMax.y;
    const float forwardSpeed = m.forward.z * speed.z + m.forward.y * speed.y + m.forward.x * speed.x;
    const float slowRange = forwardSpeed * 200.0f;
    const float warnRange = std::fabs(forwardSpeed) * 50.0f;
    // 0x4254B3: a vehicle that will not stop for a ped: the player's, a train, a plane, a
    // heli, one driven in a style other than "stop for cars" (0) or "avoid cars, stop for
    // peds" (6), or one with real physics.
    const bool wontStop = vehicle.isPlayersVehicle || vehicle.vehicleType == 6 || vehicle.vehicleType == 4 ||
                          vehicle.vehicleType == 3 || (vehicle.drivingStyle != 0 && vehicle.drivingStyle != 6) ||
                          vehicle.status == 3;
    const float heightAbove = ped.z - m.position.z;
    if (!(std::fabs(heightAbove) < 6.0f)) {
        return out;
    }
    // CCollision::DistAlongLine2D (0x412A80) along the vehicle's forward, then the height of
    // the vehicle's line there.
    const float along = (ped.x - m.position.x) * m.forward.x + (ped.y - m.position.y) * m.forward.y;
    if (!(std::fabs(ped.z - (along * m.forward.z + m.position.z)) < 3.0f)) {
        return out;
    }
    const float dz = ped.z - m.position.z, dy = ped.y - m.position.y, dx = ped.x - m.position.x;
    const float ahead = dy * m.forward.y + dz * m.forward.z + dx * m.forward.x;
    // 0x4256E3: the slow-down branch of a vehicle that stops for peds (CarAI holds its speed
    // limit). One side effect reaches the warning: a bike's half width grows by 1.6.
    const std::uint8_t style = vehicle.drivingStyle;
    if ((style == 0 || style == 4 || style == 1 || style == 6) && ahead > boxMaxY && ahead - boxMaxY < slowRange &&
        vehicle.vehicleType == 9) {
        boxMaxX = boxMaxX * 1.6f;
    }
    // 0x42594B: the player's vehicle sounding its horn within 7 m.
    if (vehicle.isPlayersVehicle && vehicle.hornCounter != 0 && dx * dx + dy * dy + dz * dz < 49.0f) {
        out.horn = true;
    }
    if (!wontStop || forwardSpeed == 0.0f) {
        return out;
    }
    // The ped is on the side the vehicle moves to.
    if ((ahead < 0.0f) != (forwardSpeed < 0.0f)) {
        return out;
    }
    const float distance = std::fabs(ahead);
    if (!(distance > boxMaxY) || !(std::fabs(forwardSpeed) > 0.05f) || !(distance - boxMaxY < warnRange)) {
        return out;
    }
    const float side = std::fabs(dy * m.right.y + dz * m.right.z + dx * m.right.x);
    if (side > boxMaxX + 0.35f) {
        return out;
    }
    out.approach = true;
    out.angerAtPlayer = vehicle.DriverIsPlayer();
    return out;
}

std::uint8_t NodeHeadingFromVector(float x, float y) {
    float angle = GetRadianAngleBetweenPoints(x, y, 0.0f, 0.0f);
    if (angle < 0.0f) {
        angle += 6.2831855f;
    }
    angle = 6.2831855f - angle;
    angle += 0.3926991f;
    if (!(angle < 6.2831855f)) {
        angle -= 6.2831855f;
    }
    const float eighths = angle * 0.15915494f * 8.0f;
    return static_cast<std::uint8_t>(static_cast<std::int32_t>(std::floor(static_cast<double>(eighths))));
}

void ComputeEntityBoundingBoxCorners(float z, const PedThreatState& entity, std::array<Vector3, 4>& corners) {
    const Matrix& m = entity.matrix;
    const Vector3 min{entity.boxMin.x - kPedNominalRadius, entity.boxMin.y - kPedNominalRadius,
                      entity.boxMin.z - kPedNominalRadius};
    const Vector3 max{entity.boxMax.x + kPedNominalRadius, entity.boxMax.y + kPedNominalRadius,
                      entity.boxMax.z + kPedNominalRadius};
    const Vector3 half{(max.x - min.x) * 0.5f, (max.y - min.y) * 0.5f, (max.z - min.z) * 0.5f};
    const auto flat = [](const Vector3& v) { return Vector2{v.x, v.y}; };
    const auto squared = [](Vector2 v) { return v.x * v.x + v.y * v.y; };
    const float weightX = 2.0f * half.x * squared(flat(m.right));
    const float weightY = 2.0f * half.y * squared(flat(m.forward));
    const float weightZ = 2.0f * half.z * squared(flat(m.up));
    // The axis that covers most ground is the box's length; the other two give its width.
    Vector3 principal, axisA, axisB;
    float extentP, extentA, extentB;
    if (weightY > weightX && weightY > weightZ) {
        principal = m.forward, extentP = half.y, axisA = m.right, extentA = half.x, axisB = m.up, extentB = half.z;
    } else if (weightX <= weightZ) {
        principal = m.up, extentP = half.z, axisA = m.right, extentA = half.x, axisB = m.forward, extentB = half.y;
    } else {
        principal = m.right, extentP = half.x, axisA = m.forward, extentA = half.y, axisB = m.up, extentB = half.z;
    }
    const Vector2 u = Normalized(flat(principal));
    const Vector2 v{u.y, -u.x};
    const float au = std::fabs(Dot(u, flat(axisA)) * extentA), av = std::fabs(Dot(v, flat(axisA)) * extentA);
    const float bu = std::fabs(Dot(u, flat(axisB)) * extentB), bv = std::fabs(Dot(v, flat(axisB)) * extentB);
    const float extentU = au + bu, extentV = av + bv;
    // The box's centre through the matrix (operator* 0x59C890).
    const Vector3 local{(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f, (min.z + max.z) * 0.5f};
    const Vector2 centre{m.up.x * local.z + m.forward.x * local.y + m.right.x * local.x + m.position.x,
                         m.up.y * local.z + m.right.y * local.x + m.forward.y * local.y + m.position.y};
    const Vector2 offsetU{u.x * extentU, u.y * extentU}, offsetV{v.x * extentV, v.y * extentV};
    const Vector2 a{centre.x + principal.x * extentP, centre.y + principal.y * extentP};
    const Vector2 b{centre.x - principal.x * extentP, centre.y - principal.y * extentP};
    corners[0] = {a.x + offsetU.x - offsetV.x, a.y + offsetU.y - offsetV.y, z};
    corners[1] = {b.x - offsetU.x - offsetV.x, b.y - offsetU.y - offsetV.y, z};
    corners[2] = {b.x - offsetU.x + offsetV.x, b.y - offsetU.y + offsetV.y, z};
    corners[3] = {a.x + offsetU.x + offsetV.x, a.y + offsetU.y + offsetV.y, z};
}

void ComputeEntityBoundingBoxPlanes(float z, const PedThreatState& entity, std::array<Vector3, 4>& normals,
                                    std::array<float, 4>& distances) {
    std::array<Vector3, 4> corners;
    ComputeEntityBoundingBoxCorners(z, entity, corners);
    // 0x5F1670: each side's edge, normalised, turned a quarter to the right.
    for (std::size_t i = 0; i < 4; ++i) {
        const Vector3& previous = corners[(i + 3) % 4];
        const Vector3& current = corners[i];
        float ex = current.x - previous.x, ey = current.y - previous.y, ez = current.z - previous.z;
        const float squared = ex * ex + ey * ey + ez * ez;
        if (squared > 0.0f) {
            const float inverse = 1.0f / std::sqrt(squared);
            ex *= inverse;
            ey *= inverse;
        } else {
            ex = 1.0f;
        }
        normals[i] = {ey, -ex, 0.0f};
        distances[i] = -(previous.z * normals[i].z + previous.y * normals[i].y + previous.x * normals[i].x);
    }
}

Vector3 ComputeMoveDirToAvoidEntity(const Vector3& ped, const PedThreatState& entity) {
    std::array<Vector3, 4> normals;
    std::array<float, 4> distances;
    ComputeEntityBoundingBoxPlanes(ped.z, entity, normals, distances);
    const auto side = [&](std::size_t i) {
        return normals[i].y * ped.y + normals[i].z * ped.z + normals[i].x * ped.x + distances[i];
    };
    // 0x5F378C: outside the left or the right side the ped keeps going that way; in front of
    // or behind the box it goes to the side it is nearer to (gta-reversed has this inverted).
    const float a = side(1);
    const float b = side(3);
    if (a > 0.0f) {
        return normals[1];
    }
    if (b > 0.0f) {
        return normals[3];
    }
    return a > b ? normals[1] : normals[3];
}

PedResponse ComputeShotFiredResponse(const PedReactionEvent& event, bool sourceExists) {
    PedResponse out;
    if (!sourceExists) {
        return out;
    }
    out.task = event.taskId;
    switch (event.taskId) {
    case ped_task::SmartFleeEntity: // 0x4BC88F
        out.kind = PedResponse::Kind::SmartFleeEntity;
        out.source = event.source;
        out.scream = true;
        out.safeDistance = 60.0f;
        out.time = 1000000;
        out.positionCheckPeriod = 1000;
        out.positionChangeTolerance = 1.0f;
        return out;
    case ped_task::None:
        return out;
    default:
        // CTaskSimpleDuck (415, 427), CTaskComplexCarDriveMissionFleeScene (726), the kill
        // tasks and CTaskComplexTurnToFaceEntityOrCoord.
        out.kind = PedResponse::Kind::NotPorted;
        return out;
    }
}

PedResponse ComputeGunAimedAtResponse(PedReactionEvent& event, const PedGunAimedAtInputs& in) {
    PedResponse out;
    if (in.pedIsPlayer) {
        return out;
    }
    // 0x4C2872: a ped that already flees keeps fleeing from whoever aims.
    if (in.activeTaskType == ped_task::FleeEntity || in.activeTaskType == ped_task::FleePoint) {
        out.kind = PedResponse::Kind::NotPorted; // CTaskComplexFleeEntity(aimedBy, false, ...)
        out.task = ped_task::FleeEntity;
        return out;
    }
    if (in.activeTaskType == ped_task::SmartFleeEntity || in.activeTaskType == ped_task::SmartFleePoint) {
        out.kind = PedResponse::Kind::SmartFleeEntity;
        out.task = ped_task::SmartFleeEntity;
        out.source = event.source;
        out.scream = false;
        return out;
    }
    // 0x4C291A: a random ped on foot with a gun of its own fights a player who is no friend.
    if (!in.createdByMission && !in.inVehicle && !in.meleeWeapon && in.sourceExists && in.sourceIsPlayer &&
        !in.friendlyWithSource) {
        event.taskId = ped_task::KillPedOnFoot;
    }
    out.task = event.taskId;
    switch (event.taskId) {
    case ped_task::None:
        out.kind = PedResponse::Kind::None;
        return out;
    case ped_task::Cower:
        out.kind = PedResponse::Kind::Cower;
        return out;
    case ped_task::HandsUp:
        out.kind = PedResponse::Kind::HandsUp;
        out.time = 5000;
        return out;
    case ped_task::ReactToGunAimedAt:
        out.kind = PedResponse::Kind::ReactToGunAimedAt;
        out.source = event.source;
        return out;
    default:
        out.kind = PedResponse::Kind::NotPorted;
        return out;
    }
}

PedResponse ComputeVehiclePotentialCollisionResponse(const PedReactionEvent& event, const PedThreatState* vehicle,
                                                     const PedRunOverInputs& in, CrtRandom& random) {
    PedResponse out;
    if (!vehicle || in.inVehicle) {
        return out;
    }
    const Matrix& m = vehicle->matrix;
    const Vector3& ped = in.pedPosition;
    std::array<Vector3, 4> corners;
    ComputeEntityBoundingBoxCorners(ped.z, *vehicle, corners);
    const Vector3 direction = ComputeMoveDirToAvoidEntity(ped, *vehicle);
    const float forwardSpeed = m.forward.z * vehicle->moveSpeed.z + m.forward.y * vehicle->moveSpeed.y +
                               m.forward.x * vehicle->moveSpeed.x;
    // The middle of the bumper the vehicle moves with.
    const Vector3 front{(corners[3].x + corners[0].x) * 0.5f, (corners[3].y + corners[0].y) * 0.5f,
                        (corners[3].z + corners[0].z) * 0.5f};
    const Vector3 back{(corners[2].x + corners[1].x) * 0.5f, (corners[2].y + corners[1].y) * 0.5f,
                       (corners[2].z + corners[1].z) * 0.5f};
    const Vector3& bumper = forwardSpeed > 0.0f ? front : back;
    const float dx = ped.x - bumper.x, dy = ped.y - bumper.y, dz = ped.z - bumper.z;
    const float ahead = dz * m.forward.z + dy * m.forward.y + dx * m.forward.x;
    const float side = dz * m.right.z + dy * m.right.y + dx * m.right.x;
    out.source = event.source;
    const auto headingToVehicle = [&] {
        return LimitRadianAngle(GetRadianAngleBetweenPoints(m.position.x, m.position.y, ped.x, ped.y));
    };
    if (std::fabs(ahead) < std::fabs(2.0f * forwardSpeed * 50.0f)) {
        // 0x4C0F52: the vehicle reaches the ped within two seconds.
        const float roll = RandomFloat(random, 0.0f, 1.0f);
        const float absSpeed = std::fabs(forwardSpeed);
        float chanceBack = 0.05f, chanceHorn = 0.1f, chanceFront = 0.2f, edge = 0.175f;
        if (!(absSpeed > 0.3f)) {
            if (!(absSpeed > 0.05f)) {
                out.source = {};
                return out; // too slow to bother
            }
            chanceBack = 0.02f, chanceHorn = 0.05f, chanceFront = 0.1f, edge = 0.7f;
        }
        out.direction = direction;
        if (in.vehicleInFront) {
            if (vehicle->boxMax.x - edge < std::fabs(side)) {
                // The ped is at the edge of the vehicle's width: a step aside, or a shaken fist.
                if (!(roll < chanceFront * 0.5f)) {
                    out.kind = PedResponse::Kind::EvasiveStep;
                    out.task = ped_task::ComplexEvasiveStep;
                    return out;
                }
                out.kind = PedResponse::Kind::ShakeFist;
                out.task = ped_task::ShakeFist;
                out.heading = headingToVehicle();
                out.setAimingRotation = true;
                return out;
            }
            if (roll < chanceFront) {
                out.kind = PedResponse::Kind::HandsUp;
                out.task = ped_task::HandsUp;
                out.time = 3000;
                out.heading = headingToVehicle();
                out.setAimingRotation = out.setCurrentRotation = true;
                return out;
            }
            out.kind = PedResponse::Kind::EvasiveDiveAndGetUp;
            out.task = ped_task::EvasiveDiveAndGetUp;
            return out;
        }
        // The vehicle comes from behind: most peds do not notice it without a horn.
        if (roll > chanceHorn && vehicle->hornCounter == 0) {
            out.source = {};
            return out;
        }
        if (roll > chanceBack) {
            out.kind = PedResponse::Kind::EvasiveStep;
            out.task = ped_task::ComplexEvasiveStep;
            return out;
        }
        out.kind = PedResponse::Kind::EvasiveDiveAndGetUp;
        out.task = ped_task::EvasiveDiveAndGetUp;
        return out;
    }
    // 0x4C1265: the horn of the player's vehicle at a random ped that is not answering one.
    if (vehicle->status != 0 || in.createdByMission || vehicle->hornCounter == 0 ||
        in.currentEventType == ped_event::PotentialGetRunOver) {
        out.source = {};
        return out;
    }
    const std::int32_t roll = RandomInt(random, 0, 1000);
    if (roll < 25 && !in.pedIsCop) {
        out.kind = PedResponse::Kind::NotPorted; // CTaskComplexFleeEntity(vehicle, false, ..., 750 + rand 0..500)
        out.task = ped_task::FleeEntity;
        out.time = RandomInt(random, 0, 500) + 750;
        return out;
    }
    if (roll < 100) {
        out.kind = PedResponse::Kind::FaceAndShakeFist;
        out.task = ped_task::Sequence;
        out.heading = headingToVehicle();
        return out;
    }
    if (roll < 200) {
        out.kind = PedResponse::Kind::AchieveHeading;
        out.task = ped_task::AchieveHeading;
        out.heading = headingToVehicle();
        return out;
    }
    out.source = {}; // below 400 the ped only looks at the vehicle (IK, not ported)
    return out;
}

}
