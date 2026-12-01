#pragma once

#include "AudioCollision.h"
#include "Collision.h"
#include "CollisionWorld.h"
#include "SaCoreExport.h"
#include "StepRate.h"
#include "SurfaceInfos.h"
#include "WaterLevel.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Walking-ped physics against the static world, ported from the gta_sa.exe 1.0 US
// disassembly (gta-reversed served as the map of names): the physics part of
// CPed::ProcessControl (0x5E8CD0), CPhysical::ProcessControl (0x5485E0),
// CPed::UpdatePosition (0x5E1B10), the tail of CPed::CalculateNewVelocity (0x5E4C50),
// CPhysical::ProcessCollision (0x54DFB0), CheckCollision (0x54D920),
// ProcessCollisionSectorList (0x54BA60), CPed::ProcessEntityCollision (0x5E2530),
// CPed::SpecialEntityPreCollisionStuff (0x5E3C30), CPhysical::ProcessShift (0x54DB10) /
// ProcessShiftSectorList (0x546670) and the collision and shift passes of CWorld::Process
// (0x5684A0). Buildings, CObjects, vehicles and the other peds of the world's ped lists collide;
// docs/notes/ped-physics.ru.md, ped-objects.ru.md, ped-vehicles.ru.md and
// ambient-ped-physics.ru.md list what is left out.
namespace sa {

// CEntity::m_nFlags (+0x1C) bits used here.
namespace PedEntityFlag {
constexpr std::uint32_t kUsesCollision = 0x1;
constexpr std::uint32_t kCollisionProcessed = 0x2;
constexpr std::uint32_t kIsStatic = 0x4;
constexpr std::uint32_t kHasContacted = 0x8;
constexpr std::uint32_t kIsStuck = 0x10;
constexpr std::uint32_t kIsInSafePosition = 0x20;
constexpr std::uint32_t kWasPostponed = 0x40;
constexpr std::uint32_t kIsVisible = 0x80;
constexpr std::uint32_t kRenderDamaged = 0x200;
constexpr std::uint32_t kHasHitWall = 0x1000;
constexpr std::uint32_t kIsStaticWaitingForCollision = 0x40000;
}

// CPhysical::m_nPhysicalFlags (+0x40) bits used here.
namespace PedPhysicalFlag {
constexpr std::uint32_t kApplyGravity = 0x2;
constexpr std::uint32_t kDisableCollisionForce = 0x4;
constexpr std::uint32_t kCollidable = 0x8;
constexpr std::uint32_t kDisableTurnForce = 0x10;
constexpr std::uint32_t kDisableMoveForce = 0x20;
constexpr std::uint32_t kInfiniteMass = 0x40;
constexpr std::uint32_t kDisableZ = 0x80;
constexpr std::uint32_t kSubmergedInWater = 0x100;
constexpr std::uint32_t kTouchingWater = 0x8000000;
constexpr std::uint32_t kOnSolidSurface = 0x200;
constexpr std::uint32_t kProcessCollisionEvenIfStationary = 0x800;
constexpr std::uint32_t kSkipLineCol = 0x1000;
constexpr std::uint32_t kDontApplySpeed = 0x2000;
constexpr std::uint32_t kProcessingShift = 0x8000;
constexpr std::uint32_t kForceHitReturnFalse = 0x10000;
constexpr std::uint32_t kDisableSimpleCollision = 0x20000;
constexpr std::uint32_t kExplosionProof = 0x800000;
constexpr std::uint32_t kDontCollideWithFlyers = 0x1000000;
constexpr std::uint32_t kCanBeCollidedWith = 0x10000000;
constexpr std::uint32_t kDoorHitEndStop = 0x40000000;
}

// CObject::m_nObjectFlags (+0x140) bits used here.
namespace PedObjectFlag {
constexpr std::uint32_t kIsExploded = 0x40;
constexpr std::uint32_t kIsLampPost = 0x100;
constexpr std::uint32_t kIsBroken = 0x400;
constexpr std::uint32_t kIsDoorMoving = 0x4000;
constexpr std::uint32_t kIsDoorOpen = 0x8000;
}

// CPed::m_nPedFlags .. m_nFourthPedFlags (+0x46C, +0x470, +0x474, +0x478) bits used here.
namespace PedFlag {
constexpr std::uint32_t kIsStanding = 0x1;            // [0]
constexpr std::uint32_t kWasStanding = 0x2;           // [0]
constexpr std::uint32_t kIsInTheAir = 0x200;          // [0]
constexpr std::uint32_t kInVehicle = 0x100;           // [0]
constexpr std::uint32_t kOnBoat = 0x2;                // [1]
constexpr std::uint32_t kHitSteepSlope = 0x20;        // [1]
constexpr std::uint32_t kHeadStuckInCollision = 0x200000;  // [1]
constexpr std::uint32_t kTestForBlockedPositions = 0x8000; // [2]: collide with ms_colModelPed2
// [2]: the front spheres of ms_colModelPed2 touched something (CPed::ProcessEntityCollision,
// 0x5E3264..0x5E329C); CPed::ProcessControl clears them after UpdatePosition (0x5E930C).
constexpr std::uint32_t kRightArmBlocked = 0x10000;
constexpr std::uint32_t kLeftArmBlocked = 0x20000;
constexpr std::uint32_t kDuckRightArmBlocked = 0x40000;
constexpr std::uint32_t kMidriffBlockedForJump = 0x80000;
constexpr std::uint32_t kIsDucking = 0x4000000;       // [0]
constexpr std::uint32_t kFallenDown = 0x100000;       // [2]
constexpr std::uint32_t kCheckColAboveHead = 0x100;   // [3]
constexpr std::uint32_t kPedHitWallLastFrame = 0x4000; // [3]
}

// The entity ids of peds. CollisionWorld entities (buildings, objects, vehicles) are >= 0; a ped
// of the world's ped lists (PedPhysicsWorld::PlacePed / AddPed) is named by a negative id in the
// collision records, m_pEntityIgnoredCollision and m_pContactEntity of other entities:
// kPedPhysicsPed for the world's own ped (PlacePed, ProcessWorldFrame), PedPhysicsPedId(slot) for
// the others (AddPed). -3 is taken by the vehicle port's id of the vehicle itself.
constexpr std::int32_t kPedPhysicsPed = -2;
constexpr std::int32_t kPedPhysicsPedBase = -16;
constexpr std::int32_t PedPhysicsPedId(std::int32_t slot) {
    return slot == 0 ? kPedPhysicsPed : kPedPhysicsPedBase - slot;
}
constexpr bool IsPedPhysicsPed(std::int32_t entity) {
    return entity == kPedPhysicsPed || entity < kPedPhysicsPedBase;
}
constexpr std::int32_t PedPhysicsPedSlot(std::int32_t entity) {
    return entity == kPedPhysicsPed ? 0 : kPedPhysicsPedBase - entity;
}

// The CPed / CPhysical fields the walking physics reads and writes, at the exe's widths.
// Entity references are CollisionWorld entity indices, -1 for none.
struct PedPhysicsState {
    Matrix matrix;                               // CPlaceable::m_matrix
    Vector3 moveSpeed{};                         // per 1/50 s (CTimer step units)
    Vector3 turnSpeed{};
    Vector3 frictionMoveSpeed{};
    Vector3 frictionTurnSpeed{};
    float mass{70.0f};
    float turnMass{100.0f};
    float airResistance{0.0057142856530845165f}; // 0x3BBB3EE7 from the CPed constructor
    float elasticity{0.05f};
    std::uint32_t entityFlags{PedEntityFlag::kUsesCollision};
    std::uint32_t physicalFlags{PedPhysicalFlag::kApplyGravity | PedPhysicalFlag::kDisableTurnForce |
                                PedPhysicalFlag::kCanBeCollidedWith};
    std::uint8_t status{0};                      // m_nStatus: 0 STATUS_PLAYER, 4 STATUS_ABANDONED
    std::array<std::uint32_t, 4> pedFlags{};     // m_nPedFlags .. m_nFourthPedFlags
    std::int32_t pedType{0};                     // 0 / 1 are players (CPed::IsPlayer)
    // CPed::ProcessEntityCollision (0x5E25D3): with bTestForBlockedPositions a player whose
    // active camera is MODE_AIMWEAPON and whose CTaskSimpleUseGun weapon aims with the arm is
    // turned to the camera's heading, atan2(-front.x, front.y), for the collision and back after
    // it. The host sets that heading each step; -1001 (any value <= -1000) when it does not apply.
    float blockedTestHeading{-1001.0f};
    // The id other entities name this ped by (see kPedPhysicsPed): PedPhysicsWorld::AddPed sets
    // it; a ped that is the only one of its world keeps kPedPhysicsPed.
    std::int32_t worldId{kPedPhysicsPed};
    std::int32_t pedState{1};                    // m_nPedState (0x37 skips CalculateNewVelocity)
    std::int32_t moveState{1};                   // m_nMoveState
    float currentRotation{};                     // m_fCurrentRotation, set by the host's turning
    float aimingRotation{};                      // m_fAimingRotation (+0x55C)
    float animMovingShiftX{}, animMovingShiftY{}; // m_vecAnimMovingShift (per step unit)
    float animMovingShiftLocalX{}, animMovingShiftLocalY{}; // only tested by the skip-physics test
    std::int32_t standingOnEntity{-1};           // +0x568: the CObject or vehicle under the ped's feet
    Vector3 standingOnOffset{};                  // +0x56C: ground point - that object's position
    Vector3 groundNormal{};                      // +0x578: last ground line normal
    float ceilingZ{99999.99f};                   // +0x588
    std::uint8_t contactSurface{};               // m_nContactSurface
    std::int32_t contactEntity{-1};              // m_pContactEntity
    // CPed::m_pVehicle (+0x58C): the vehicle the ped is in or last got out of (a CollisionWorld
    // vehicle entity). Collision with it is off while bKnockedOffBike (pedFlags[1] bit 31) is set,
    // and a landing on it does no damage.
    std::int32_t vehicle{-1};
    // CPhysical::m_pEntityIgnoredCollision (+0x128): the vehicle that knocked the ped down
    // (CPed::KillPedWithCar); the ped's collision skips it until the two no longer touch.
    std::int32_t entityIgnoredCollision{-1};
    // CEntity::m_nRandomSeed (+0x20): staggers the "still under the vehicle" test of a ped that
    // wants to get up (CTaskSimpleGetUp::StartAnim).
    std::uint16_t randomSeed{};
    // CPhysical collision record.
    std::uint32_t lastCollisionTime{};
    std::uint8_t numEntitiesCollided{};
    std::array<std::int32_t, 6> collidedEntities{-1, -1, -1, -1, -1, -1};
    float damageIntensity{};
    std::int32_t damageEntity{-1};
    std::uint16_t pieceType{};
    Vector3 lastCollisionImpactVelocity{};
    Vector3 lastCollisionPosn{};
    float movingSpeed{};                         // m_fMovingSpeed
    // CPedIntelligence::GetTaskClimb (0x601180): -1 while the simplest active task is not a
    // CTaskSimpleClimb, else its m_nHeightForPos. The climb task keeps it (PedClimb.h).
    std::int8_t climbTaskHeight{-1};
    std::int8_t bodyPartToRemove{-1};            // m_nBodypartToRemove (+0x754), CPed::RemoveBodyPart (RemoveBodyPart.h)
    // CPed health fields (CPed::CPed 0x5E8030; CPlayerPed sets m_fMaxHealth from its stats) and
    // what the damage response writes (PedDamage.h). The host's HUD reads health and armour.
    float health{100.0f};                        // m_fHealth (+0x540)
    float maxHealth{100.0f};                     // m_fMaxHealth (+0x544)
    std::uint8_t weaponShootingRate{40};        // CPed::CPed 0x5E8259, +0x719
    float armour{};                              // m_fArmour (+0x548)
    std::uint8_t lastWeaponDamage{0xFF};         // m_nLastWeaponDamage (+0x760), -1 for none
    std::int32_t lastDamageEntity{-1};           // m_pLastEntityDamage (+0x764)
    std::uint32_t lastDamageTime{};              // +0x768
    std::uint8_t bleedingTimer{};                // +0x72F
    std::uint32_t deathTime{};                   // m_nDeathTime (+0x750); a living ped's bloody footprint count
    // The water (PedBuoyancy.cpp, PedSwim.cpp): CPlayerPedData::m_fBreath (+0x44) and its
    // m_bRequireHandleBreath (+0x34 & 0x80); CPedIntelligence::GetTaskSwim() != nullptr and that
    // CTaskSimpleSwim's m_fSwimStopTime (+0x54), which ProcessBuoyancy writes.
    float breath{1150.0f};
    bool requireHandleBreath{};
    bool swimming{};
    float swimStopTime{};
    // CPhysical::m_fContactSurfaceBrightness (+0x12C): the lighting of the ground the ped last
    // landed on (PedContactSurfaceBrightness in EntityLighting.h); 1 from CPhysical::CPhysical.
    float contactSurfaceBrightness{1.0f};
    // RpAnimBlendClumpGetAssociation(clump, ANIM_ID_FALL_FALL) != nullptr, which the landing reads
    // (0x5E2FB9): PedIntelligence::Process sets it after the ped's tasks.
    bool fallFallAnimation{};

