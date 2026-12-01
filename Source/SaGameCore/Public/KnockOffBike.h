#pragma once

#include "SaCoreExport.h"
#include "VehiclePhysics.h"

#include <cstdint>

// A rider thrown off a bike, from the gta_sa.exe 1.0 US disassembly (gta-reversed as the map of
// names): CBike::VehicleDamage and CBike::DamageKnockOffRider, the CEventKnockOffBike that they
// and CBike::ProcessRiderAnims add, and what CEventHandler::ComputeKnockOffBikeResponse does with
// it (SetPedSafePosition, SetPedOutCar, CalcForcesAndAnims and the response task).
// docs/notes/knock-off-bike.ru.md.
namespace sa {

struct PedPhysicsState;
class CrtRandom;

// CEventKnockOffBike::m_knockOffType (+0x36). The executable passes weapon-like numbers.
namespace knock_off_type {
inline constexpr std::uint8_t None = 0;
inline constexpr std::uint8_t SkidBackFront = 0x31;  // CBike::DamageKnockOffRider
inline constexpr std::uint8_t Explosion = 0x33;      // CExplosion, a BMX rider
inline constexpr std::uint8_t Fall = 0x35;
inline constexpr std::uint8_t SkidBackFallR = 0x36;  // CBike::ProcessRiderAnims
inline constexpr std::uint8_t None55 = 0x37;
}

// CPed::m_nFourthPedFlags (+0x474) bits 27-28: CantBeKnockedOffBike.
namespace cant_be_knocked_off {
inline constexpr std::uint8_t Default = 0, Never = 1, AlwaysNormal = 2, AlwaysHard = 3;
}

// CEventKnockOffBike (0x4AFCF0); the vehicle is the bike the event is about.
struct KnockOffBikeEvent {
    Vector3 moveSpeed{};                  // +0x0C: the bike's m_vecMoveSpeed when it was made
    Vector3 collisionImpactVelocity{};    // +0x18
    float damageIntensity{};              // +0x24
    float damage{};                       // +0x28: the WEAPON_FALL damage of the response
    std::int32_t time{};                  // +0x2C: the fall's time on the ground
    bool forcedPed{};                     // +0x30 m_ped is set (none of the ported events)
    std::uint8_t direction{};             // +0x34: 0 front, 1 left, 2 back, 3 right
    bool victimDriver{};                  // +0x35 bit 0
    bool forceKnockOff{};                 // +0x35 bit 1
    std::uint8_t type{};                  // +0x36, knock_off_type
};

// CPed::GetLocalDirection (0x5DEF60): the quarter (0 front, 1 left, 2 back, 3 right) a 2D
// direction falls in about the ped's m_fCurrentRotation.
SA_CORE_API std::int32_t PedLocalDirection(float x, float y, float currentRotation);

// The event CBike::ProcessRiderAnims adds when the bike turns too fast or rolls back too fast
// (0x6B744F, 0x6B7642): SKIDBACK_FALLR from behind, the bike's speed, impact (0, 0, 1), no damage.
SA_CORE_API KnockOffBikeEvent RiderAnimsKnockOffEvent(const VehiclePhysicsState& bike, bool driver);

// CPed::GetBikeRidingSkill (0x5DF510) of a player: CStats::GetStatValue(STAT_BIKE_SKILL) / 1000,
// at most 1. A ped without player data has 1 when made by a mission, else 0.
SA_CORE_API float PlayerBikeRidingSkill(float bikeSkillStat);

// What CBike::DamageKnockOffRider reads of a rider.
struct BikeRiderForKnockOff {
    bool present{};
    bool driving{true};                   // m_nPedState == PEDSTATE_DRIVING (0x32)
    float ridingSkill{};                  // CPed::GetBikeRidingSkill (0x5DF510)
    std::uint8_t cantBeKnockedOff{};      // cant_be_knocked_off
    bool beHitTask{};                     // the active task is TASK_SIMPLE_BE_HIT (0x3FE)
    bool cop{};                           // m_nPedType == PED_TYPE_COP (6)
    bool player{};                        // CPed::IsPlayer
    float currentRotation{};              // m_fCurrentRotation, for GetLocalDirection
};

// What CBike::VehicleDamage reads of the entity it hit (m_pDamageEntity, +0xDC).
struct BikeDamager {
    // m_nType: 0 none, 1 building, 2 vehicle, 3 ped, 4 object.
    std::uint8_t type{};
    bool playerVehicle{};                 // it is FindPlayerVehicle()
    bool createdByMission{};              // a vehicle's m_nCreatedBy (+0x4A4) == MISSION_VEHICLE
    bool hasDriver{};                     // a vehicle's m_pDriver
};

// What CBike::VehicleDamage reads of the world.
struct BikeDamageWorld {
    bool progressComplete{};              // CStats::GetPercentageProgress() >= 100
    bool playerVehicle{};                 // this bike is FindPlayerVehicle()
    bool playerHasVehicle{};              // FindPlayerVehicle() is not null
    Vector3 playerVehicleMoveSpeed{};     // its m_vecMoveSpeed
    bool playerOnStairs{};                // CCullZones::CamStairsForPlayer and a stairs zone
    std::uint32_t timeInMilliseconds{};
};

struct BikeDamageResult {
    // CBike::DamageKnockOffRider returned true and added these events.
    bool knockOff{};
    bool driverEvent{}, passengerEvent{};
    KnockOffBikeEvent driver, passenger;
    // m_nLastWeaponDamageType = WEAPON_RAMMEDBYCAR and m_pLastDamageEntity = the damager.
    bool recordedDamager{};
    bool wantedLevelNoDrop{};             // CPlayerPed::SetWantedLevelNoDrop(1) on the player
    bool driverSays{};                    // the driver's CPed::Say(0x42)
    float healthLost{};
    bool caughtFire{};                    // bike flag 0x40 set, m_fBurningTimer 0, m_pBlowUpEntity = damager
};

// CBike::DamageKnockOffRider (0x6B5A10) for the bike's own m_fDamageIntensity, the collision
// normal (m_vecLastCollisionImpactVelocity) and its riders. Fills knockOff and the events.
SA_CORE_API bool DamageKnockOffRider(const VehiclePhysicsState& bike, float damageIntensity,
    const Vector3& collisionImpactVelocity, const BikeRiderForKnockOff& driver,
    const BikeRiderForKnockOff& passenger, bool playerOnStairs, BikeDamageResult& result);

// CBike::VehicleDamage (0x6B8EC0) as CBike::ProcessControl calls it (0x6B9A95: intensity 0,
// WEAPON_RAMMEDBYCAR): the bike's collision of the step. Changes the bike's health, side stand
// and burning flags; the rest is in result for the host.
SA_CORE_API BikeDamageResult BikeVehicleDamage(VehiclePhysicsState& bike, const BikeDamager& damager,
    const BikeRiderForKnockOff& driver, const BikeRiderForKnockOff& passenger, const BikeDamageWorld& world);

// CEventKnockOffBike::AffectsPed (0x4AFEE0) for a living ped that is in the bike: false for a
// STATUS_GHOST bike (12) or a CantBeKnockedOffBike NEVER ped unless the event forces it.
SA_CORE_API bool KnockOffBikeAffectsPed(const KnockOffBikeEvent& event, bool pedAlive, bool pedInVehicle,
    std::uint8_t bikeStatus, std::uint8_t cantBeKnockedOff);

// The world tests of CEventKnockOffBike::SetPedSafePosition, with the bike as CWorld::pIgnoreEntity.
class SA_CORE_API KnockOffBikeWorld {
public:
    virtual ~KnockOffBikeWorld() = default;
    // CPed::TestCollision(false) (vtable +0x34) with the ped's matrix at this position.
    virtual bool PedCollides(const PedPhysicsState& ped) = 0;
    // CWorld::GetIsLineOfSightClear(from, to, buildings, no vehicles, no peds, objects, no
    // dummies, no see-through, no camera ignore).
    virtual bool LineOfSightClear(const Vector3& from, const Vector3& to) = 0;
    // CPed::PositionPedOutOfCollision(door, vehicle, findClosestNode) (0x5E0820); moves the ped.
    virtual bool PositionPedOutOfCollision(PedPhysicsState& ped, std::int32_t door, bool findClosestNode) = 0;
};

// What CEventKnockOffBike::SetPedSafePosition (0x4B4AC0) reads besides the ped.
struct KnockOffBikeSafePosition {
    // The ped's matrix after CPed::SetPedPositionInCar with the bike's lean at 0
    // (m_RideAnimData.m_fLeanAngle and m_bLeanMatrixCalculated cleared, 0x4B4ADC).
    Matrix seated;
    std::int32_t vehicleType{9};          // m_nVehicleType: 9 bike
    std::int32_t exitDoor{};              // m_exitDoor (+0x37) as SetPedOutCar has not run yet: 0
    // CPed::m_pEntityIgnoredCollision and m_pStandingOnEntity are entities; the host clears them.
};

// CEventKnockOffBike::SetPedSafePosition (0x4B4AC0): places the ped by the bike, out of the
// world's collision. False leaves the ped where the tests could not place it.
SA_CORE_API bool SetKnockOffPedSafePosition(const KnockOffBikeEvent& event, const VehiclePhysicsState& bike,
    const KnockOffBikeSafePosition& in, PedPhysicsState& ped, KnockOffBikeWorld& world);

// CEventKnockOffBike::CalcForcesAndAnims (0x4B0020): the ped's speed and the animation the
// fall plays (ANIM_ID_NO_ANIMATION_SET 0xBF for none). numContactWheels is the bike's
// m_nNoOfContactWheels (0 for a vehicle that is no bike or automobile).
SA_CORE_API std::int32_t KnockOffBikeForcesAndAnims(const KnockOffBikeEvent& event, const VehiclePhysicsState& bike,
    std::uint8_t numContactWheels, PedPhysicsState& ped, CrtRandom& random);

// The task CEventHandler::ComputeKnockOffBikeResponse (0x4B9FF0) sets as the event response.
struct KnockOffBikeResponse {
    enum class Kind : std::uint8_t {
        None,              // no task (m_knockOffType NONE)
        FallAndGetUp,      // CTaskComplexFallAndGetUp(animId, 0, time)
        InAirAndLand,      // CTaskComplexInAirAndLand(false, false), KNOCK_OFF_TYPE_FALL
        Die,               // CTaskComplexDie(type as weapon, group 0, animId, 4.0, ...)
    } kind{Kind::None};
    std::int32_t animId{0xBF};
    std::int32_t animGroup{};
    std::int32_t downTime{};
    std::int32_t weapon{};
};

// The task part of ComputeKnockOffBikeResponse (0x4BA3B6..0x4BA6F6) for a ped that
// SetPedSafePosition placed: animId is CalcForcesAndAnims' result, health the ped's after the
// WEAPON_FALL damage. Groups (CPedGroups) are not ported.
SA_CORE_API KnockOffBikeResponse ComputeKnockOffBikeResponseTask(const KnockOffBikeEvent& event, std::int32_t animId,
    float health);

}
