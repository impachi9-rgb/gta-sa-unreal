#pragma once

#include "CoreMinimal.h"

#include "Cutscene.h"
#include "ScriptWorld.h"

#include <memory>
#include <vector>

class ASaBootstrapGameMode;
struct FScriptEntities;
class FSaScriptPedHost;
class FSaOddJobs;
class FSaScriptAirborne;
class ASaVehicle;
namespace sa::scm {
class ScriptVm;
}
namespace sa::ui {
class RadarWorld;
}
namespace sa {
struct TrafficCar;
struct CarAIControls;
}

// The game side of the mission scripts (docs/notes/scm-vm.ru.md): the ScriptWorld interfaces
// on the bootstrap game mode's systems. The player ped is CJ (PedPhysics, PlayerControl);
// the camera commands drive TheCamera's script modes (fixed position, point at, vector
// move/track) and CCamera's fade and widescreen; the cutscene commands drive FSaCutscene;
// PRINT_NOW and friends go to CMessages' brief list that the interface draws. Cars the
// scripts create are ASaVehicle actors that CVehicleRecording can drive; mission trains are
// CTrain's; other peds are drawn and moved by FSaScriptPedHost (docs/notes/script-entities.ru.md).
// Commands whose system is not ported yet log an error naming the command instead of being
// skipped quietly.
namespace sa::scm { class ScriptMissionSystems; }

class FSaScriptWorld
{
public:
    explicit FSaScriptWorld(ASaBootstrapGameMode& Mode);
    ~FSaScriptWorld();

    // The interfaces for ScriptVm::SetWorld, with the clock, weather and streamed scripts.
    sa::scm::ScriptWorld Interfaces();
    void SetVm(sa::scm::ScriptVm* Vm);