    bool IsStanding() const { return (pedFlags[0] & PedFlag::kIsStanding) != 0; }
    bool HitSteepSlope() const { return (pedFlags[1] & PedFlag::kHitSteepSlope) != 0; }
    bool HasHitWall() const { return (entityFlags & PedEntityFlag::kHasHitWall) != 0; }
};

// A row of data/object.dat as CObjectData::Initialise (0x5B5360) stores it (CObjectData,
// 0x50 bytes at 0xBB4A90); only the fields the collision code reads.
struct PedObjectInfo {
    float mass{99999.0f};
    float turnMass{99999.0f};
    float airResistance{0.99f};
    float elasticity{0.1f};
    float buoyancy{1599.9841f};
    float uprootLimit{};
    float colDamageMultiplier{1.0f};
    std::uint8_t colDamageEffect{};
    std::uint8_t specialColResponseCase{};
    std::uint8_t cameraAvoid{};
    std::uint8_t causesExplosion{};
    // The columns after the thirteenth (CObjectData::Initialise's sscanf): zero when missing.
    std::uint8_t fxType{};                       // +0x20: 0 none, 1 on a hit over 30, 2 when destroyed, 3 always
    Vector3 fxOffset{};                          // +0x24
    std::string fxName;                          // m_pFxSystem's blueprint (none when fxType is 0)
    float smashMultiplier{};                     // +0x34
    Vector3 breakVelocity{};                     // +0x38
    float breakVelocityRand{};                   // +0x44
    std::int32_t gunBreakMode{};                 // +0x48
    std::int32_t sparksOnImpact{};               // +0x4C
};

// The CObject fields the walking ped's collision reads and writes. A world object is a
// CollisionWorld::AddObject entity; dummies take part only after the host has turned them
// into objects, as CPopulation::ManageDummy does (docs/notes/ped-objects.ru.md).
struct PedPhysicsObject {
    std::uint32_t entityFlags{PedEntityFlag::kUsesCollision | PedEntityFlag::kIsStatic}; // +0x1C
    std::uint32_t physicalFlags{PedPhysicalFlag::kApplyGravity};                       // +0x40
    std::uint32_t objectFlags{};                 // +0x140
    std::uint8_t status{4};                      // m_nStatus
    std::int32_t modelId{-1};                    // m_nModelIndex (0x156: the grenade test)
    Vector3 moveSpeed{};
    Vector3 turnSpeed{};
    Vector3 frictionMoveSpeed{};
    Vector3 frictionTurnSpeed{};
    float mass{1.0f};
    float turnMass{1.0f};
    float airResistance{0.1f};
    float elasticity{};
    float buoyancy{};
    Vector3 centreOfMass{};
    std::uint8_t colDamageEffect{};              // +0x144
    std::uint8_t lastWeaponDamage{0xFF};         // m_nLastWeaponDamage (+0x148)
    float health{1000.0f};                       // m_fHealth (+0x154): CObject::Init
    float doorStartAngle{-1001.0f};              // +0x158
    PedObjectInfo info;                          // *m_pObjectInfo (+0x160)
    bool glass{};                                // CGlass::IsObjectGlass (the model's glass type)
    bool inMovingList{};                         // set by CPhysical::AddToMovingList when uprooted
    // CPhysical collision record, written when the ped touches the object.
    std::uint32_t lastCollisionTime{};
    std::uint8_t numEntitiesCollided{};
    std::array<std::int32_t, 6> collidedEntities{-1, -1, -1, -1, -1, -1};
    float damageIntensity{};
    std::int32_t damageEntity{-1};
    std::uint16_t pieceType{};
    Vector3 lastCollisionImpactVelocity{};
    Vector3 lastCollisionPosn{};
    // --- Fields of the object's own physics (ObjectPhysics*.cpp) ---
    float movingSpeed{};                         // m_fMovingSpeed (+0xD4)
    Vector3 averageMoveSpeed{};                  // m_vecForce (+0x74): CObject::ProcessControl's running average
    Vector3 averageTurnSpeed{};                  // m_vecTorque (+0x80)
    std::uint8_t fakePhysics{};                  // m_nFakePhysics (+0xB8): still frames before going static
    std::uint8_t objectType{1};                  // m_nObjectType (+0x13C): 1 OBJECT_GAME, 3 OBJECT_TEMPORARY
    std::int32_t entityIgnoredCollision{-1};     // m_pEntityIgnoredCollision (+0x128); kPedPhysicsPed for the ped
    // Model facts only the host knows (ModelIndices and model info flags); the oracle runs
    // with all of them false.
    bool animated{};                             // a clump model with bHasAnimBlend: never left static
    bool fireHydrant{};                          // MI_FIRE_HYDRANT
    bool parkingMeter{};                         // MI_PARKINGMETER / MI_PARKINGMETER2
    bool atomicModel{};                          // CBaseModelInfo::AsAtomicModelInfoPtr() != null
};

// The state CObject::CObject (via CPhysical::CPhysical), CObject::Init (0x59F840) and
// CObjectData::SetObjectData (0x5A2D00) give a new static object. info is null for a model
// without an object.dat row (m_nObjectInfoIndex -1). swaysInWind is the atomic model flag
// (IDE flag 0x1000 / 0x2000 family) that lowers the centre of mass; lampPost marks
// CObject::bIsLampPost (the lamp post and traffic light models, or swaysInWind).
SA_CORE_API PedPhysicsObject MakePedPhysicsObject(std::int32_t modelId, const PedObjectInfo* info,
                                                  const ColModel& model, bool swaysInWind = false,
                                                  bool lampPost = false);

// CVehicle::m_nVehicleType (+0x590) and m_nVehicleSubType (+0x594) values the ped's collision tests.
namespace PedVehicleType {
constexpr std::uint32_t kAutomobile = 0;
constexpr std::uint32_t kBoat = 5;
constexpr std::uint32_t kTrain = 6;
constexpr std::uint32_t kBike = 9;
constexpr std::uint32_t kBmx = 10;
}

// The CVehicle / CPhysical fields the walking ped's collision reads and writes for a vehicle of
// the CollisionWorld vehicle lists (CollisionWorld::AddVehicle). The host copies them from its
// vehicle physics (VehiclePhysicsState) before the ped's frame and takes the speeds, flags and
// records back after it (docs/notes/ped-vehicles.ru.md).
struct PedPhysicsVehicle {
    std::uint32_t entityFlags{PedEntityFlag::kUsesCollision};                          // +0x1C
    std::uint32_t physicalFlags{PedPhysicalFlag::kApplyGravity | PedPhysicalFlag::kCanBeCollidedWith}; // +0x40
    std::uint8_t status{4};                      // m_nStatus: 0 player, 2 simple, 3 physics, 4 abandoned, 5 wrecked
    std::uint32_t vehicleType{PedVehicleType::kAutomobile};    // m_nVehicleType (+0x590)
    std::uint32_t vehicleSubType{PedVehicleType::kAutomobile}; // m_nVehicleSubType (+0x594)
    std::int32_t modelId{-1};                    // m_nModelIndex (the RC models are ignored)
    Vector3 moveSpeed{};
    Vector3 turnSpeed{};
    Vector3 frictionMoveSpeed{};
    Vector3 frictionTurnSpeed{};
    float mass{1.0f};
    float turnMass{1.0f};
    float elasticity{0.05f};
    Vector3 centreOfMass{};
    float contactSurfaceBrightness{1.0f};        // +0x12C: a ped standing on the vehicle takes it
    std::int32_t entityIgnoredCollision{-1};     // m_pEntityIgnoredCollision (+0x128); kPedPhysicsPed for the ped
    // CPhysical collision record, written when the ped touches the vehicle.
    std::uint32_t lastCollisionTime{};
    std::uint8_t numEntitiesCollided{};
    std::array<std::int32_t, 6> collidedEntities{-1, -1, -1, -1, -1, -1};
    float damageIntensity{};
    std::int32_t damageEntity{-1};
    std::uint16_t pieceType{};
    Vector3 lastCollisionImpactVelocity{};
    Vector3 lastCollisionPosn{};
    bool inMovingList{};                         // CPhysical::AddToMovingList after a static vehicle was pushed
};

// CObject::ObjectDamage (0x5A0D90) calls the collision code makes; the damage itself
// (breaking, smashing, changing the model) is the host's.
// The damaging entity as ObjectDamage reads it (m_nType & 7, m_nModelIndex, the ped's
// bInVehicle and m_pVehicle); None is a null damager.
struct ObjectDamager {
    enum class Kind : std::uint8_t { None, Building, Vehicle, Ped, Object };
    Kind kind{Kind::None};
    std::int32_t modelId{-1};
    bool isPlayerPed{};              // == FindPlayerPed(-1)
    bool isPlayerVehicle{};          // == FindPlayerVehicle(-1, false); a null damager equals it
                                     // while the player has no vehicle
    bool pedInVehicle{};             // a ped's bInVehicle (m_nPedFlags 0x100)
    std::int32_t pedVehicleModel{-1}; // the model of a ped's m_pVehicle, -1 when it has none
};

// What ObjectDamage asks of the rest of the game, in its order. The object's own state (health,
// flags, speeds, m_nLastWeaponDamage) is already updated.
struct ObjectDamageResult {
    bool deleteRwObject{};       // the vtable's DeleteRwObject (+0x20): the model is redrawn,
                                 // damaged (bRenderDamaged) or not at all (invisible)
    bool removeFromMovingList{}; // CPhysical::RemoveFromMovingList (0x542860) before going static
    bool breakObject{};          // BreakManager_c::Add (0x59E9B0) with the values below
    bool breakJustFaces{};       //   its last argument
    Vector3 breakVelocity{};     //   CObjectInfo::m_vecBreakVelocity
    float breakVelocityRand{};   //   CObjectInfo::m_fBreakVelocityRand
    bool destroyed{};            // TryToExplode and CAudioEngine::ReportObjectDestruction ran
    bool explode{};              // TryToExplode set bIsExploded: CObject::Explode (0x5A1340)
    enum class Fx : std::uint8_t { None, AtOffset, AtOrigin };
    Fx fx{Fx::None};             // CObjectInfo::m_pFxSystem played at m_vFxOffset in the object's
                                 // frame, or at the fxOrigin point along fxDirection
};

struct PedObjectDamage {
    std::int32_t entity{-1};
    float intensity{};
    Vector3 point{};
    Vector3 direction{};
    std::uint8_t weapon{};
    std::int32_t damager{-1};        // the damaging entity: a ped's worldId, kVehiclePhysicsVehicle or an object
    bool applied{};                  // ObjectDamage ran (PedPhysicsWorld::objectDamager was set)
    ObjectDamageResult result;       // what it asked of the host
};

// CGlass::WindowRespondsToCollision (0x71BC40) calls: a walking ped pushed a glass object
// past its uproot limit.
struct PedWindowCollision {
    std::int32_t entity{-1};
    float intensity{};
    Vector3 point{};
    Vector3 speed{};
    bool unknown{};
};

// The CEventDamage that CPed::ProcessEntityCollision (0x5E2D06..0x5E3094) builds when a ped that was
// not standing lands on an entity: WEAPON_FALL (54) on PED_PIECE_TORSO (3) with the source entity,
// CTimer::m_snTimeInMilliseconds and the direction CPed::GetLocalDirection gives the speed. The exe
// then asks CEventDamage::AffectsPed, computes the damage response (health, death) and adds the
// event to the ped's event group; all of that is the host's (docs/notes/ped-fall.ru.md).
struct PedFallDamage {
    std::int32_t entity{-1};       // the entity landed on (CollisionWorld index)
    float damage{};                // the CPedDamageResponseCalculator amount
    std::uint8_t direction{2};     // 0 front, 1 left, 2 back, 3 right
    bool fallAnimation{};          // the 15-point event of a slow landing while FALL_FALL plays (0x5E2FB9)
    std::uint32_t timeInMilliseconds{};
    std::int32_t ped{kPedPhysicsPed}; // the ped that landed (PedPhysicsState::worldId)
};

// Effects of an uprooted object that the exe triggers itself (the host plays them):
// g_fx.TriggerWaterHydrant at a fire hydrant and CPickups::CreateSomeMoney at a parking meter.
struct PedObjectEffect {
    enum class Kind : std::uint8_t { WaterHydrant, Money };
    Kind kind{};
    std::int32_t entity{-1};
    Vector3 position{};
};

// One frame's inputs.
struct PedPhysicsFrameInput {
    float timeStep{1.0f};                // CTimer::ms_fTimeStep (1 = 1/50 s)
    // Not in the exe: this step as a share of a 30 FPS frame (docs/notes/sim-rate.ru.md).
    StepRate rate{};
    std::uint32_t timeInMilliseconds{};  // CTimer::m_snTimeInMilliseconds
    bool slowMotion{};                   // CTimer::bSlowMotionActive
    // World-space root displacement of the animations for this frame (metres): the value
    // CPed::CalculateNewVelocity writes to m_vecAnimMovingShift before its time-step division.
    float rootShiftX{}, rootShiftY{};
    bool calculateNewVelocity{true};     // false when the host does not run animations
    // Flags that ped tasks set every frame after CPed::ProcessControl clears them (where
    // CPedIntelligence::Process runs): bCheckColAboveHead and bFallenDown.
    bool checkColAboveHead{};
    bool fallenDown{};
    // bTestForBlockedPositions, which CTaskSimpleUseGun::ProcessPed sets (0x62A49E) after
    // ProcessControl cleared it (0x5E92CD), for a host that ran the ped's gun task before this
    // frame.
    bool testForBlockedPositions{};
    // The water: the head (CPed::GetTransformedBonePosition((0, 0, 0.1), BONE_HEAD) of the last
    // skinned pose) for the breath, CStats' lungs (AirInLungModifier) and CHEAT_INFINITE_OXYGEN.
    float headZ{};
    float airInLung{1150.0f};
    bool infiniteOxygen{};
};

// CPedIntelligence::Process (0x608260) and the head of CPed::CalculateNewVelocity (the turn and
// the world shift, 0x5E4C50..0x5E526E) run inside CPed::ProcessControl after the physical step
// (friction, gravity, air resistance) and before the shift is divided by the time step and
// CPed::UpdatePosition. A hook given to ProcessFrame runs there: ped tasks change the ped (a
// jump's launch force) and may set rootShiftX/Y, checkColAboveHead and fallenDown of the
// frame's input, which are read after it.
using PedIntelligenceHook = std::function<void(PedPhysicsState&, PedPhysicsFrameInput&)>;

// State that the exe keeps in globals and statics: CWorld::bSecondShift, the CWorld scan
// codes, the static CColPoint array at 0xB73710, the stack array of ProcessShiftSectorList
// and CTempColModels::ms_colModelPed1 (whose lines and bounds ProcessEntityCollision edits).
class SA_CORE_API PedPhysicsWorld {
public:
    PedPhysicsWorld(CollisionWorld& world, const SurfaceInfos& surfaces);

