#pragma once

// CCarCtrl::FindAngleToWeaveThroughTraffic (0x4325C0) of gta_sa.exe 1.0 US and what it calls:
// the angle a car under driving style 2, 5 or 6 steers at instead of the angle to its target, so
// that it passes the vehicles, peds, lamp posts and traffic lights in its way. Read in the
// disassembly (gta-reversed has not reversed these functions); docs/notes/car-ai-missions.ru.md.

#include "Collision.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <vector>

namespace sa {

// A CVehicle of a CRepeatSector vehicle list (+0), as the weave reads it. The weaving car itself
// is one too.
struct WeaveVehicle {
    std::int32_t id{-1};               // unique among the vehicles and peds given
    Matrix matrix;                     // its CMatrix
    Vector3 moveSpeed{};               // CPhysical::m_vecMoveSpeed
    Vector3 boxMin{}, boxMax{};        // its model's CColModel bounding box
    // CEntity::GetBoundCentre (0x534250) and the bounding sphere radius: the centre is tested
    // against the scanned box, and the sphere around it (CPhysical::GetBoundRect, 0x5449B0) gives
    // the repeat sectors whose lists hold the vehicle.
    Vector3 boundCentre{};
    float boundRadius{};
    bool usesCollision{true};          // CEntity::m_bUsesCollision (+0x1C bit 0)
    bool partOfConvoy{};               // CVehicle::bPartOfConvoy (+0x42B bit 3)
    std::uint8_t mission{};            // CAutoPilot::m_nCarMission (+0x3BA)
    std::int32_t target{-1};           // the id of CAutoPilot::m_TargetEntity (+0x41C), -1 none
};

// A CPed of a ped list (+4).
struct WeavePed {
    std::int32_t id{-1};
    Vector3 position{};
    Vector3 boundCentre{};             // CEntity::GetBoundCentre, for the sectors only
    float boundRadius{};
    bool usesCollision{true};          // +0x1C bit 0
    std::int32_t contactEntity{-1};    // CPed::m_pContactEntity (+0x584): what it stands on
    std::int32_t attachedTo{-1};       // CPhysical::m_pAttachedTo (+0xFC)
};

// The models CCarCtrl::WeaveForObject (0x426BC0) steers around, with the offset of the pole from
// the object's origin. Any other model is passed by.
enum class WeaveObjectModel : std::uint8_t {
    Other,
    TrafficLights,                     // ModelIndices::MI_TRAFFICLIGHTS ("trafficlight1")
    SingleStreetLights1,               // MI_SINGLESTREETLIGHTS1 ("lamppost1")
    SingleStreetLights2,               // MI_SINGLESTREETLIGHTS2 ("lamppost2")
    SingleStreetLights3,               // MI_SINGLESTREETLIGHTS3 ("lamppost3")
    DoubleStreetLights,                // MI_DOUBLESTREETLIGHTS ("doublestreetlght1")
    SwaysInWind,                       // CBaseModelInfo::SwaysInWind (0x4212C0) of any other model
};

// A CObject of an object list (+8).
struct WeaveObject {
    std::int32_t id{-1};
    Matrix matrix;
    Vector3 boundCentre{};             // for the sectors only
    float boundRadius{};
    bool usesCollision{true};          // +0x1C bit 0
    WeaveObjectModel model{};
};

// The entities near the car. Within one repeat sector the lists are walked in the order given
// here (the exe's lists hold the entity linked last first).
struct WeaveWorld {
    std::vector<WeaveVehicle> vehicles;
    std::vector<WeavePed> peds;
    std::vector<WeaveObject> objects;
    std::int32_t playerPed{-1};        // CWorld::FindPlayerPed
    std::int32_t playerVehicle{-1};    // CWorld::FindPlayerVehicle(-1, false); -1 on foot
};

class SA_CORE_API CarWeave {
public:
    // CCarCtrl::FindAngleToWeaveThroughTraffic (0x4325C0): the angle to steer at. `ignore` is the
    // entity its caller passes (see IgnoredEntity), `factor` the last argument (1.0 from
    // SteerAICarWithPhysicsHeadingForTarget and SteerAICarTowardsPointInEscort).
    static float FindAngleToWeaveThroughTraffic(const WeaveVehicle& car, std::uint8_t drivingStyle,
                                                std::int32_t ignore, float angleToTarget, float heading,
                                                float factor, const WeaveWorld& world);
    // The entity SteerAICarWithPhysics_OnlyMission (0x436A90) hands SteerAICarWithPhysicsHeadingForTarget
    // for the mission, which that passes on: the player's vehicle for RAMPLAYER_CLOSE (3) and 44,
    // the target for 16, 53 and 55, none (-1) otherwise (the escorts and BlockTarget pass 0).
    static std::int32_t IgnoredEntity(std::uint8_t mission, std::int32_t target, std::int32_t playerVehicle);

    // The parts, exposed for the oracle. `lower` is the angle the car's own side turns down
    // (FindAngleToWeaveThroughTraffic's first pointer), `upper` the one it turns up.
    // CCarCtrl::WeaveForOtherCar (0x426350).
    static void WeaveForOtherCar(const WeaveVehicle& other, const WeaveVehicle& car, const WeaveWorld& world,
                                 float& lower, float& upper);
    // The ped weave (0x426970, unnamed in gta-reversed).
    static void WeaveForPed(const WeavePed& ped, const WeaveVehicle& car, const WeaveWorld& world, float& lower,
                            float& upper);
    // CCarCtrl::WeaveForObject (0x426BC0).
    static void WeaveForObject(const WeaveObject& object, const WeaveVehicle& car, float& lower, float& upper);
    // 0x421A50 (unnamed): whether the car, heading at `angle` at speed `speed`, runs into the other
    // car within 100 frames. p1..v4 are the four lines WeaveForOtherCar builds (two of each box);
    // `carNarrower` is the car's box max x below the other's.
    static bool TestMovingRects(float angle, const Vector3& p1, const Vector3& v1, const Vector3& p2,
                                const Vector3& v2, const Vector3& p3, const Vector3& v3, const Vector3& p4,
                                const Vector3& v4, float otherSpeedX, float otherSpeedY, float speed,
                                bool carNarrower);
    // CCollision::Test2DLineAgainst2DLine (0x4138D0): line 1 from (x1, y1) along (dx1, dy1)
    // against line 2 from (x2, y2) along (dx2, dy2).
    static bool Test2DLineAgainst2DLine(float x1, float y1, float dx1, float dy1, float x2, float y2, float dx2,
                                        float dy2);
};

}
