#pragma once

// What the commands of the vehicle odd jobs ask of the game (ScriptCommandsOddJobs.cpp): the
// missions TAXIODD, AMBULAN, FIRETRU and COPCAR of main.scm, started with the 2 key in a taxi,
// an ambulance, a fire truck or a police car. The core owns CUserDisplay::OnscnTimer and the
// script fires of a CFireManager; the rest are calls into the host's peds, vehicles, text and
// paths with neutral defaults. docs/notes/odd-jobs.ru.md.
#include "Fire.h"
#include "OnscreenTimer.h"
#include "SaCoreExport.h"
#include "ScriptWorldBase.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace sa {
class TheZones;
}

namespace sa::scm {

class SA_CORE_API ScriptOddJobs : public ScriptWorldBase {
public:
    ScriptOddJobs();
    ScriptOddJobs(const ScriptOddJobs&) = delete;
    ScriptOddJobs& operator=(const ScriptOddJobs&) = delete;

    OnscreenTimer timer;                      // CUserDisplay::OnscnTimer (0xBA1788)
    // gFireManager and the world its script fires act on. Both default to this object's own
    // (no entities, Rand 0); the host points them at the game's.
    FireManager* fires{};
    FireWorld* fireWorld{};
    // CTheZones; null answers no zone (and reports it once).
    const TheZones* zones{};
    std::int32_t lastRandomPed{-1};           // CTheScripts::LastRandomPedId (0xA476A4)
    std::uint32_t lastMissionPassedTime{};    // CTheScripts::LastMissionPassedTime (0xA476A8)

    // CTheZones::FindZone(position, label, ZONE_TYPE_NAVI) (0x572B80).
    bool PointInZone(Vec3 position, std::string_view label);
    // The FireWorld id of a script ped or vehicle (the same handle by default).
    virtual std::int32_t FireEntity(std::int32_t handle, bool vehicle);

    // --- Peds -----------------------------------------------------------------------------------
    virtual int GetCharModel(std::int32_t ped);                       // CPed +0x22
    // GET_RANDOM_CHAR_IN_ZONE (0x4802C4): the pool from its last slot down, the first ped that is
    // not lastRandomPed, created by the game, not being removed or faded out, not dead, without
    // a vehicle, of a wanted type (civilian 4/5, gang 7..15, criminal 20 / prostitute 22), in no
    // group, in the zone (PointInZone), within 5 m of the player's height and under no roof. The
    // found ped becomes a mission ped (CPed::SetCharCreatedBy(2), ms_nTotalMissionPeds + 1). -1
    // for none; the caller sets lastRandomPed and the cleanup entry.
    virtual std::int32_t GetRandomCharInZone(std::string_view zone, bool civilian, bool gang, bool criminal);
    virtual void SetChrisCriminal(std::int32_t ped, bool on);         // ped +0x470 bit 0x400
    // ADD_ARMOUR_TO_CHAR (0x482D52): armour + amount, clamped to the player's m_nMaxArmour or 100,
    // then to 0.
    virtual void AddArmour(std::int32_t ped, std::int32_t amount);
    // INCREASE_PLAYER_MAX_ARMOUR (0x48D729): m_nMaxArmour += (uint8) amount (wraps), the player's
    // armour set to the new maximum.
    virtual void IncreasePlayerMaxArmour(int player, std::int32_t amount);
    virtual void SetForceDieInCar(std::int32_t ped, bool on);         // ped +0x478 bit 0x80