    // One CWorld::Process frame for the ped: CPed::ProcessControl's physics part (twice
    // when it is postponed behind the object it stands on), then the collision passes
    // (ProcessCollision until in a safe position, up to five times and a stuck pass) and
    // the two shift passes.
    void ProcessFrame(PedPhysicsState& ped, const PedPhysicsFrameInput& input);
    // The same frame with the ped's tasks run at CPedIntelligence::Process (see PedIntelligenceHook).
    void ProcessFrame(PedPhysicsState& ped, const PedPhysicsFrameInput& input, const PedIntelligenceHook& intelligence);

    // The stages of ProcessFrame, exposed for tests and finer host control.
    void ProcessControl(PedPhysicsState& ped, const PedPhysicsFrameInput& input);
    void ProcessControl(PedPhysicsState& ped, const PedPhysicsFrameInput& input, const PedIntelligenceHook& intelligence);
    void ProcessCollision(PedPhysicsState& ped);
    void ProcessShift(PedPhysicsState& ped);
    // The CWorld::Process collision passes of ProcessFrame alone (0x568743..0x5689CF), for a ped
    // that a vehicle's own pass took out of its safe position after the ped's frame
    // (CPhysical::UnsetIsInSafePosition, VehiclePhysicsWorld::ped).
    void ProcessCollisionPasses(PedPhysicsState& ped);
    // The same passes over several peds as CWorld::Process runs them over its moving list: each
    // pass goes over every ped (in the order given) before the next pass starts.
    void ProcessCollisionPasses(const std::vector<PedPhysicsState*>& peds);

