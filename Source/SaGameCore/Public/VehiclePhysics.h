#pragma once

#include "AudioCollision.h"
#include "Collision.h"
#include "CollisionWorld.h"
#include "HandlingData.h"
#include "SaCoreExport.h"
#include "StepRate.h"
#include "SurfaceInfos.h"
#include "WaterLevel.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

// Automobile physics driven by the player against the static world, ported from the
// gta_sa.exe 1.0 US disassembly (gta-reversed served as the map of names): the physics part
// of CAutomobile::ProcessControl (0x6B1880) with ProcessAI (0x6B4800, player branch),
// ProcessControlInputs (0x6AD690), ProcessSuspension (0x6AFB10), ProcessCarWheelPair
// (0x6A4EC0), CVehicle::ProcessWheel (0x6D6C00), cTransmission::CalculateDriveAcceleration
// (0x6D05E0), DoSoftGroundResistance (0x6A4AF0), CPhysical::ProcessControl (0x5485E0);
// CAutomobile::ProcessEntityCollision (0x6ACE70) and the CPhysical collision and shift passes
// of CWorld::Process against buildings; the physics part of CAutomobile::PreRender (0x6AAB50:
// DoBurstAndSoftGroundRatios, wheel positions and the rotation of the wheels on the ground).
// docs/notes/vehicle-physics.ru.md lists what is left out.
namespace sa {

class PlayerMoveAnims;

// The player riding a BMX: the CPlayerPed sprint routines CBmx::ProcessAI (0x6C1470) calls with
// SPRINT_BMX and the CPlayerPedData fields it reads and writes (the host's PlayerControl).
class BmxRider {
public:
    virtual ~BmxRider() = default;
    virtual float ControlButtonSprint() = 0;               // CPlayerPed::ControlButtonSprint (0x60A610)
    virtual float GetButtonSprintResults() = 0;            // CPlayerPed::GetButtonSprintResults (0x60A820)
    virtual void HandleSprintEnergy(bool sprint, float rate) = 0; // CPlayerPed::HandleSprintEnergy (0x60A550)
    virtual float TimeCanRun() = 0;                        // CPlayerPedData::m_fTimeCanRun (+0x18)
    virtual void SetMoveSpeed(float value) = 0;            // CPlayerPedData::m_fMoveSpeed (+0x1C)
    virtual float MoveSpeed() = 0;
};

// CEntity::m_nFlags (+0x1C), CPhysical::m_nPhysicalFlags (+0x40) and CVehicle flag bits used here.
namespace VehicleEntityFlag {
constexpr std::uint32_t kUsesCollision = 0x1;
constexpr std::uint32_t kCollisionProcessed = 0x2;
constexpr std::uint32_t kIsStatic = 0x4;
constexpr std::uint32_t kHasContacted = 0x8;
constexpr std::uint32_t kIsStuck = 0x10;
constexpr std::uint32_t kIsInSafePosition = 0x20;
constexpr std::uint32_t kWasPostponed = 0x40;
constexpr std::uint32_t kHasHitWall = 0x1000;
}

namespace VehiclePhysicalFlag {
constexpr std::uint32_t kMakeMassTwiceAsBig = 0x1;
constexpr std::uint32_t kApplyGravity = 0x2;
constexpr std::uint32_t kDisableCollisionForce = 0x4;
constexpr std::uint32_t kCollidable = 0x8;
constexpr std::uint32_t kDisableTurnForce = 0x10;
constexpr std::uint32_t kDisableMoveForce = 0x20;
constexpr std::uint32_t kInfiniteMass = 0x40;
constexpr std::uint32_t kDisableZ = 0x80;
constexpr std::uint32_t kSubmergedInWater = 0x100;
constexpr std::uint32_t kOnSolidSurface = 0x200;
constexpr std::uint32_t kProcessCollisionEvenIfStationary = 0x800;
constexpr std::uint32_t kSkipLineCol = 0x1000;
constexpr std::uint32_t kDontApplySpeed = 0x2000;
constexpr std::uint32_t kProcessingShift = 0x8000;
constexpr std::uint32_t kForceHitReturnFalse = 0x10000;
constexpr std::uint32_t kDisableSimpleCollision = 0x20000;
constexpr std::uint32_t kDontCollideWithFlyers = 0x1000000;
constexpr std::uint32_t kAddMovingCollisionSpeed = 0x4000000;
constexpr std::uint32_t kTouchingWater = 0x8000000;
constexpr std::uint32_t kCanBeCollidedWith = 0x10000000;
}

// CVehicle::m_nVehicleUpperFlags (+0x428) and m_nVehicleLowerFlags (+0x42C).
namespace VehicleFlag {
constexpr std::uint32_t kEngineOn = 0x10;
constexpr std::uint32_t kIsHandbrakeOn = 0x20;
constexpr std::uint32_t kIsBus = 0x200;
constexpr std::uint32_t kTakeLessDamage = 0x8000;
constexpr std::uint32_t kComedyControls = 0x1000;
constexpr std::uint32_t kWarnedPeds = 0x2000;
constexpr std::uint32_t kVehicleColProcessed = 0x1000000;
constexpr std::uint32_t kAudioChangingGear = 0x20000000;
constexpr std::uint32_t kIsDrowning = 0x40000000;
// Lower word.
constexpr std::uint32_t kRestingOnPhysical = 0x2;
constexpr std::uint32_t kDriverLastFrame = 0x20;
constexpr std::uint32_t kEngineBroken = 0x200;
constexpr std::uint32_t kSirenOrAlarm = 0x8000;
}

// CBoat's own fields (+0x5A0..), with what the boat asks the host to do this frame.
struct BoatPhysicsState {
    BoatHandling handling{};                   // *m_BoatHandling
    float engineSpeed{};                       // m_EngineSpeed (+0x5A4): the propeller speed
    // m_nBoatFlags (+0x5AC): 1 bBoatInWater, 2 bBoatEngineInWater, 4 bLockedToXY.
    std::uint8_t flags{0x07};
    float lockedHeading{-9999.99f};            // m_LockedHeading (+0x5FC): the exe's -10000 (0xC61C3FF6)
    float prevVolume{7.0f};                    // m_PrevVolume (+0x640): last water immersion
    Vector3 buoyancyForce{};                   // m_fxBuoyancyForce (+0x630)
    // Host requests of the frame: AE_BOAT_HIT_WAVE with this volume (0: none), AddWakePoint at
    // the position, and CPlayerPed::HandlePlayerBreath for a driver under a capsized boat.
    float hitWaveVolume{};
    bool addWakePoint{};
    bool driverDrowning{};
};

// What CAutomobile::ProcessBuoyancy (0x6A8C00) and CAutomobile::ProcessControl (0x6B21D6) do
// to the vehicle's occupants this frame (VehicleBuoyancy.cpp). The core holds no peds: the host
// applies it to the driver (m_pDriver) and to every passenger seat up to m_nMaxPassengers, each
// as VehicleWaterOccupantAction says. Cleared at the start of every ProcessControl.
struct VehicleWaterOccupants {
    // The drowning branch ran: each occupant gets bTouchingWater (ped +0x40 |= 0x8000000), then
    // its action.
    bool inWater{};
    // A quad (subtype 2) with no wheel on the ground: CEventKnockOffBike instead of the damage.
    bool knockOff{};
    // bSubmergedInWater was set this frame and not before (0x6B21D6): CPlayerPed::ResetPlayerBreath
    // of the driver when it is a player, otherwise of every passenger that is a player.
    bool resetBreath{};
    // A plane (subtype 4) falling faster than 1 into the water: BlowUpCar(this, false)
    // (vtable +0xA4), the host's.
    bool blowUp{};
    // The occupants are safe from the water: CAutomobile::m_nAutomobileFlags bWaterTight
    // (+0x868 & 4) for those who are not players.
    bool WaterTight(std::uint8_t autoFlags) const { return (autoFlags & 4) != 0; }
};

// One occupant's part of VehicleWaterOccupants (0x6A90DE for the driver, 0x6A9306 for the passengers).
enum class VehicleWaterOccupantAction : std::uint8_t {
    None,              // not in the water, or a non-player in a water-tight vehicle (touched only)
    Breath,            // CPlayerPed::HandlePlayerBreath(true, 1.0)
    Damage,            // CEventDamage(the vehicle, now, WEAPON_DROWNING, PED_PIECE_TORSO) of CTimer::ms_fTimeStep
    KnockOff,          // CEventKnockOffBike(the vehicle, -moveSpeed normalised, |moveSpeed| * mass, WEAPON_DROWNING)
    KnockOffAndBreath, // the same for a player, then HandlePlayerBreath(true, 1.0)
};
SA_CORE_API VehicleWaterOccupantAction VehicleWaterOccupant(const VehicleWaterOccupants& water, bool player,
                                                            bool waterTight);

// A particle of cBuoyancy::AddSplashParticles (0x6C34E0) for a vehicle: g_fx.m_WaterSplash's
// AddParticle(position, velocity, 0, FxPrtMult_c(1, 1, 1, 0.1, size, 1, life), -1, 1.2, 0.6, 0),
// size 0.5 and life 0.2 (halved for a reduced splash, which vehicles never ask for).
struct WaterSplashParticle {
    Vector3 position{}, velocity{};
    float size{0.5f}, life{0.2f};
};

// The host's data of one vehicle model (vehicles/<name>.glb, format.md section 7).
struct VehicleModelSetup {
    ColModel collision;                        // the compiled collision without lines (section 11)
    // CVehicleModelInfo::GetWheelPosn: the local positions of wheel_lf_dummy, wheel_lb_dummy,
    // wheel_rf_dummy and wheel_rb_dummy (front left, rear left, front right, rear right).
    std::array<Vector3, 4> wheelPositions{};
    float wheelSizeFront{1.0f};                // the data's wheels.scaleFront (IDE wheel scale)
    float wheelSizeRear{1.0f};
    std::int32_t modelId{-1};                  // the vanilla model id (legacyId)
};

// CVehicle::m_nVehicleSubType of the ported vehicle classes.
enum class VehicleKind : std::uint8_t {
    Automobile,                                // CAutomobile (VEHICLE_TYPE_AUTOMOBILE)
    Bike,                                      // CBike (VEHICLE_TYPE_BIKE, 9)
    Bmx,                                       // CBmx (VEHICLE_TYPE_BMX, 10)
    Boat,                                      // CBoat (VEHICLE_TYPE_BOAT, 5; BoatPhysics.cpp)
    Heli,
    Plane,                                     // CPlane (subtype 4)
};

// CBike (0x814 bytes) and CBmx (0x838) fields beyond what VehiclePhysicsState already holds.
// The CBike arrays of the suspension lines and wheels live in VehiclePhysicsState: lines 0 and 1
// belong to the front wheel, 2 and 3 to the rear (m_aWheelColPoints = wheelColPoint,
// m_aWheelRatios = wheelsSuspensionCompression, m_aRatioHistory = wheelsSuspensionCompressionPrev,
// m_WheelCounts = wheelCounts, m_fSuspensionLength = suspensionSpringLength, m_fLineLength =
// suspensionLineLength), wheel 0 is the front and 1 the rear (m_aWheelPitchAngles =
// wheelRotation, m_aWheelAngularVelocity = wheelSpeed, m_aWheelSuspensionHeights =
// wheelPosition, m_aWheelSkidmarkType = wheelSkidmarkType, the muddy flags =
// wheelSkidmarkMuddy, m_WheelStates = wheelStates, m_nWheelStatus = wheelStatus).
struct BikeFields {
    BikeHandling handling{};                   // *m_BikeHandling (+0x63C)
    // CRideAnimData (+0x640).
    std::int32_t animGroup{};
    float barSteerAngle{};                     // +0x644: the steering the wheels get
    float leanAngle{};                         // +0x648
    float desiredLeanAngle{};                  // +0x64C
    float leanForward{};                       // +0x650: the rider's lean, -1 back .. 1 forward
    float animLeanLeft{};                      // +0x654
    float animLeanForward{};                   // +0x658
    std::uint8_t flags{};                      // +0x614: 0x8 picked up, 0x10 on the side stand, 0x20 player boost
    Vector3 averageGroundNormal{};             // +0x618
    Vector3 groundRight{};                     // +0x624
    Vector3 oldSpeedForPlayback{};             // +0x630
    std::array<float, 2> wheelOriginalHeights{}; // +0x768
    float heightAboveRoad{};                   // +0x790
    float extraTractionMultiplier{1.0f};       // +0x794
    float swingArmLength{};                    // +0x798
    float forkYOffset{}, forkZOffset{};        // +0x79C, +0x7A0
    float steerAngleTan{};                     // +0x7A4: tan of the model's bike steer angle
    std::uint16_t brakesOn{};                  // +0x7A8: the burnout of gas and brake together
    float brakingSlide{};                      // +0x7B0
    std::uint8_t testPedCollision{};           // +0x7B6
    float blowUpTimer{};                       // +0x7BC
    float gasPedalAudioRevs{};                 // +0x808
    // CBmx.
    float controlJump{};                       // +0x814
    float controlPedaling{};                   // +0x818
    float sprintLeanAngle{};                   // +0x81C
    float crankAngle{};                        // +0x820
    float pedalAngleLeft{}, pedalAngleRight{}; // +0x824, +0x828
    float midWheelDistanceY{}, midWheelFractionY{}; // +0x82C, +0x830
    bool freewheeling{};                       // +0x834
    // The bunny hop animation's finish callback (CBmx::LaunchBunnyHopCB) is set: the host calls
    // VehiclePhysicsWorld::LaunchBunnyHop when the animation ends.
    bool bunnyHopCallbackSet{};
    // CVehicle::m_pDriver is set (the rider's spheres collide, see testPedCollision) and the
    // model's front seat dummy (CVehicleModelInfo::m_pVehicleStruc, ped_frontseat).
    bool hasRider{true};
    Vector3 frontSeat{};
};

// Player-helicopter state; the host supplies its flying handling.
struct HeliPhysicsState {
    FlyingHandling handling;
    float rotorSpeed{}, rotorAngle{}, tailRotorAngle{};
    float lateral{}, pitch{}, roll{}, throttle{};
    // CVehicle::m_nLastControlInput (0xC1CC04, a static of every vehicle in the exe; only the
    // player's helicopter here): 2 while the mouse flies, 0 after a stick did.
    std::int32_t lastControlInput{};
};

// CPlane flight fields; landingGear uses the native signed transition encoding:
// 0 down, (0,1) retracting, 1 up, (-1,0) extending.
struct PlanePhysicsState {
    FlyingHandling handling{};
    float lateral{}, pitch{}, roll{}, throttle{}; // +988..994
    float propSpeed{}, propAngle{};              // +9C4, +9C8
    float landingGear{};                         // +9CC
    std::uint32_t stallCounter{};                // +9A0, reset after ProcessControl
    std::uint16_t stallWarningTime{};            // audio +1B4, copied before resetting the counter
};

// What CQuadBike (0x6CE370) adds to CAutomobile for its control: the bike handling row of the
// model's handling id (m_pHandling, +0x988) and the two CRideAnimData fields (+0x98C) its
// ProcessControlInputs and ProcessAI keep. docs/notes/quad-bike.ru.md.
struct QuadBikeFields {
    BikeHandling handling{};                   // *m_pHandling (+0x988)
    float animLean{};                          // m_rideAnimData.m_fAnimLean (+0x994)
    float leanInput{};                         // m_rideAnimData +0x10 (+0x99C): the rider leans forward (> 0) or back, -1..1
};

// CAutomobile / CVehicle / CPhysical fields at the executable's widths.
// Wheel order: front left, rear left, front right, rear right (CAR_WHEEL_*).
struct VehiclePhysicsState {
    // Model.
    VehicleKind kind{VehicleKind::Automobile};
    // CVehicle::m_nVehicleSubType (+0x594) where the kind alone does not tell it: 1 for a monster
    // truck (VEHICLE_MTRUCK) driven as an automobile (CMonsterTruck is not ported, cheats.ru.md),
    // 2 for a quad (VEHICLE_QUAD, MakeQuadBike).
    std::int32_t subTypeOverride{};
    std::int32_t modelId{-1};
    VehicleHandling handling{};                // *m_pHandlingData
    ColModel collision;                        // the model's collision with the suspension lines
    ColModel collisionWithoutLines;            // the same with m_nNumLines = 0
    float wheelSizeFront{1.0f}, wheelSizeRear{1.0f};
    // CPhysical.
    Matrix matrix;
    Vector3 moveSpeed{}, turnSpeed{}, frictionMoveSpeed{}, frictionTurnSpeed{};
    Vector3 force{}, torque{};                 // m_vecForce, m_vecTorque (+0x74, +0x80)
    float mass{1.0f}, turnMass{1.0f}, velocityFrequency{1.0f}, airResistance{0.1f};
    float elasticity{0.05f}, buoyancyConstant{};
    Vector3 centreOfMass{};
    std::uint32_t entityFlags{VehicleEntityFlag::kUsesCollision};
    std::uint32_t physicalFlags{VehiclePhysicalFlag::kApplyGravity | VehiclePhysicalFlag::kCanBeCollidedWith};
    std::uint8_t status{0};                    // m_nStatus: 0 STATUS_PLAYER
    // CWorld::FindPlayerVehicle() == this and m_nCreatedBy == MISSION_VEHICLE (+0x4A4), as the
    // last ProcessControl's input said (VehicleFrameInput::notPlayerVehicle, missionVehicle).
    bool playerVehicle{}, missionVehicle{};
    std::uint8_t fakePhysics{};                // m_nFakePhysics (+0xB8)
    std::uint8_t contactSurface{};             // m_nContactSurface (+0xBA)
    std::uint32_t lastCollisionTime{};
    std::uint8_t numEntitiesCollided{};
    std::array<std::int32_t, 6> collidedEntities{-1, -1, -1, -1, -1, -1};
    float movingSpeed{}, damageIntensity{};
    std::int32_t damageEntity{-1};
    Vector3 lastCollisionImpactVelocity{}, lastCollisionPosn{};
    std::uint16_t pieceType{};
    // The vehicle's CollisionWorld entity in the peds' world (PedVehicles.h), -1 for none: what a
    // ped's fields name it by when the vehicle collides with a ped itself (VehiclePhysicsWorld::pedWorld).
    std::int32_t worldEntity{-1};
    // CVehicle.
    std::uint32_t handlingFlags{};             // m_nHandlingFlagsIntValue
    std::uint32_t vehicleFlags{VehicleFlag::kEngineOn | VehicleFlag::kIsHandbrakeOn | 0x80};
    std::uint32_t vehicleLowerFlags{};
    std::int32_t entityWeAreOn{-1};            // m_pEntityWeAreOn (a building index)
    float steerAngle{}, secondSteerAngle{}, gasPedal{}, brakePedal{};
    std::uint8_t currentGear{1};
    float gearChangeCount{}, wheelSpinForAudio{}, health{1000.0f};
    float rawSteerAngle{};                     // m_fRawSteerAngle (+0x58C)
    // m_anCollisionLighting (+0x574): the CVehicle constructor's SetCollisionLighting(0x48) (0x6D624B).
    std::array<std::uint8_t, 4> collisionLighting{0x48, 0x48, 0x48, 0x48};
    // CPhysical::m_fContactSurfaceBrightness (+0x12C): CVehicle::PreRender's
    // VehicleContactSurfaceBrightness (EntityLighting.h) of collisionLighting; 1 at first.
    float contactSurfaceBrightness{1.0f};
    std::uint16_t alarmState{};
    // CAutomobile.
    std::array<ColPoint, 4> wheelColPoint{};
    std::array<float, 4> wheelsSuspensionCompression{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, 4> wheelsSuspensionCompressionPrev{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, 4> wheelCounts{};
    float brakeCount{20.0f};
    float inertiaValue1{}, inertiaValue2{};
    std::array<std::uint32_t, 4> wheelSkidmarkType{};
    std::array<std::uint8_t, 4> wheelSkidmarkMuddy{};
    std::array<float, 4> wheelRotation{};
    std::array<float, 4> wheelPosition{};      // model z of each wheel's centre (PreRender)
    std::array<float, 4> wheelSpeed{};
    std::array<float, 4> wheelBurnoutSpeed{};
    std::uint8_t autoFlags{};                  // +0x868
    bool doingBurnout{};                       // m_bDoingBurnout
    std::array<float, 4> suspensionSpringLength{};
    std::array<float, 4> suspensionLineLength{};
    float frontHeightAboveRoad{}, rearHeightAboveRoad{};
    float carTraction{1.0f}, tireTemperature{1.0f}; // tireTemperature: m_fNitroValue (+0x8A4)
    std::int8_t nitroBoosts{};                 // m_nNitroBoosts (+0x48A); 101 never runs out
    std::uint8_t numContactWheels{}, numDriveWheelsOnGround{}, numDriveWheelsOnGroundLastFrame{};
    std::array<std::uint32_t, 4> wheelStates{}; // tWheelState
    float wheelDamageEffect{0.5f};             // m_damageManager.m_fWheelDamageEffect
    std::array<std::uint8_t, 4> wheelStatus{}; // m_damageManager wheel status (0 = intact)
    std::uint16_t miscComponentAngle{}, miscComponentAnglePrev{};
    // CBike and CBmx (kind != Automobile).
    BikeFields bike;

    HeliPhysicsState heli;
    PlanePhysicsState plane;
    BoatPhysicsState boat;                     // VehicleKind::Boat
    QuadBikeFields quad;                       // subTypeOverride 2
    VehicleWaterOccupants water;               // CAutomobile::ProcessBuoyancy's requests (VehicleBuoyancy.cpp)

    bool IsHandbrakeOn() const { return (vehicleFlags & VehicleFlag::kIsHandbrakeOn) != 0; }
    bool IsQuad() const { return subTypeOverride == 2; }
    bool HasHitWall() const { return (entityFlags & VehicleEntityFlag::kHasHitWall) != 0; }
};

// The host's data of one bike model (vehicles/<name>.glb, format.md section 7): the model-space
// positions of the frames CBike::SetupSuspensionLines (0x6B89B0) reads through the RwFrame
// hierarchy (the loader concatenates the frames' matrices), the wheel sizes and the IDE bike
// steer angle (CVehicleModelInfo::m_fBikeSteerAngle).
struct BikeModelSetup {
    ColModel collision;                        // the compiled collision without lines (section 11)
    Vector3 wheelFront{}, wheelRear{};         // wheel_front, wheel_rear
    Vector3 forksFront{}, forksRear{};         // forks_front, forks_rear
    bool hasForksRear{};                       // a BMX has no rear forks
    float wheelSizeFront{1.0f}, wheelSizeRear{1.0f};
    float bikeSteerAngle{};                    // degrees
    std::int32_t modelId{-1};
    std::int32_t animGroup{};                  // CRideAnimData::AnimGroup (bikes, bmx, ...)
    Vector3 frontSeat{};                       // ped_frontseat
    bool bmx{};                                // CBmx (vehicleType "bmx") rather than CBike
};

// CBike::CBike (0x6BF430) or CBmx::CBmx (0x6BF820) with the CVehicle and CPhysical
// constructors for the fields the physics reads, the rider in (STATUS_PLAYER), then
// CBike::SetupSuspensionLines (0x6B89B0). heading turns the model about z.
SA_CORE_API VehiclePhysicsState MakeBike(const BikeModelSetup& model, const VehicleHandling& handling,
                                         const BikeHandling& bikeHandling, const Vector3& position, float heading);

// CAutomobile::CAutomobile (0x6B0A90) with the CVehicle and CPhysical constructors for the
// fields the physics reads, the driver in (STATUS_PLAYER), then
// CAutomobile::SetupSuspensionLines (0x6A65D0). heading turns the model about z.
SA_CORE_API VehiclePhysicsState MakeAutomobile(const VehicleModelSetup& model, const VehicleHandling& handling,
                                               const Vector3& position, float heading);

// What CQuadBike::CQuadBike (0x6CE370) does after the CAutomobile constructor (MakeAutomobile):
// m_nVehicleSubType 2, m_pHandling the bike row of the model's handling id, a cleared
// CRideAnimData (animation group 10), m_fSteerAngle 0. Its second SetupSuspensionLines gives
// MakeAutomobile's lines again and is not repeated.
SA_CORE_API void MakeQuadBike(VehiclePhysicsState& car, const BikeHandling& bikeHandling);

// CBoat::CBoat (0x6F2940) with the CVehicle and CPhysical constructors for the fields the
// physics reads, the driver in (STATUS_PLAYER). A boat's collision has no suspension lines.
SA_CORE_API VehiclePhysicsState MakeBoat(const VehicleModelSetup& model, const VehicleHandling& handling,
                                         const BoatHandling& boat, const Vector3& position, float heading);

// What CPad gives CAutomobile::ProcessControlInputs and ProcessAI for the driver: the getters'
// results (GetSteeringLeftRight / GetSteeringUpDown -128..128, GetAccelerate / GetBrake 0..255,
// GetHandBrake).
struct VehiclePadInput {
    std::int16_t steerLeftRight{};
    std::int16_t steerUpDown{};
    std::int16_t accelerate{};
    std::int16_t brake{};
    bool handbrake{};
    bool exitVehicle{};                        // CPad::GetExitVehicle (bikes: handbrake on)
    bool disablePlayerControls{};              // CPad::DisablePlayerControls (bikes: full stop)
    bool leftShoulder1{}, leftShoulder1Before{}; // CPad NewState / OldState LeftShoulder1 (the BMX bunny hop)
    bool sprint{};                             // Legacy field name: GetAccelerateJustDown (0x540440), BMX exhausted pedals
    bool lookLeft{}, lookRight{};
    bool landingGearJustDown{};
    bool hornJustDown{};                       // CPad::HornJustDown (0x53FF30): BoostJumpControl
    bool horn{};                               // CPad::GetHorn (0x53FEE0): the helicopter's hover
    bool vehicleMouseLook{};                   // CPad NewState.m_bVehicleMouseLook (+0x2C): no mouse flying
    std::int16_t carGunFired{};                // CPad::GetCarGunFired (0x53FF90): NitrousControl
    bool lookBehind{};                         // CPad::GetLookBehindForCar (0x53FE70)
    std::int16_t carGunUpDown{};               // CPad::GetCarGunUpDown (0x53FC10): FlyingControl's pitch
};

struct VehicleFrameInput {
    float timeStep{1.0f};                      // CTimer::ms_fTimeStep (1 = 1/50 s)
    // Not in the exe: this step as a share of a 30 FPS frame (docs/notes/sim-rate.ru.md); off by
    // default, which is the executable's per-frame arithmetic.
    StepRate rate{};
    std::uint32_t timeInMilliseconds{};        // CTimer::m_snTimeInMilliseconds
    std::uint32_t frameCounter{};              // CTimer::m_FrameCounter
    VehiclePadInput pad;
    float drivingSkill{1.0f};                  // CStats::GetFatAndMuscleModifier(STAT_MOD_DRIVING_SKILL)
    std::uint32_t carLess3WheelCounter{};      // CPlayerInfo::m_nCarLess3WheelCounter
    float wetRoads{};                          // CWeather::WetRoads
    float percentageProgress{};                // CStats::GetPercentageProgress (boat damage halves at 100)
    bool extraAirResistance{};                 // CCullZones::DoExtraAirResistanceForPlayer
    // The driver leaves, is arrested or dragged out (the tasks ProcessControlInputs checks):
    // the automatic handbrake and full brake.
    bool driverLeaving{};
    // CStats::GetFatAndMuscleModifier per stat id: the bike reads 11, 12 and 13.
    std::array<float, 16> statModifiers{1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
                                        1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    // The rider's animation clump (RpAnimBlendClumpGetAssociation on the driver), read by
    // CBike::ProcessControl; null for no rider animations.
    PlayerMoveAnims* rider{};
    BmxRider* bmxRider{};                      // the player on a BMX; null without sprint control
    bool hugeBunnyHop{};                       // CCheat HUGE_BUNNY_HOP (0x969161)
    bool perfectHandling{};                    // CCheat PERFECT_HANDLING (0x96914C)
    bool allCarsHaveNitro{};                   // CCheat ALL_CARS_HAVE_NITRO (0x969165)
    bool boatsFly{};                           // CCheat BOATS_FLY (0x969153): CBoat::ProcessControl
    bool carsFly{};                            // CCheat CARS_FLY (0x969160): CAutomobile::ProcessFlyingCarStuff
    bool carsOnWater{};                        // CCheat CARS_ON_WATER (0x969152): CAutomobile::ProcessBuoyancy
    // CQuadBike::ProcessAI's steering in the air (0x6CE826): with the mouse camera
    // (CCamera::m_bUseMouse3rdPerson, 0xB6EC2E) and no steering key the mouse's horizontal
    // movement (0xB73424) steers instead. The host gives the mouse only to the player's helicopter.
    bool useMouse3rdPerson{true};
    float mouseX{};
    // CHeli::ProcessControlInputs' mouse flying (0x6C488D): the mouse's y of the step (0xB73428,
    // up positive unless inverted) and CVehicle::m_bEnableMouseFlying (0xC1CC03).
    float mouseY{};
    bool enableMouseFlying{};
    // CWorld::FindPlayerVehicle() != this (0x6B2878): the traction and drive boosts of
    // PerfectHandling for the other cars. False is the player's vehicle.
    bool notPlayerVehicle{};
    // STATUS_PHYSICS: an AI driver (CCarCtrl::SteerAICarWithPhysics) sets the steering angle
    // (radians), the pedals and the handbrake directly instead of the pad.
    bool aiDriven{};
    float aiSteerAngle{}, aiGasPedal{}, aiBrakePedal{};
    bool aiHandbrake{};
    // A heli's AI (CCarCtrl::SteerAIHeli..., sa::PoliceHeliAI) sets m_fYawControl, m_fPitchControl,
    // m_fRollControl and m_fThrottleControl (+0x98C..+0x998) that CHeli::ProcessFlyingCarStuff flies with.
    float aiHeliYaw{}, aiHeliPitch{}, aiHeliRoll{}, aiHeliThrottle{};
    Vector3 windDirection{};
    bool missionVehicle{};
};

// State the exe keeps in globals and statics: the CWorld collision passes' flags, the
// CColPoint arrays (0xB73710 and CAutomobile's line points 0xC1BFF8) and ProcessWheel's
// "already skidding" static (0xC1CDAC), which is never reset and shared by every vehicle.
class SA_CORE_API VehiclePhysicsWorld {
public:
    VehiclePhysicsWorld(CollisionWorld& world, const SurfaceInfos& surfaces);

    // One frame: CAutomobile::ProcessControl, the CWorld::Process collision passes
    // (ProcessCollision until in a safe position, up to five times and a stuck pass), the two
    // shift passes with the stuck-player damping, then the physics of CAutomobile::PreRender.
    void ProcessFrame(VehiclePhysicsState& vehicle, const VehicleFrameInput& input);
    // The CWorld::Process collision passes of ProcessFrame alone (0x5684A0): ProcessCollision
    // until the vehicle is in a safe position, the stuck pass, the two shift passes and the
    // stuck-player damping.
    void ProcessCollisionPasses(VehiclePhysicsState& vehicle);
    // The same passes over several moving vehicles, in the order of the moving list: each pass
    // runs over all of them before the next, so vehicles that collide with each other
    // (vehicleAt) settle together.
    void ProcessCollisionPasses(std::span<VehiclePhysicsState* const> vehicles);

    // The stages of ProcessFrame.
    void ProcessControl(VehiclePhysicsState& vehicle, const VehicleFrameInput& input);
    void ProcessCollision(VehiclePhysicsState& vehicle);
    void ProcessShift(VehiclePhysicsState& vehicle);
    void PreRender(VehiclePhysicsState& vehicle);
    // A car on rails (STATUS_SIMPLE, CarRails.h) for one frame: what CAutomobile::ProcessControl
    // keeps of the vehicle besides CCarCtrl::UpdateCarOnRails (0x6B1E6F: four wheels on the ground
    // turning with the speed), and whether its collision touches another vehicle of the vehicle
    // lists (CPhysical::ProcessCollisionSectorList_SimpleCar, 0x54CFF0, which then puts it under
    // real physics; the objects of its second list are not looked at).
    void StepOnRails(VehiclePhysicsState& vehicle);
    bool SimpleCarTouchesVehicle(VehiclePhysicsState& vehicle);
    // CBmx::LaunchBunnyHopCB (0x6C0390), the finish callback of the bunny hop animation.
    void LaunchBunnyHop(VehiclePhysicsState& bmx, const VehicleFrameInput& input);

    CollisionWorld& World() { return world_; }
    const SurfaceInfos& Surfaces() const { return surfaces_; }

    bool secondShift{};                       // CWorld::bSecondShift
    bool noMoreCollisionTorque{};             // CWorld::bNoMoreCollisionTorque
    bool carsFloatAwayWhenHit{};              // CCheat CARS_FLOAT_AWAY_WHEN_HIT (0x969166)
    bool forceProcessControl{};               // CWorld::bForceProcessControl
    bool wheelAlreadySkidding{};              // CVehicle::ProcessWheel static (0xC1CDAC)
    // CBike::ProcessControl's statics: the thrust given to the last wheel (0xC1C27C) and the
    // wheel states it works on (0xC1C26C, 0xC1C270), kept across frames and bikes; and
    // CVehicle::ProcessBikeWheel's "already skidding" (0xC1CDAF), set and never cleared.
    float bikeWheelThrust{};
    std::array<std::uint32_t, 2> bikeWheelStates{};
    bool bikeWheelAlreadySkidding{};
    // The rider's collision in CBike::ProcessEntityCollision: CTempColModels::ms_colModelPed1
    // and the static CColPoint array it fills (0xC1C280).
    ColModel riderCollision;
    std::array<ColPoint, 32> riderColPoints{};
    std::array<ColPoint, 32> colPoints{};     // CWorld::m_aTempColPts (0xB73710)
    std::array<ColPoint, 32> shiftColPoints{}; // ProcessShiftSectorList's stack array
    std::array<ColPoint, 4> lineColPoints{};  // CAutomobile's aAutomobileColPoints (0xC1BFF8)
    float timeStep{1.0f};
    StepRate stepRate{};                      // not in the exe: docs/notes/sim-rate.ru.md
    std::uint32_t timeInMilliseconds{};
    std::uint32_t frameCounter{};
    float wetRoads{};                         // CWeather::WetRoads for this frame
    // The water (CWaterLevel) and its wave clock; boats need it, cars ignore it.
    const WaterLevel* water{};
    WaterWaveInputs waves{};
    // cBuoyancy mod_Buoyancy (0xC1C890): m_fWaterLevel, and m_fEntityWaterImmersion, which the
    // boat control reads after ProcessBuoyancyBoat. Shared by every body, as in the exe.
    float buoyancyWaterLevel{};
    float buoyancyImmersion{};
    // cBuoyancy::AddSplashParticles of the vehicles stepped since the host last took them
    // (VehicleBuoyancy.cpp), with AudioEngine.ReportWaterSplash(vehicle) once per call
    // (waterSplashReports); the host draws, plays and clears them.
    std::vector<WaterSplashParticle> waterSplashes;
    std::uint32_t waterSplashReports{};
    // How often a branch the exe has but this port leaves out was reached (the soft collision
    // of a body without turn force; a burst tyre without random below;
    // docs/notes/vehicle-physics.ru.md).
    std::uint32_t unportedPaths{};
    // CAudioEngine::ReportCollision of CPhysical::ApplyCollisionAlt (0x544D50) against buildings
    // and fixed entities (AudioCollision.h), appended to while reportCollisionAudio is set; the
    // host plays and clears them. The two-body responses report into the PedPhysicsWorld
    // they run in (objects or pedWorld).
    bool reportCollisionAudio{};
    std::vector<AudioCollisionReport> collisionAudio;
    // The game's rand() (0x821B1E): a burst tyre's wobble in ProcessWheel and its sinking in
    // DoBurstAndSoftGroundRatios draw from it (CarTyres.h). Null: those are skipped and counted
    // in unportedPaths.
    class CrtRandom* random{};
    // The world's CObjects (their CObject state and the moving list live in the ped's world,
    // which steps them). With it set, the car collides with and shifts out of objects
    // (VehiclePhysicsObjects.cpp, docs/notes/vehicle-ingame.ru.md); null keeps buildings only.
    class PedPhysicsWorld* objects{};
    // The peds' world (PedPhysicsWorld::PlacePed / AddPed: its CRepeatSector ped lists, the peds'
    // collision model and CPhysical routines). With it set the vehicle's own passes collide with
    // every ped of those lists (VehiclePhysicsPeds.cpp): they exchange impulses and records, and
    // a ped in a safe position is taken out of it (CPhysical::UnsetIsInSafePosition), so its
    // collision passes have to run again after the vehicle's (PedPhysicsWorld::ProcessCollisionPasses).
    class PedPhysicsWorld* pedWorld{};
    // The tail of CPhysical::ProcessCollisionSectorList for a ped the vehicle touched (0x54C586),
    // called where the exe calls CPed::KillPedWithCar (CarHitsPed.h) on that ped with its largest
    // damage intensity of the pass: always for a ped that is not a player, for the player only
    // when it is against a wall and the vehicle moves. The vehicle is the one being stepped;
    // speeds the callee changes are kept.
    std::function<void(VehiclePhysicsState&, struct PedPhysicsState&, float)> pedHit;
    // The other vehicles of the CRepeatSector vehicle lists (CollisionWorld::AddVehicle, the
    // entity the vehicle's worldEntity names): the state of the vehicle that is this entity, null
    // for none. With it set (and objects or pedWorld, whose CPhysical routines the response
    // uses) an automobile's own passes collide with and shift out of every other vehicle of those
    // lists (VehiclePhysicsVehicles.cpp, docs/notes/traffic-collide.ru.md): the two exchange
    // impulses and records, and a vehicle in a safe position is taken out of it
    // (CPhysical::UnsetIsInSafePosition), so its collision passes have to run again
    // (ProcessCollisionPasses). The other vehicle is read from its state, not from the entity's
    // matrix.
    std::function<VehiclePhysicsState*(std::int32_t entity)> vehicleAt;
    // CAutomobile::ProcessControl's calls of VehicleDamage (0x6B1F3D, before the collision record
    // is cleared) and ProcessCarOnFireAndExplode (0x6B2BAC) for the automobile being stepped
    // (CarDamage.h); null leaves the car undamaged. CBike::ProcessControl calls it too (0x6B9A95,
    // CBike::VehicleDamage, KnockOffBike.h).
    std::function<void(VehiclePhysicsState&)> vehicleDamage;
    std::function<void(VehiclePhysicsState&)> carOnFire;

private:
    void ProcessVehicleControl(VehiclePhysicsState& vehicle, const VehicleFrameInput& input);
    friend struct VehiclePhysicsAccess;
    CollisionWorld& world_;
    const SurfaceInfos& surfaces_;
    std::uint16_t scanCode_{};                // CWorld::ms_nCurrentScanCode for this world's walks
    std::vector<std::uint16_t> pedScanCodes_; // CEntity::m_nScanCode of each ped, by its slot
    std::vector<std::uint16_t> scanCodes_;    // CEntity::m_nScanCode of each building
};


// A moving vehicle of one CWorld::Process with the physics world that holds its globals' copies.
struct VehiclePassEntry {
    VehiclePhysicsWorld* world{};
    VehiclePhysicsState* state{};
};

// The collision passes of CWorld::Process (0x5684A0) over every moving vehicle of the frame after
// all of their ProcessControl calls, each pass over all of them before the next: ProcessCollision
// of the unsafe ones, four more rounds, the stuck round, ProcessShift first and second with the
// stuck-player damping. Each vehicle runs its routines in its own world (the host gives each car
// one); CWorld::bNoMoreCollisionTorque and CWorld::bSecondShift are set on all of them, as the
// one global would be. VehiclePhysicsWorld::ProcessCollisionPasses is this with one world.
SA_CORE_API void ProcessVehicleCollisionPasses(std::span<const VehiclePassEntry> vehicles);

}