    // After CTheScripts::Process on each step: CCamera::ProcessFade, CMessages::Process and the
    // overlay (fade, widescreen borders, brief message) the interface draws.
    void Step();
    // Between the last two steps: the cars CVehicleRecording moves.
    void Draw(float Alpha);
    // CWorld::Process for the script cars an AI driver steers (SaBootstrapCarMission.cpp): each
    // one's ProcessControl with the controls of CCarCtrl::SteerAICarWithPhysics. After
    // StepParkedScriptBikes, which leaves them out (IsCarDrivenByAI).
    void StepCarMissions();
    bool IsCarDrivenByAI(const ASaVehicle* Car) const;
    // A script ped sits in the car's driver seat (CVehicle::m_pDriver).
    bool CarHasScriptDriver(const ASaVehicle* Car) const;
    // CVehicle::CanBeDeleted's occupants: a script ped (created by the mission) sits in the car.
    bool CarHasScriptOccupant(const ASaVehicle* Car) const;
    // A car a script created and has not released (m_nCreatedBy MISSION_VEHICLE).
    bool IsMissionCar(const ASaVehicle* Car) const;
    // The script peds in a car's seats, as CCarEnterExit reads them when the player takes it
    // (SaScriptCarJack.cpp). Peds the car jack already holds have left their seat.
    struct FCarOccupant
    {
        std::int32_t Handle{};
        std::int32_t Seat{-1};       // -1 the driver
        int32 DrawId{};              // its ambient ped (clump and actor)
        int32 DrawModel{-1};         // the model it is drawn with
        std::int32_t Model{};
        std::int32_t PedType{};
        float Health{};
        bool bDontDragMeOutCar{};
        bool bStayInCarOnJack{};
        bool bInPlayersGroup{};      // CPedGroups::AreInSameGroup with the player
        bool bScriptDecisionMaker{}; // SET_CHAR_DECISION_MAKER was used (not read by the port)
    };
    TArray<FCarOccupant> CarOccupants(const ASaVehicle* Car) const;
    // CTaskComplexEnterCar gives the ped CTaskComplexCarSlowBeDraggedOutAndStandUp as its primary
    // task (AddTaskPrimaryMaybeInGroup, which replaces the script's task: bClearTasks), or an
    // event makes it leave the car: the car jack moves and draws it until Release.
    void HoldForCarJack(std::int32_t Handle, bool bClearTasks);
    // Out of the car on foot (CTaskSimpleCarSetPedSlowDraggedOut / CTaskSimpleCarSetPedOut).
    void PutOutOfCarForCarJack(std::int32_t Handle, const sa::Vector3& Centre, float HeadingRadians);
    // The script ped host steps the ped again; bHoldPose keeps its clips as they are (no move
    // clip) until the next task or a release without it, as it gets up.
    void ReleaseFromCarJack(std::int32_t Handle, bool bHoldPose = false);
    bool IsScriptPed(std::int32_t Handle) const;
    // What CPedGroupMembership::Process reads of a script ped: its position and whether it is
    // alive; false when the handle names no script ped (SaBootstrapPedGroupMembership.cpp).
    bool ScriptPedGroupView(std::int32_t Handle, sa::Vector3& Position, bool& bAlive) const;
    // The car is gone (CCarCtrl removed it): its script handle no longer names a vehicle.
    void ForgetCarActor(const ASaVehicle* Car);
    // CVehicleRecording plays the car back without CarAI (bUseCarAI false): its ProcessControl
    // still runs in CWorld::Process, SaveOrRetrieveDataForThisFrame then restores its frame.
    bool IsCarPlayingRecording(const ASaVehicle* Car) const;
    // The player's driving task (TASK_CAR_DRIVE_TO_COORD / TASK_CAR_MISSION given to him in his
    // car): the controls CCarCtrl::SteerAICarWithPhysics sets for his car this step; false when
    // the pad drives it.
    bool PlayerCarAIControls(sa::CarAIControls& Out);
    // SET_PLAYER_CONTROL: the pad reaches the player.
    bool PlayerControl() const;
    // CPlayerInfo::m_nMoney of player 0 (ADD_SCORE and the money cheat).
    std::int32_t Money() const;
    void AddMoney(std::int32_t Amount);
    bool WideScreen() const;
    // CMessages::AddMessageQ(TheText.Get(Key), Time, Flag, bAddToBrief) and AddToPreviousBriefArray,
    // for the gang wars' messages.
    void AddMessageQ(const char* Key, std::uint32_t Time, std::uint16_t Flag, bool bAddToBrief);
    void AddToPreviousBrief(const char* Key);
    // CPlayerInfo::m_nMoney of player 0 (the scripts' ADD_SCORE; pickups add to it).
    std::int32_t& PlayerMoney();
    // A loaded game has its player ped (CPools::LoadPedPool): the scripts' player 0 exists.
    void PlayerLoaded();
    // The script camera's view for this frame (Unreal location, rotation, FOV); false while
    // TheCamera follows the player.
    bool CameraView(FVector& Location, FRotator& Rotation, float& Fov) const;
    // The entities radar blips point at, by script handle (CRadar::DrawEntityBlip).
    const sa::ui::RadarWorld* RadarWorld() const;
    // What CRadar::Draw3dMarkers (0x585BF0) reads of a blipped script car besides its position:
    // its model index and its CColModel bounding box max.z; false when the handle names no car
    // with a vehicle actor.
    bool CarBlipShape(std::int32_t Handle, std::int32_t& Model, float& BoxMaxZ) const;
    // The script handle of the player's ped (CPools::GetPedRef of FindPlayerPed).
    static constexpr std::int32_t kPlayerPed = 1;
    // CPedGroups and the player's group (null before the scripts made it), for the player's gang
    // (SaBootstrapPlayerGroup.cpp).
    sa::scm::ScriptMissionSystems* MissionSystems() const;
    // The script peds' host, which also runs the player's scripted tasks (SaScriptPlayerTasks.cpp).
    FSaScriptPedHost* PedHostPtr() const { return PedHost.get(); }

    class FGame;
    class FPlayers;
    class FPeds;
    class FVehicles;
    class FTasks;
    class FCamera;
    class FText;
    class FCutscenes;
    class FAudio;
    class FRadarWorld;
    class FMissions;
    class FStoryPilot;
    class FStuckCars;

private:
    // SaBootstrapCarMission.cpp: the vehicles a script car's AI sees, and one script car's AI.
    std::vector<sa::TrafficCar> CarMissionOthers() const;
    sa::CarAIControls SteerScriptCar(std::int32_t Key, const std::vector<sa::TrafficCar>& Others);