    // CTempColModels::ms_colModelPed1 as CTempColModels::Initialise builds it (0x5BAB5C).
    static ColModel MakePedColModel();
    // CTempColModels::ms_colModelPed2 (0x968E20, built at 0x5BACC6..0x5BAF5A): ms_colModelPed1's
    // three spheres and six in front of the ped whose pieces name what is blocked (arms 6 and 5,
    // the ducking right arm 8, the midriff 4).
    static ColModel MakePedColModel2();

    CollisionWorld& World() { return world_; }
    const SurfaceInfos& Surfaces() const { return surfaces_; }
    ColModel& PedColModel() { return pedCol_; }
    ColModel& PedColModel2() { return pedCol2_; }

    // The CObject state of a CollisionWorld object entity. An object without a state set
    // here is a fixed object (MakePedPhysicsObject without object.dat data).
    void SetObject(std::int32_t entity, const PedPhysicsObject& object);
    PedPhysicsObject& Object(std::int32_t entity);
    // The CVehicle state of a CollisionWorld vehicle entity (CollisionWorld::AddVehicle). A vehicle
    // without a state set here has PedPhysicsVehicle's defaults.
    void SetVehicle(std::int32_t entity, const PedPhysicsVehicle& vehicle);
    PedPhysicsVehicle& Vehicle(std::int32_t entity);