    // --- Vehicles -------------------------------------------------------------------------------
    virtual int GetCarModel(std::int32_t car);                        // CEntity +0x22, -1 for none
    // CTheScripts::IsVehicleStopped (0x4861F0): m_fMovingSpeed <= 0.01f * min(ms_fTimeStep,
    // ms_fOldTimeStep) (min in the executable; gta-reversed has max).
    virtual bool IsCarStopped(std::int32_t car);
    virtual int GetNumberOfPassengers(std::int32_t car);              // CVehicle +0x484
    virtual void SetTaxiLight(std::int32_t car, bool on);             // CAutomobile::SetTaxiLight (0x6A3740)
    // The matrix of a car (right, forward, up); false for none.
    virtual bool GetCarAxes(std::int32_t car, Vec3& right, Vec3& forward, Vec3& up);
    // CAR_WANDER_RANDOMLY (0x467C83): JoinCarWithRoadSystem, mission CRUISE (unless crash and
    // burn), engine on, cruise speed at least 1, m_nTimeToStartMission = now.
    virtual void CarWanderRandomly(std::int32_t car);
    // SET_CAR_CRUISE_SPEED (0x467E05): (uint8) _ftol(speed), then at most the handling's
    // m_MaxFlatVelocity * 60.
    virtual void SetCruiseSpeed(std::int32_t car, float speed);
    virtual void SetDrivingStyle(std::int32_t car, std::uint8_t style); // CAutoPilot +0x29
    virtual void SetAvoidLevelTransitions(std::int32_t car, bool on);  // CAutoPilot flags bit 2
    virtual void SetTempAction(std::int32_t car, std::uint8_t action, std::uint32_t untilMs);
    virtual void SetRandomRouteSeed(std::int32_t car, std::int16_t seed); // CVehicle +0x45E
    virtual void MarkAsConvoyCar(std::int32_t car, bool on);          // CVehicle +0x42B bit 0x8
    // GET_RANDOM_CAR_OF_TYPE_IN_AREA (0x48150A): the pool from its last slot down, the first
    // automobile or bike that is not a law enforcer, of the model (any for model < 0), that can
    // be deleted, within the rectangle (inclusive). It becomes a mission vehicle. -1 for none.
    virtual std::int32_t GetRandomCarOfTypeInArea(float x1, float y1, float x2, float y2, int model);
    virtual void SetCarMission(std::int32_t car, std::uint8_t mission); // CAutoPilot +0x2A
    virtual void ExplodeCar(std::int32_t car);                        // CVehicle::BlowUpCar(nullptr)
    virtual void SetOnlyDamagedByPlayer(std::int32_t car, bool on);
    virtual bool IsCarOnFire(std::int32_t car);
    virtual bool IsPassengerSeatFree(std::int32_t car, int seat);
    virtual std::int32_t GetCharInPassengerSeat(std::int32_t car, int seat);
    virtual void TaskEveryoneLeaveCar(std::int32_t car);

    // --- Ped extras the jobs use ---------------------------------------------------------------
    virtual void ExplodeCharHead(std::int32_t ped);
    virtual void SetCharBleeding(std::int32_t ped, bool on);
    // SET_LOAD_COLLISION_FOR_CHAR_FLAG (0x48EC8A, the body of 0x0587): bDontLoadCollision = !on;
    // with on and a mission script the ped is re-added as static waiting for collision.
    virtual void SetLoadCollisionForChar(std::int32_t ped, bool on, bool missionScript);
    virtual void MakePlayerFireProof(int player, bool on);
    virtual void SetCharKeepTask(std::int32_t ped, bool on);
    // CTaskComplexFleePoint(point, scream, safeDistance, duration) given as a scripted task.
    virtual void TaskFleePoint(std::int32_t ped, Vec3 point, float safeDistance, int milliseconds);
    virtual bool IsCharSittingInAnyCar(std::int32_t ped);
    // IS_CHAR_IN_WATER (0x48B365): the ped exists and CPhysical bIsInWater (+0x40 bit 8).
    virtual bool IsCharInWater(std::int32_t ped);
    // CPedType::ClearPedTypeAsAcquaintance / GetPedTypeAcquaintances & GetPedFlag(other).
    virtual void ClearRelationship(int relationship, int pedType, int otherPedType);
    virtual bool IsRelationshipSet(int relationship, int pedType, int otherPedType);

    // --- Objects --------------------------------------------------------------------------------
    // ATTACH_OBJECT_TO_CAR (0x495425): CPhysical::AttachEntityToEntity (0x54D570), the rotation
    // already in radians.
    virtual void AttachObjectToCar(std::int32_t object, std::int32_t car, Vec3 offset, Vec3 rotation);

