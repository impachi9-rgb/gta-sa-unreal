#pragma once

// What the commands of the Los Santos story missions after SWEET4 ask of the game
// (ScriptCommandsStoryLs.cpp): SMOKE_1 (TWAR7), RYDER_1 (GUNS1) and the ones the story pilot
// reaches after them. CTheScripts' HUD switches are core state here; the rest are calls into the
// host's peds, cars, groups and effects with neutral defaults. docs/notes/story.ru.md.
#include "SaCoreExport.h"
#include "ScriptWorldBase.h"

#include <cstdint>
#include <string_view>

namespace sa::scm {

class SA_CORE_API ScriptStory : public ScriptWorldBase {
public:
    std::uint8_t radarZoom{};  // CTheScripts::RadarZoomValue (0xA444A3), SET_RADAR_ZOOM
    bool displayHud{true};     // CTheScripts::bDisplayHud (0xA444A0), DISPLAY_HUD

    // CPlayerPed::MakePlayerGroupDisappear (0x60A440) / MakePlayerGroupReappear (0x60A4B0) of
    // FindPlayerPed(-1).
    virtual void MakePlayerGroupDisappear(bool disappear);
    // CVehicle flags byte +0x868 bit 1 (set when the car must not be resprayed).
    virtual void SetCanRespray(std::int32_t car, bool can);
    // CVehicle +0x42D bit 0: the car leaves skid marks whenever it skids.
    virtual void SetAlwaysCreateSkids(std::int32_t car, bool on);
    virtual void RemoveAllTrains();                                  // CTrain::RemoveAllTrains (0x6F6AA0)
    // CPedIntelligence::SetSeeingRange and SetHearingRange (0x600BF0 / 0x600BE0); ped -1: every
    // mission ped (m_nCreatedBy 2) on the moving-entity list.
    virtual void SetSenseRange(std::int32_t ped, float range);
    // CAEPedSpeechAudioEntity::DisableAllPedSpeech / EnableAllPedSpeech (0x4E3EB0 / 0x4E3EC0).
    virtual void DisableAllPedSpeech(bool disable);
    // C3dMarkers::PlaceMarkerSet (0x725BA0): type 1, the given colour, alpha 228, pulse period
    // 2048, pulse fraction 0.1, rotation 0. `id` names the call site (the executable passes the
    // script's address plus its instruction pointer).
    virtual void DrawSphere(std::uint32_t id, Vec3 position, float radius);
    // CPed money (+0x756, a 16-bit count) and bMoneyHasBeenGivenByScript (bit 0x20000 of +0x470).
    virtual void SetCharMoney(std::int32_t ped, std::int16_t money);
    // CPedGroupIntelligence::m_TaskSeqId of a group (index 0..7); the sequence handle, -1 none.
    virtual void SetGroupSequence(int group, std::int32_t sequence);
    // CDecisionMakerTypesFileLoader::LoadDecisionMaker of a group decision maker
    // (GetGrpDMName(type), 0x600880); the handle as the executable makes it, `previous` peeked.
    virtual std::int32_t LoadGroupDecisionMaker(int type, std::int32_t previous, bool mission);
    // CWanted::m_bPoliceBackOff of the player; switching it on also stops all law enforcers in
    // their tracks (CWorld::StopAllLawEnforcersInTheirTracks, 0x566C10).
    virtual void SetPoliceIgnorePlayer(int player, bool on);