    // CPedIntelligence::ProcessFirst (0x6073A0), which CPed::ProcessControl calls (0x5E91A4) after
    // the postponed test and before the physical step clears the collision record: the collision
    // event scanner (CarHitsPed.h). Not called when empty.
    std::function<void(PedPhysicsState&)> processFirst;
    bool secondShift{};                       // CWorld::bSecondShift
    bool noMoreCollisionTorque{};             // CWorld::bNoMoreCollisionTorque
    bool forceProcessControl{};               // CWorld::bForceProcessControl (0xB7CD6E)
    std::array<ColPoint, 32> colPoints{};     // 0xB73710
    std::array<ColPoint, 32> shiftColPoints{}; // ProcessShiftSectorList's uninitialised stack array
    float timeStep{1.0f};                     // CTimer::ms_fTimeStep while a frame runs
    StepRate stepRate{};                      // not in the exe: docs/notes/sim-rate.ru.md
    float dnBalance{1.0f};                    // CCustomBuildingDNPipeline::m_fDNBalanceParam (0x8D12C0)
    std::uint32_t timeInMilliseconds{};
    std::vector<PedObjectDamage> objectDamage; // appended to; the host clears it
    // Set by the host: CObject::ObjectDamage then runs where the collision code calls it
    // (ReportObjectDamage, ObjectDamage.h) with the damager this returns for the event's id.
    std::function<ObjectDamager(std::int32_t damager)> objectDamager;
    std::uint16_t imyShashWallModel{0xFFFF};   // ModelIndices::MI_IMY_SHASH_WALL
    std::vector<PedWindowCollision> windowCollisions; // appended to; the host clears it
    // CAudioEngine::ReportCollision of the two-body responses (AudioCollision.h), appended to
    // while reportCollisionAudio is set; the host plays and clears them.
    bool reportCollisionAudio{};
    std::vector<AudioCollisionReport> collisionAudio;
    std::uint32_t propertyDamage{};           // uprooted objects (havoc +2 and a stat each)
    // Responses the exe has that are not ported (docs/notes/ped-objects.ru.md,
    // objects-move.ru.md): the snooker table walls, simple-status objects, trains, a vehicle's
    // UnsetIsInSafePosition.
    std::uint32_t unportedSoftCollisions{};
    std::uint32_t unportedResponses{};
    // CCarCtrl::SwitchVehicleToRealPhysics (0x423FC0) calls: a STATUS_SIMPLE vehicle the ped
    // touched became STATUS_PHYSICS (ProcessCollisionSectorList 0x54C91B); appended to, the host clears it.
    std::vector<std::int32_t> vehiclesToRealPhysics;
    // Landing damage events (PedFallDamage) of every ped, appended to; the host clears it.
    std::vector<PedFallDamage> fallDamage;