    // --- World ----------------------------------------------------------------------------------
    virtual float GetGroundZForCoord(float x, float y);               // CWorld::FindGroundZForCoord (0x569660)
    virtual bool IsSphereVisible(Vec3 centre, float radius);          // CCamera::IsSphereVisible (0x420D40)
    // GET_CLOSEST_CAR_NODE_WITH_HEADING (0x485261): FindNodeClosestToCoors(car, 999999.875) and
    // FindNodeCoorsForScript; false for none.
    virtual bool GetClosestCarNodeWithHeading(Vec3 position, Vec3& node, float& heading);
    virtual bool GetClosestCharNode(Vec3 position, Vec3& node);
    virtual bool GetClosestStraightRoad(Vec3 position, float minLength, float maxLength, Vec3& a, Vec3& b,
                                        float& heading);
    // CWorld::FindMissionEntitiesIntersectingCube (0x569240) over vehicles, peds and objects.
    virtual bool AnyMissionEntityInCube(Vec3 min, Vec3 max);
    virtual bool IsModelInCdImage(int model);                         // ms_aInfoForModel cd size != 0
    virtual void SwitchEmergencyServices(bool on);                    // CCarCtrl::bAllowEmergencyServicesToBeCreated
    // SET_ALL_TAXIS_HAVE_NITRO (0x48DC04): on toggles cheat 0x5B (CCheat::ApplyCheat), off clears it.
    virtual void SetAllTaxisHaveNitro(bool on);
    virtual void SetGroupDecisionMaker(int group, std::int32_t maker);
    virtual std::int32_t CopyGroupDecisionMaker(std::int32_t maker, bool mission);
    // CStats::SetNewRecordStat (0x55C410): the larger of old and new.
    virtual void SetNewRecordStat(int stat, float value);

    // --- Text -----------------------------------------------------------------------------------
    // CMessages::AddBigMessageWithNumber(key, time, style, n1, n2) (0x69E5F0).
    virtual void PrintWith2NumbersBig(std::string_view key, std::int32_t n1, std::int32_t n2, int milliseconds,
                                      int style);
    // CMessages::AddMessageJumpQWithNumber (0x69E4E0).
    virtual void PrintWithNumberNow(std::string_view key, std::int32_t number, int milliseconds, int flag,
                                    bool previousBrief);
    // CMessages::AddMessageJumpQWithString (0x69E950).
    virtual void PrintStringInStringNow(std::string_view key, std::string_view inner, int milliseconds, int flag,
                                        bool previousBrief);
    virtual void ClearSmallPrints();                                  // CMessages::ClearSmallMessagesOnly
    virtual bool IsMessageBeingDisplayed();                           // BriefMessages[0].Text != null
    virtual void ForceBigMessageAndCounter(std::uint8_t on);          // CHud::bScriptForceDisplayWithCounters

private:
    FireManager ownFires_;
    struct NoFireWorld : FireWorld {
        std::int32_t Rand() override { return 0; }
        bool Read(std::int32_t, sa::FireEntity&) override { return false; }
        void SetEntityFire(std::int32_t, std::int32_t) override {}
    } ownFireWorld_;
};

class ScriptVm;

// CGeneral::GetATanOfXY (0x53CC70) at the game's 24-bit x87 precision: the angle of (x, y) in
// [0, 2pi), 0 for (0, 0). The executable forms (-1/y)*x and (-1/x)*y where gta-reversed writes
// -x/y and -y/x.
SA_CORE_API float GetATanOfXY(float x, float y);

// CTheScripts::IsVehicleStopped (0x4861F0): m_fMovingSpeed <= 0.01f (0x858C58) * min(
// ms_fTimeStep, ms_fOldTimeStep), with the scripts' steps (min in the executable; gta-reversed has
// max). The hosts' IsCarStopped answer with it.
SA_CORE_API bool IsVehicleStopped(float movingSpeed, float timeStep, float oldTimeStep);

// CUserDisplay::Process's part for the scripts (0x5720A0 calls COnscreenTimer::Process): the VM's
// world.oddJobs timer over the VM's script space, once a step after CTheScripts::Process
// (CGame::Process 0x53BEE0 runs the scripts at 0x53BFC7, the user display at 0x53C08B). True
// when the countdown beep sounds this step. ProcessForDisplay is Game::Render2dStuff's (0x53E50E).
SA_CORE_API bool ProcessOnscreenTimer(ScriptVm& vm, const OnscreenTimer::Step& step);

} // namespace sa::scm