    // SMOKE_1 (TWAR7).
    // ENSURE_PLAYER_HAS_DRIVE_BY_WEAPON: only for a player in a vehicle (bInVehicle). A weapon in
    // slot 4 with less total ammo than `ammo` gets it (CPed::SetAmmo); an empty slot 4 gets
    // MICRO_UZI (28) with `ammo` (CPed::GiveWeapon), the saved weapon (+0x70C) becomes the
    // current one if it was none (55), and the Uzi is made current (CPed::SetCurrentWeapon).
    virtual void EnsurePlayerHasDriveByWeapon(int player, std::int32_t ammo);
    // CPlaceable::GetHeading (0x441DB0), radians, of the ped's vehicle when bInVehicle and it has
    // one, else of the ped.
    virtual float GetCharHeadingRadians(std::int32_t ped);
    // CPad::GetPad(player) +0x118 (the pad brakes the player's car).
    virtual void ApplyBrakesToPlayersCar(int player, bool on);
    // TheCamera.IsSphereVisible(ped bound centre, model col bound radius) (0x420D40).
    virtual bool IsCharOnScreen(std::int32_t ped);
    // CPed::OurPedCanSeeThisEntity(other, true) (0x5E1660).
    virtual bool HasCharSpottedChar(std::int32_t ped, std::int32_t other);
    // CVehicle::m_pLastDamageEntity (+0x50C): ped -1 asks for any ped; otherwise that ped, or its
    // vehicle when it sits in one.
    virtual bool HasCarBeenDamagedByChar(std::int32_t car, std::int32_t ped);
    // CTaskSimplePause(ms) as the ped's scripted task (GivePedScriptedTask, 0x465C20; ped -1
    // inside an open sequence).
    virtual void TaskPause(std::int32_t ped, std::int32_t ms);
    // CPedIntelligence +0xCC: the follow-node threshold distance.
    virtual void SetFollowNodeThresholdDistance(std::int32_t ped, float distance);
    // CTaskSimpleGunControl(no target, the point, ..., ms) (0x61F3F0): aim at a point.
    virtual void TaskAimGunAtCoord(std::int32_t ped, Vec3 position, std::int32_t ms);
    // A CTaskSimpleCarSetPedInAsPassenger (0x646FE0) with its warp flag (+0x1C) set; the door from
    // CCarEnterExit::ComputeTargetDoorToEnterAsPassenger(car, seat) for seat >= 0, else 0.
    virtual void TaskWarpIntoCarAsPassenger(std::int32_t ped, std::int32_t car, int seat);
    virtual void SetKindaStayInSamePlace(std::int32_t ped, bool on); // CPed, 0x470070
    // ThePaths.SwitchRoadsOffInArea(min, max, off 0, cars 1, back to original 1) (0x452C80).
    virtual void SwitchRoadsBackToOriginal(Vec3 min, Vec3 max);
    // CGameLogic::SetUpSkip (0x4423C0) and IsSkipWaitingForScriptToFadeIn (0x4416C0).
    virtual void SetUpSkip(Vec3 position, float heading, bool afterMission, std::int32_t car, bool finishedByScript);
    virtual bool IsSkipWaitingForScriptToFadeIn();
    // CPed +0x478 bit 0x8000.
    virtual void IgnoreHeightDifferenceFollowingNodes(std::int32_t ped, bool on);

    // RYDER_1 (GUNS1).
    virtual float GetCarHeadingRadians(std::int32_t car);           // CPlaceable::GetHeading
    // CMessages::AddMessageWithNumberQ(text, ms, flag, number, -1 x5, previousBrief) (0x69E360).
    virtual void PrintWithNumber(std::string_view key, std::int32_t number, int milliseconds, int flag,
        bool previousBrief);
    // CGarage::OpenThisGarage / CloseThisGarage (0x447D50 / 0x447D70) and
    // CGarages::IsGarageClosed (0x447D30) of CGarages::GetGarageNumberByName; an unknown name does
    // nothing (answers false).
    virtual void OpenGarage(std::string_view garage);
    virtual void CloseGarage(std::string_view garage);
    virtual bool IsGarageClosed(std::string_view garage);
    virtual void SwitchCarSiren(std::int32_t car, bool on);         // CVehicle +0x42D bit 7
    virtual bool IsObjectInWater(std::int32_t object);              // the object exists, +0x40 bit 0x100
    // CTaskSimpleShakeFist / CTaskSimpleScratchHead (0x690B80 / 0x48DF30): ped -1 adds it to the
    // open sequence; a ped gets the shake as a secondary behaviour (AffectSecondaryBehaviour 1, 4).
    virtual void TaskShakeFist(std::int32_t ped);
    virtual void TaskScratchHead(std::int32_t ped);
    // TASK_GOTO_CHAR: the time after the executable's mapping (-2 -> -1, -1 -> 50000).
    virtual void TaskGotoChar(std::int32_t ped, std::int32_t target, std::int32_t ms, float radius);
    // CTaskSimpleGunControl(target, no point, ..., 1, ms) (0x61F3F0).
    virtual void TaskAimGunAtChar(std::int32_t ped, std::int32_t target, std::int32_t ms);
    // CPedIntelligence::GetTaskHold: ped -1 asks every ped, object -1 any object.
    virtual bool IsCharHoldingObject(std::int32_t ped, std::int32_t object);
    // TASK_DRIVE_POINT_ROUTE_ADVANCED ped car speed p3 mode p5 (the mode after the executable's
    // mapping: 0 -> -1, 1 -> 415); the route is the one EXTEND_POINT_ROUTE built.
    virtual void TaskDrivePointRouteAdvanced(std::int32_t ped, std::int32_t car, float speed, std::int32_t p3,
        std::int32_t mode, std::int32_t p5);
    // CEventGlobalGroup::GetSoundLevel(ped or null, position) (0x4AB900).
    virtual float GetSoundLevelAtCoords(std::int32_t ped, Vec3 position);
    virtual void SetObjectAsStealable(std::int32_t object, bool on); // CObject +0x140 bit 0x2000
    // CRunningScript::SetCharCoordinates(ped, x, y, z, warp true, offset false).
    virtual void SetCharCoordinatesNoOffset(std::int32_t ped, Vec3 position);
    virtual void SetPlayerGroupToFollowNever(int player, bool on);  // CPlayerPed::ForceGroupToNeverFollow
};

} // namespace sa::scm