    // --- Water (PedBuoyancy.cpp): CPed::ProcessBuoyancy runs in ProcessControl when water is set ---
    const WaterLevel* water{};                // CWaterLevel; nullptr: no water
    WaterWaveInputs waterWaves;               // CTimer and CWeather values the waves read
    float buoyancyWaterLevel{};               // mod_Buoyancy.m_fWaterLevel (0xC1C8F4), kept between peds
    std::vector<float> inWaterEvents;         // CEventInWater(acceleration) added to the ped's group
    std::vector<std::int32_t> drowningDamage; // CWeapon::GenerateDamageEvent(WEAPON_DROWNING) amounts
    // CTaskSimpleGetUp::StartAnim (0x67C8A9): WEAPON_RUNOVERBYCAR damage of a ped that lies stuck
    // under the vehicle that knocked it down; PedIntelligence turns the amounts into events.
    std::vector<float> stuckUnderCarDamage;
    bool waterSplash{};                       // g_fx.TriggerWaterSplash (the host's; it clears it)

    // --- The world step with moving objects (ObjectPhysicsWorld.cpp, docs/notes/objects-move.ru.md) ---

    // CPhysical::Add (0x544A30) for the world's own ped (kPedPhysicsPed): puts it at the head of
    // the CRepeatSector ped lists (+4) over CPhysical::GetBoundRect, where moving objects,
    // vehicles and other peds find it, and at the tail of the moving list (the ped exists before
    // anything is knocked loose). ProcessWorldFrame does this on its first call. The world keeps
    // the address of the state, so the state must stay where it is while it is in the world.
    void PlacePed(PedPhysicsState& ped);
    // CWorld::Add of another ped: the same lists under an id of its own (PedPhysicsPedId), which
    // the call writes to ped.worldId and returns. Such peds are not in the moving list: the host
    // steps each with ProcessFrame (docs/notes/ambient-ped-physics.ru.md). The world keeps the
    // address of the state. Adding a ped that is already in the world only relinks it.
    std::int32_t AddPed(PedPhysicsState& ped);
    // CWorld::Remove of a ped added with AddPed or PlacePed: it leaves the ped lists, and every
    // ped, object and vehicle state of this world that names it (records, ignored and contact
    // entities, the entity stood on) forgets it, as CEntity::CleanUpOldReference does for a
    // deleted entity.
    void RemovePed(PedPhysicsState& ped);
    // The ped of an id, or null when that id names no ped of the world.
    PedPhysicsState* PedAt(std::int32_t entity);
    bool PedInWorld(const PedPhysicsState& ped) const;
    // The CRepeatSector ped list (+4) of a sector as ped ids, head last (iterate in reverse).
    const std::vector<std::int32_t>& RepeatSectorPeds(std::int32_t sectorX, std::int32_t sectorY) const;
    // CEntity::m_nScanCode of a ped for this world's walks.
    std::uint16_t& PedScanCode(std::int32_t entity);
    // Every ped of the world, in slot order (for hosts that sweep them).
    std::vector<PedPhysicsState*> Peds();
    // CPhysical::AddToMovingList (0x542800): an object that should move from the start (a
    // dropped or thrown object). Uprooting adds objects by itself.
    void AddToMovingList(std::int32_t entity);
    // CPhysical::RemoveFromMovingList, as CWorld::Remove of an object does it.
    void RemoveFromMovingList(std::int32_t entity);
    // CWorld::Remove / CWorld::Add of the world's own ped when it gets into and out of a vehicle:
    // a removed ped is in no list, so ProcessWorldFrame steps the objects alone (the ped state
    // passed to it is not touched); ReturnPed puts it back at its matrix.
    void RemovePed();
    void ReturnPed(PedPhysicsState& ped);
    bool PedRemoved() const { return pedRemoved_; }
    // CWorld::Process (0x5684A0) over the moving list (CWorld::ms_listMovingEntityPtrs), the
    // ped and every object that moves, head first: ProcessControl of each (CPed / CObject),
    // the postponed ones again, then the collision passes and the two shift passes, each pass
    // over the whole list. Objects come to rest (SetIsStatic) and leave the list by themselves.
    void ProcessWorldFrame(PedPhysicsState& ped, const PedPhysicsFrameInput& input,
                           const PedIntelligenceHook& intelligence = {});
    // The moving list, head first; kPedPhysicsPed stands for the world's own ped.
    std::vector<std::int32_t> MovingList() const;
    // The object's matrix (CollisionWorld keeps it); read it each frame to draw moving objects.
    const Matrix& ObjectMatrix(std::int32_t entity) const;

