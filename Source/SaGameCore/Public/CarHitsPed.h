#pragma once

#include "PedDamage.h"
#include "PedFall.h"
#include "PedPhysics.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>
#include <vector>

// A vehicle knocks a ped down, from the gta_sa.exe 1.0 US disassembly (gta-reversed afbc26d7 is
// the map of names; it has neither function reversed): CPed::KillPedWithCar (0x5F0360) and the
// vehicle case of CCollisionEventScanner::ScanForCollisionEvents (0x604500, 0x60459D), which
// CPedIntelligence::ProcessFirst (0x6073A0) runs from CPed::ProcessControl (0x5E91A4) on the
// collision record the last frame left. docs/notes/car-hits-ped.ru.md has the addresses, the
// call sites and what is left out.
namespace sa {

// The CVehicle / CPhysical fields the two functions read, and the speeds CPhysical::ApplyForce
// (0x542B50) changes when the ped slows the vehicle down.
struct CarHitVehicle {
    std::int32_t entity{-1};             // the CollisionWorld vehicle entity (the ped's damage entity)
    Matrix matrix;
    Vector3 moveSpeed{};                 // written
    Vector3 turnSpeed{};                 // written
    float mass{1500.0f};
    float turnMass{4000.0f};
    Vector3 centreOfMass{};
    std::uint32_t entityFlags{PedEntityFlag::kUsesCollision};
    std::uint32_t physicalFlags{PedPhysicalFlag::kApplyGravity | PedPhysicalFlag::kCanBeCollidedWith};
    std::uint8_t status{3};              // m_nStatus (+0x36 >> 3); 0 is STATUS_PLAYER
    std::uint32_t vehicleType{PedVehicleType::kAutomobile};    // m_nVehicleType (+0x590)
    std::uint32_t vehicleSubType{PedVehicleType::kAutomobile}; // m_nVehicleSubType (+0x594)
    Vector3 boxMin{}, boxMax{};          // CEntity::GetColModel (0x535300): the bounding box
    std::uint32_t handlingModelFlags{};  // tHandlingData +0xCC; bit 3 (IS_BIG) never takes a ped on the bonnet
    bool hasDriver{};                    // m_pDriver (+0x460): CCrime::ReportCrime (0x532010) is called
    bool isPlayerVehicle{};              // == FindPlayerVehicle(-1, false): the pad shakes
    // CAutomobile::RemoveBonnetInPedCollision (0x6AA200) would return the bonnet as a flying
    // object: the bonnet node exists, its door is open (status 1 or 3) past 0.4 of its range.
    bool bonnetWouldFly{};
};

// What the exe calls outside the ped and the vehicle; the host plays or ignores them.
struct CarHitEffects {
    // CAEVehicleAudioEntity::AddAudioEvent (0x4F6420) of the vehicle: 0x77 run over, 0x79 a light
    // hit, 0x7A onto the bonnet (only with CLocalisation::KnockDownPeds).
    std::vector<std::int32_t> vehicleAudio;
    // CPed::Say (0x5EFFE0) contexts in call order: the damage response's pain (0x158, 0x159), then
    // 0x156 for a ped knocked over or 0x159 for a light hit.
    std::vector<std::int32_t> said;
    // CPad::StartShake (0x53F920) for the player's vehicle: duration and frequency.
    bool padShake{};
    std::int32_t padShakeDuration{};
    std::uint8_t padShakeFrequency{};
    // CCrime::ReportCrime(crime, ped, driver): crime 10, or 11 for a ped of m_nPedType 6 (a cop).
    std::int32_t crime{-1};
    // The bonnet thrown off (bonnetWouldFly): the flying object's move speed and the arguments of
    // its CPhysical::ApplyTurnForce (0x542A50).
    bool bonnetRemoved{};
    Vector3 bonnetMoveSpeed{}, bonnetTurnForce{}, bonnetTurnPoint{};
    std::uint32_t killCalls{};           // KillPedWithCar calls, the ones that returned at once included
    // The CEventDamage events handed to the ped's event group (CEventGroup::Add 0x4AB420), with
    // the damage response and the knock-down clip.
    std::vector<PedDamageEvent> events;
    // CEventVehicleCollision (0x4AC840) the scanner adds for a ped that is not the player against
    // a slow vehicle; its response (walking round the car) is not ported.
    std::uint32_t vehicleCollisionEvents{};
};

// The ped's side.
struct CarHitPed {
    PedPhysicsState& ped;
    PedIntelligence& intelligence;       // the active task, the event group, the scanner's flag
    PedDamageWorld& damage;              // CEventDamage::AffectsPed and the damage response
    std::function<std::int32_t()> rand;  // the CRT rand (0x821B1E)
    std::uint32_t timeInMilliseconds{};
    // m_pContactEntity (+0x584) is a vehicle, and its m_nVehicleType.
    bool contactIsVehicle{};
    std::uint32_t contactVehicleType{};
    // The ped's CTaskComplexEvasiveDiveAndGetUp (0x3EC) dives from this very vehicle (not ported:
    // false).
    bool divingFromVehicle{};
};

// CPed::KillPedWithCar (0x5F0360). playAnimation is the third argument, false at every call site
// (true would blend the chosen animation at once). Besides the collision scan below, the
// vehicle's own collision pass calls it (CPhysical::ProcessCollisionSectorList 0x54C5CC,
// VehiclePhysicsWorld::pedHit).
SA_CORE_API void KillPedWithCar(CarHitPed& p, CarHitVehicle& car, float intensity, bool playAnimation,
                                CarHitEffects& effects);

// The vehicle case of CCollisionEventScanner::ScanForCollisionEvents (0x60459D) with the function's
// entry and exit: p.ped's damage entity is car.entity. Returns false when the scan does nothing
// for this ped (no damage record). The scanner's "already hit by a car" flag is cleared on the
// way out, as the exe does for every entity type.
SA_CORE_API bool ScanVehicleCollisionEvent(CarHitPed& p, CarHitVehicle& car, CarHitEffects& effects);

}