    ASaBootstrapGameMode& Mode;
    std::unique_ptr<FScriptEntities> Entities;
    std::unique_ptr<FSaScriptPedHost> PedHost;
    TSet<std::int32_t> RecordedCars; // script cars a recording moved: drawn by Draw
    std::unique_ptr<FGame> Game;
    std::unique_ptr<FPlayers> Players;
    std::unique_ptr<FPeds> Peds;
    std::unique_ptr<FVehicles> Vehicles;
    std::unique_ptr<FTasks> Tasks;
    std::unique_ptr<FCamera> Camera;
    std::unique_ptr<FText> Text;
    std::unique_ptr<FCutscenes> Cutscenes;
    std::unique_ptr<FAudio> Audio;
    std::unique_ptr<FRadarWorld> Radar;
    std::unique_ptr<FMissions> Missions; // CPedGroups, the wanted commands (ScriptMissionSystems)
    std::unique_ptr<FStuckCars> StuckCars; // CTheScripts::StuckCars' world (SaScriptStuckCars.cpp)

    std::unique_ptr<FSaOddJobs> OddJobs; // the vehicle odd jobs (SaBootstrapOddJobs.cpp)
    std::unique_ptr<FSaScriptAirborne> Airborne; // the parachute scripts (SaScriptAirborne.cpp)
    std::unique_ptr<sa::scm::ScriptVehicleMods> VehicleMods; // the mod commands (SaVehicleUpgrades.cpp)
    std::unique_ptr<FStoryPilot> Pilot; // -SaStoryPilot: a test player for off-screen story runs
    TSet<FString> Running; // script names active after the last step
    // -SaLaunchMission=<id>@<ms>: a test launch of a mission, as its trigger thread would.
    sa::scm::ScriptVm* LaunchVm{};
    int32 LaunchMission{-1};
    uint32 LaunchAt{};
    // -SaScriptJackCarAt=ms:x,y,heading[,passenger] (SaScriptCarJack.cpp): a mission car with a
    // Ballas driver (and passenger 0), for checks of the car jack of script peds (bug 309).
    void StepCarJackTestCar();
    bool bJackTestParsed{};
    bool bJackTestDone{true};
    uint32 JackTestAt{};
    sa::Vector3 JackTestPosition{};
    float JackTestHeading{};
    bool bJackTestPassenger{};
    bool bJackTestDriveBy{};
    // CTheScripts::UpsideDownCars: -SaUpsideDownCarAt and the log of what IS_CAR_STUCK_ON_ROOF
    // answers (SaBootstrapUpsideDownCars.cpp).
    void StepUpsideDownCars();
    bool bUpsideDownTestParsed{};
    bool bUpsideDownTestDone{true};
    uint32 UpsideDownTestAt{};
    sa::Vector3 UpsideDownTestPosition{};
    float UpsideDownTestHeading{};
    struct FUpsideDownSlot
    {
        std::int32_t Handle{-1};
        bool bStuck{};
    };
    FUpsideDownSlot UpsideDownSeen[6];
    // CTheScripts::StuckCars: -SaStuckCarAt and the log of what IS_CAR_STUCK answers
    // (SaScriptStuckCars.cpp).
    void StepStuckCars();
    bool bStuckTestParsed{};
    bool bStuckTestDone{true};
    bool bStuckTestWarp{};
    uint32 StuckTestAt{};
    sa::Vector3 StuckTestPosition{};
    float StuckTestHeading{};
    struct FStuckSlot
    {
        std::int32_t Handle{-1};
        bool bStuck{};
    };
    FStuckSlot StuckSeen[16];
    uint32 LastPositionLog{};
    // The script's own sprites and text (CTheScripts::IntroRectangles / IntroTextLines): logged
    // when a script starts and stops drawing them (the arcade games, bug 306).
    bool bScriptDrawingLogged{};
    uint32 LastWatchLog{};
};