    // The CObject stages, exposed for tests (ProcessWorldFrame calls them in order).
    void ProcessObjectControl(std::int32_t entity);
    void ProcessObjectCollision(std::int32_t entity);
    void ProcessObjectShift(std::int32_t entity);

    std::vector<PedObjectEffect> objectEffects; // appended to; the host clears it
    // The ped's CPhysical::RemoveAndAdd (0x542560): a ped of the world leaves its ped lists and
    // goes to the head of the lists over the sectors of its CPhysical::GetBoundRect, y outer,
    // x inner. Nothing happens for a ped that is not in the world.
    void PedRemoveAndAdd(const PedPhysicsState& ped);

private:
    friend struct PedPhysicsAccess;
    struct PedSlot {
        PedPhysicsState* state{};             // null: the slot is free
        std::uint16_t scanCode{};             // CEntity::m_nScanCode
    };
    void RegisterPed(PedPhysicsState& ped, std::int32_t slot);
    void UnlinkPed(std::int32_t entity);
    std::vector<PedSlot> peds_ = std::vector<PedSlot>(1);  // slot 0: the world's own ped
    std::vector<std::vector<std::int32_t>> pedSectors_ = std::vector<std::vector<std::int32_t>>(16 * 16);
    bool pedRemoved_{};
    std::vector<std::int32_t> moving_;  // head first

    CollisionWorld& world_;
    const SurfaceInfos& surfaces_;
    ColModel pedCol_;
    ColModel pedCol2_;
    std::array<ColLine, 2> pedLines_{};
    std::uint16_t scanCode_{};
    std::vector<std::uint16_t> scanCodes_;
    std::vector<PedPhysicsObject> objects_;
    std::vector<bool> hasObject_;
    std::vector<PedPhysicsVehicle> vehicles_;
};

// CStats::GetFatAndMuscleModifier (0x559AF0): STAT_MOD_AIR_IN_LUNG (0x559DE4, from STAT_AIR_IN_LUNG
// and STAT_STAMINA) and STAT_MOD_MAX_HEALTH (0x559E05, from STAT_MAX_HEALTH, 569 at a new game).
SA_CORE_API float AirInLungModifier(std::int32_t lungCapacity, float stamina);
SA_CORE_API float MaxHealthModifier(float maxHealthStat);
// CPlayerPed::HandlePlayerBreath (0x60A8D0): the breath runs out under water, then drowning damage
// (world.drowningDamage) follows; out of it the breath refills.
SA_CORE_API void HandlePlayerBreath(PedPhysicsState& ped, PedPhysicsWorld& world, float timeStep, bool decrease,
                                    float multiplier, float airInLung, bool infiniteOxygen);
// CPlayerPed::ResetPlayerBreath (0x60A8A0): full lungs (GetFatAndMuscleModifier(STAT_MOD_AIR_IN_LUNG))
// and m_bRequireHandleBreath cleared; CAutomobile::ProcessControl calls it as the car goes under.
SA_CORE_API void ResetPlayerBreath(PedPhysicsState& ped, float airInLung);
// The start of CPlayerPed::ProcessControl (0x60EA90): the breath comes back by 2 * ts unless
// HandlePlayerBreath ran since the last call, then m_bRequireHandleBreath is set again. The
// world's ProcessControl does this for the ped on foot; a host calls it for a player whose
// ProcessControl runs while the ped is out of the world (in a vehicle).
SA_CORE_API void RefillPlayerBreath(PedPhysicsState& ped, float timeStep, float airInLung);

// CPhysical::TestCollision(applySpeed) (0x54DEC0) of a ped (vtable +0x34): whether it would
// collide with the world where it stands; its matrix and collision flag are restored.
SA_CORE_API bool TestPedCollision(PedPhysicsWorld& world, PedPhysicsState& ped, bool applySpeed);

// CMatrix::Reorthogonalise (0x59B6A0) and SetRotateZOnly (0x59B020, position kept).
SA_CORE_API void Reorthogonalise(Matrix& m);
SA_CORE_API void SetRotateZOnly(Matrix& m, float heading);

}
