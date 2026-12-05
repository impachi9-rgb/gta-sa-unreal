#pragma once

#include <bitset>
#include "Components/PrimitiveComponent.h"
#include "GameFramework/GameModeBase.h"

#include "Async/Future.h"
#include "SaFrameRecorder.h"
#include "SaGltfAnimations.h"
#include "SaVehicle.h"
#include "SaTrainSession.h"
#include "SaVehicleSession.h"
#include "SaRouteDriver.h"

#include "AnimBlendClump.h"
#include "AnimBlendHierarchy.h"
#include "AnimManager.h"
#include "CameraCollision.h"
#include "CameraTransition.h"
#include "EntityLighting.h"
#include "ColourFilter.h"
#include "ClothesBuilder.h"
#include "ControllerConfig.h"
#include "MenuSettings.h"
#include "VehicleRecording.h"
#include "PedCombat.h"
#include "PedFall.h"
#include "PedJump.h"
#include "PedPhysics.h"
#include "PedWeapons.h"
#include "JetPack.h"
#include "IkChain.h"
#include "IkLookAt.h"
#include "UseGun.h"
#include "ThrowProjectile.h"
#include "Fight.h"
#include "SaPickups.h"
#include "SaScriptObjects.h"
#include "SaGarages.h"
#include "SaWaterState.h"
#include "SaWanted.h"
#include "SaRoadBlocks.h"
#include "SaPoliceHelis.h"
#include "CopPed.h"
#include "SaMissionSystems.h"
#include "SaPlayerDeath.h"
#include "SaveGame.h"

#include <memory>
#include <optional>
#include "SurfaceInfos.h"
#include "FollowCamera.h"
#include "PlayerControl.h"
#include "Duck.h"
#include "Stats.h"
#include "BikeRiderAnims.h"
#include "KnockOffBike.h"
#include "LoadingScreen.h"
#include "Blood.h"
#include "VehicleFx.h"
#include "CollisionWorld.h"
#include "BulletInfo.h"
#include "MouseTarget.h"
#include "BulletTraces.h"
#include "AccidentManager.h"
#include "VehicleAnimGroupData.h"
#include "WaitPedOutCar.h"
#include "PlayerGroup.h"
#include "SaEntityReferences.h"
#include "SpeedFx.h"
#include "CameraZoom.h"
#include "CullZones.h"
#include "Occlusion.h"
#include "DummyObjects.h"
#include "GameClock.h"
#include "HeliPresentation.h"
#include "GameTimer.h"
#include "StepRate.h"
#include "WeaponTickRate.h"
#include "TimeCycle.h"
#include "WaterLevel.h"
#include "WeaponFire.h"
#include "Photograph.h"
#include "MobilePhone.h"
#include "GangDriveBy.h"
#include "VehicleOccupantShot.h"
#include "Weather.h"
#include "Coronas.h"
#include "WorldRenderer.h"
#include "ObbeCamera.h"
#include "SaInterface.h"
#include "SaWorldStreamer.h"
#include "TagManager.h"
#include "EntryExits.h"
#include "PlayerGoToPoint.h"
#include "Population.h"
#include "CarCtrl.h"
#include "CarRails.h"
#include "VehicleFade.h"
#include "TrafficOccupants.h"
#include "CarHitsPed.h"
#include "PedWalkRoundCar.h"
#include "PedAvoidOtherPed.h"
#include "PedWalkRoundObject.h"
#include "PedWander.h"
#include "GangWars.h"
#include "Async/Future.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StreamableManager.h"
#include "UObject/StrongObjectPtr.h"
#include "SaScriptHost.h"
#include "SaWeaponContent.h"
#include "SaScriptWorld.h"
#include "SaAudio.h"
#include "SaCutscene.h"
#include "SaCheats.h"
#include "BulletImpact.h"
#include "VehicleDamage.h"

#include "SaBootstrapGameMode.generated.h"

class ASaWorldBatch;

// -SaCarFadeExe: traffic cars fade as in the executable (docs/notes/car-fade.ru.md).
bool SaCarFadeExe();
class ASaVehicle;
class UPoseableMeshComponent;
class UProceduralMeshComponent;
class FSaFxHost;
class FSaPedLookAt;      // SaIkLookAt.h
struct FSaPedAttractorUse; // SaBootstrapPedAttractorUse.cpp
class FSaIkLookAtWorld;
class UTexture2D;
class UMaterialInterface;
class FSaScriptShops;
class FSaBrainsWorld;
namespace sa::scm { class ScriptShops; struct ScriptWorld; }
namespace sa { class FireManager; class FireWorld; }
// A shot of a ped that is not the player (ASaBootstrapGameMode::FireNpcShot, bug 257): what
// CWeapon::Fire, FireInstantHit and DoBulletImpact read of the shooter and its target.
struct FNpcShot
{
    sa::Weapon* Weapon{};          // the shooter's active slot (m_aWeapons[m_nActiveWeaponSlot])
    sa::WeaponOwner Owner;         // CWeapon::Fire's ped
    sa::ShotShooter Shooter;       // FireInstantHit's ped
    sa::ShotEntity Target;         // FireInstantHit's target entity (id -1: none)
    bool HasTargetPos{};
    sa::Vector3 TargetPos{};
    sa::ImpactEntity Firer;        // DoBulletImpact's firer
    sa::VehicleDamager Damager;    // CVehicle::InflictDamage's damager
    sa::Matrix Matrix{};           // the shooter's matrix (the gun flash's parent)
    int32 Name{};                  // the script handle, for the log
};

// Script brains and the commands of the shop scripts (SaBootstrapBrains.cpp).
struct FSaBrainsHolder
{
    FSaBrainsHolder();
    ~FSaBrainsHolder();
    TUniquePtr<FSaBrainsWorld> World;
};
// The shops' side of the scripts (SaBootstrapShops.cpp), out of line so the game mode does not
// need its definition.
namespace sa { struct PedClothesDesc; }
struct FSaShopsHolder
{
    FSaShopsHolder();
    ~FSaShopsHolder();
    TUniquePtr<FSaScriptShops> World;
    // CPlayerPedData::m_pPedClothesDesc: the player's clothes exist with or without the scripts
    // (CPlayerPedData::AllocateData), the shops' commands write into this one.
    TUniquePtr<sa::PedClothesDesc> PlayerClothes;
};
class UMaterialInstanceDynamic;
class UMaterialParameterCollection;
class UCanvas;
class FSaGangWarsWorld;
// The scripts' CGangWars commands (SaBootstrapGangWars.cpp).
enum class EGangWarsCommand : uint8
{
    SetActive,           // 0x0879 SET_GANG_WARS_ACTIVE
    CanTriggerOnMission, // 0x08A3 CAN_TRIGGER_GANG_WAR_WHEN_ON_A_MISSION
    TrainingMission,     // 0x08AC SET_GANG_WARS_TRAINING_MISSION
    TrainingZone,        // 0x08B3 SET_ZONE_FOR_GANG_WARS_TRAINING
    SpecificZone,        // 0x090C SET_SPECIFIC_ZONE_TO_TRIGGER_GANG_WAR
    ClearSpecificZones,  // 0x090D CLEAR_SPECIFIC_ZONES_TO_TRIGGER_GANG_WAR
};

UCLASS()
class SAUNREAL_API ASaBootstrapGameMode : public AGameModeBase
{
    GENERATED_BODY()
    friend class FSaScriptWorld;
    friend class FSaGangWarsWorld;
    friend class FSaScriptShops;
    friend class FSaBrainsWorld;
    friend class FSaScriptPedHost;
    friend class FSaCheats;
    friend class FSaDebugMenu;
    friend class FSaScriptAirborne;
    friend class FSaVehicleUpgrades;

    friend class FSaGarageWorld;
    friend class FSaPedGunHost;
    friend class FSaThrowHost;
    friend class FSaThrownWorld;
    friend class FSaShotWorld;
    friend class FSaPedDuckHost;
    friend class FSaPedFightHost;
    friend class FSaAiFightHost;
    friend class FSaShotDamageHost;
    friend class FSaInCarDamageHost;
    friend class FSaPlayerShotDamageHost;
    friend class FSaScriptDriveByHooks;

    friend class FSaOddJobs;
    friend struct FSaTrafficLights;

public:
    // CCheat::m_aCheatsActive[Row] (SaCheats.h, also SaCheatActive for systems without the game mode).
    bool CheatActive(int32 Row) const { return Cheats && Cheats->Active(Row); }
    // CGangWars::GangWarGoingOn (0x443AA0) and GangWarFightingGoingOn (0x443AC0).
    bool GangWarGoingOn() const { return Streamed && Streamed->GangWars.GangWarGoingOn(); }
    bool GangWarFightingGoingOn() const { return Streamed && Streamed->GangWars.GangWarFightingGoingOn(); }
    // The vehicle and ped lists of the shot's CWorld::ProcessLineOfSight: every car of the peds'
    // world and every ambient ped's bone spheres, the nearest hit so far (Touch) as the limit.
    // bIncludeCarTyres (CWorld::bIncludeCarTyres): the cars' wheel spheres too (sa CarTyres.h).
    // bVehicles false: the peds only (a line test with vehicles off).
    bool ShotHitsVehiclesAndPeds(const sa::LineSegment& Line, sa::ColPoint& Point, float& Touch, sa::ShotEntity& Entity,
        std::int32_t Ignore, bool bIncludeCarTyres = false, bool bVehicles = true);
    ASaVehicle* ShotVehicle(std::int32_t Id) const;
    // CWeapon::GenerateDamageEvent(ped, the player, weapon, damage, piece, direction) on an ambient ped.
    bool ShootAmbientPed(int32 WorldId, std::int32_t Weapon, std::int32_t Damage, std::int32_t Piece,
        std::int32_t Direction);
    // CDraw::CalculateAspectRatio (0x6FF420): 16:9 with the menu's widescreen on, else 5:4
    // while TheCamera's widescreen borders are on (cutscenes), else 4:3.
    float DrawAspectRatio() const;
    // The drawn camera's near clip plane in metres (RwCameraSetNearClipPlane), 0 for Unreal's own.
    float DrawNearClip() const { return DrawnNearClip; }
    // Bug 336, ADR 0173: an instant jump of the drawn camera (RestoreWithJumpCut, the look behind
    // or aside and its release). The next drawn view is a camera cut (USaLocalPlayer): Unreal
    // ignores the last frame's occlusion and temporal history for it. Why is a string literal.
    void RequestCameraCut(const TCHAR* Why) { PendingCameraCut = Why; }
    const TCHAR* TakeCameraCut()
    {
        const TCHAR* Why = PendingCameraCut;
        PendingCameraCut = nullptr;
        return Why;
    }
    // -SaWindowAspect: the view window follows the game window's shape (see DrawAspectRatio).
    bool bWindowAspect{};
    // -SaMouseUniform: the aim camera's vertical mouse turn follows the menu's sensitivity (see
    // AimMouseAccelVertical).
    bool bUniformMouse{};
    // -SaCameraNoTransition: a new camera mode is shown at once instead of the flight of
    // CCamera::StartTransition (the port's behaviour before the transition, for comparison).
    bool bCameraNoTransition{};
    bool bCameraBetaLog{};          // -SaCameraBetaLog: the ped camera's mode, angles and the ped's heading each frame
    float AimMouseAccelVertical() const;
    ASaBootstrapGameMode();
    // The player ped's CPed health fields (m_fHealth, m_fMaxHealth, m_fArmour), for the HUD.
    float PedHealth() const { return PedPhysics.health; }
    float PedMaxHealth() const { return PedPhysics.maxHealth; }
    float PedArmour() const { return PedPhysics.armour; }
    // CPlayerPedData::m_fBreath and its maximum (STAT_MOD_AIR_IN_LUNG), for the HUD's air bar.
    float PedBreath() const { return PedPhysics.breath; }
    float PedMaxBreath() const { return PlayerStats.GetFatAndMuscleModifier(8); }
    // CPedIntelligence holds CTaskComplexDie: the ped is dying or dead (no respawn yet).
    bool PedDead() const { return PedIntelligence && PedIntelligence->Dying(); }
    void StartPlay() override;
    void EndPlay(const EEndPlayReason::Type Reason) override;
    void Tick(float DeltaSeconds) override;
    // ASaHud: the HUD or the pause menu (FSaInterface) on the frame's canvas.
    void DrawInterface(UCanvas* Canvas);
    // ASaHud: the camera's white flash (CSpecialFX::Render2DFXs), and no HUD while a photograph
    // is being taken (CHud::Draw returns while CWeapon::ms_bTakePhoto is set).
    void DrawPhotoFlash(UCanvas* Target) const;
    bool PhotoHidesHud() const { return Photo.takePhoto || !PhotoPendingFile.IsEmpty(); }
    // -SaFps: the frame rate panel in the top-left corner, over the game's interface.
    void DrawFpsOverlay(UCanvas* Canvas) const;
    // ASaHud: the debug menu (SaBootstrapDebugMenu.cpp, docs/notes/debug-menu.ru.md), over everything.
    void DrawDebugMenu(UCanvas* Canvas) const;
    void PrepareHelpBox();
    void InitPlayerStats();
    void SyncPlayerStatsInputs();
    void ApplyPlayerStats(bool HealthChanged=false);
    float HelpBoxStatValue(std::uint16_t Id);
    void TickStatMessageOption();
    bool StatMessageOptionDone = false;
    void StepPlayerStats();
    void IncrementPlayerStat(std::int32_t Stat,float Amount);
    void SetPlayerStat(std::int32_t Stat,float Value);
    void LogPlayerStats(const TCHAR* What) const;
    sa::Stats PlayerStats;
    int32 LastLoggedWeaponType{-1}, LastLoggedWeaponSkill{-1};
    void FlushHelpBoxAudio();
    // The cutscene manager for the script engine (LOAD_CUTSCENE ... CLEAR_CUTSCENE); nullptr
    // without -SaContentRoot. -SaCutscene=<name> plays one at start.
    FSaCutscene* Cutscene() const { return CutscenePlayer.Get(); }

private:
    void LoadTimeCycle();
    void LoadCullZones();
    // SaBootstrapOcclusion.cpp: the occl sections of the level IPLs, and COcclusion's
    // ProcessBeforeRendering for this frame's camera (nullptr with -SaNoOcclusion).
    void LoadOccluders();
    const sa::Occlusion* PrepareOcclusion(const sa::Vector3& Position, const sa::Vector3& Right,
        const sa::Vector3& Forward, const sa::Vector3& Up, float Fov, int32 Width, int32 Height, int32 WalkFrames);
    void LoadWater();
    void BuildCollision();
    bool LoadBikeRiderAnimations();
    bool LoadVehicleEntryAnimations(int32 Group); // the vehicle anim group's anim block
    void StartVehicleSitting(float Blend);
    void PlaceBikeRider();
    void ApplyBikeRiderHands(TArray<FTransform>& Bones, const FTransform& PedRoot, float Alpha);
    void StepBikeRider(const sa::VehicleFrameInput& Input);
    // The bike's CEventKnockOffBike of the step and its answer (SaBootstrapKnockOffBike.cpp,
    // docs/notes/knock-off-bike.ru.md); SetPlayerKnockedOffBike is CEventKnockOffBike::SetPedOutCar.
    void ApplyBikeKnockOff(const sa::BikeRiderAnimsState& RiderAnims);
    void KnockOffBikeRider(const sa::KnockOffBikeEvent& Event, const TCHAR* Source);
    void SetPlayerKnockedOffBike();
    // CLEAR_CHAR_TASKS_IMMEDIATELY on the player (CPedIntelligence::FlushImmediately): in a
    // vehicle, CTaskSimpleCarDrive::MakeAbortable at the immediate priority (0x63C670) sets him out
    // at once through CTaskSimpleCarSetPedOut. False when he was on foot.
    bool ScriptSetPlayerOutOfVehicle();
    void SpawnPed();
    void UpdatePed();
    sa::PlayerControlInputs PedControlInputs() const;
    void BuildCjBody(const FString& ContentRoot);
    // CClothes::RebuildPlayer during the game (BUILD_PLAYER_MODEL): CJ's body from the clothes of
    // CPlayerPedData::m_pPedClothesDesc (SaBootstrapBrains.cpp).
    void RebuildCjBody();
    // CClothes::RebuildPlayerIfNeeded (0x5A8390): rebuild when CStats fat or muscle differ from
    // the descriptor's; called where the executable calls it (SaBootstrapStats.cpp).
    void RebuildCjBodyIfNeeded(const TCHAR* Caller);
    FString CjContentRoot;
    void SkinCjBody(const TArray<FTransform>& Skin, const FQuat& DrawnRotation);
    void UpdateMovingObjects();
    void LoadMenuSettings();
    // The port's own user files (SaUserFiles.h): where sa_unreal.set and the saved games are read
    // and written.
    static FString UserFilesDirectory();
    // RwD3D9ChangeMultiSamplingLevels: the applied menu level, for F10's "Game menu" anti-aliasing
    // (deferred has no MSAA, ADR 0159).
    void ApplyAntialiasing();
    // RwTextureGtaStreamRead's anisotropy (0x730F79): the effects quality as r.MaxAnisotropy.
    void ApplyAnisotropy();
    // CMenuManager::SaveSettings into the settings file LoadMenuSettings read.
    void SaveMenuSettings();
    void LoadSettingsIni();
    void SaveSettingsIni();
    void PlaceCamera();
    void UpdateWorldParameters();
    sa::Vector3 GtaCamera(sa::Vector3* Forward) const;
    void BuildRenderer();
    void UpdateRenderer(float FarClip, float TimecycleLodDistMult);
    // Roadmap P7: the whole level streamed from the player's content (a level without baked
    // world batches). Null for the baked crops. UpdateStreamedWorld draws each frame (and
    // loads the scene at the start); StepStreamedWorld is the game step's part: entries and
    // exits, CStreaming::Update, CPopulation and CCarCtrl.
    void UpdateStreamedWorld(const sa::RendererInputs& Inputs, float TimecycleLodDistMult);
    void StepStreamedWorld();
    void FlyRoute();
    TUniquePtr<FSaWorldStreamer> Streamer;
    TArray<FVector> RoutePoints; // -SaFlyRoute= GTA metres, flown in -SaFlythrough= seconds
    // The flythrough camera's velocity (GTA m/s), which -SaFlyAsCar hands CStreaming::Update as
    // the player's vehicle speed (the prefetch of bug 151 follows a car, not a camera).
    FVector FlyVelocity{FVector::ZeroVector};
    // The streaming draw distance factor of bug 151 (FSaWorldStreamer::DrawDistanceBoost), 1
    // without the streamed world.
    float StreamDrawBoost() const;
    double StreamFrameMsMax{};
    bool bStreamSceneLoaded{};
    // A cutscene loaded before the world's first LoadScene (-SaCutscene at start): its offset's
    // LoadScene runs right after that one.
    bool bCutsceneLoadScenePending{};
    std::uint8_t CurrArea{};               // CGame::currArea (-SaArea= at start)
    void ApplyEntryExit(const sa::EntryExitTeleport& Teleport);
    // CEntryExitManager::Update on the host (SaBootstrapInteriors.cpp, docs/notes/interiors.ru.md):
    // the transition's walk, fixed camera, pad lock, fades and the teleport. True when the player
    // was moved this step (the streaming step then waits for the next one).
    bool UpdateEntryExits(const sa::Vector3& Player, const sa::Vector3& Camera, const sa::Vector3& CameraForward);
    // CTaskComplexGotoDoorAndOpen's walk in place of CTaskSimplePlayerOnFoot.
    bool PedGoToEntryExit(const sa::PlayerControlInputs& In, sa::PlayerControlOutputs& Out);
    // CCamera::SetCamPositionForFixedMode + TakeControlNoEntity of TransitionStarted.
    bool EntryExitCameraView(FVector& Location, FRotator& Rotation, float& Fov) const;
    bool bEnexControlsOff{};    // CPad::DisablePlayerControls bit 8 (bPlayerOnInteriorTransition)
    bool bEnexWalk{};
    sa::GoToPointTask EnexWalk;
    bool bEnexCamera{};
    sa::Vector3 EnexCameraPosition{}, EnexCameraLookAt{};
    uint32 EnexLoggedOnce{};    // bits: what of the transition the host does not do, logged once
    // Markers whose box held the player without a transition, logged once each (bug 249).
    TSet<int32> EnexRefusalsLogged;
    // SWITCH_ENTRY_EXIT (0x07FB) on the streamed world's markers.
    void ScriptSwitchEntryExit(const std::string& Name, bool Enable);
    // The scripts' SET_AREA_VISIBLE and LOAD_SCENE on the streamed world (no-ops without it).
    void ScriptSetArea(int Area);
    int ScriptArea() const { return CurrArea; }
    void ScriptLoadScene(const sa::Vector3& Position);
    void CutsceneLoadScene();
    // CPopulation over the streamed world (CPopCycle, CTheZones, ThePaths, ped groups).
    void LoadPopulation(const FString& ContentRoot);
    void LoadPopulationZones();
    bool LoadPedBaseAnimations(const FString& ContentRoot);
    void UpdatePopulation(const sa::RendererInputs& Inputs);
    // Ambient cars (SaBootstrapTraffic.cpp): CStreaming's car models read on worker threads,
    // CCarCtrl::GenerateRandomCars and the distance removal; the cars stand where they are made.
    void LoadTraffic(const FString& ContentRoot, std::vector<sa::PopulationModel>& Models);
    void UpdateTraffic(const sa::RendererInputs& Inputs);
    // CWorld::Process for the traffic, in two stages around the joint collision passes
    // (StepVehiclesJointly): the AI and ProcessControl of each car, then what follows its step
    // (the lighting, the drawn pose, the crew and the lights).
    bool TrafficStepsNow() const;
    void StepTrafficControl();
    void FinishTrafficStep();
    struct FTrafficStepped
    {
        int32 Index = INDEX_NONE;     // in FStreamedState::TrafficCars
        int32 Id = 0;
        sa::Vector3 Before{};         // where the step began, for the distance driven
        bool bRails = false;          // stepped on rails (STATUS_SIMPLE)
    };
    TArray<FTrafficStepped> TrafficStepped;
    void DrawTraffic(float Alpha);
    // Ambient peds (SaBootstrapGameMode.cpp): the actor with its poseable mesh and walk clip, the
    // step's animation and pose, and the pose drawn between the last two steps.
    // bAddToPedWorld false: no CPed of the peds' world (the scripts' peds, SaScriptPeds.cpp).
    // InCarAnim from InCarGroup (CCarEnterExit::AddInCarAnim: group 0, or a bike's ride group).
    AActor* SpawnAmbientPed(const sa::PopulationPed& Ped, USkeletalMesh* Mesh, int32 InCarAnim = -1, bool bAddToPedWorld = true,
        int32 InCarGroup = 0);
    // A bike's CRideAnimData group as CBike's / CBmx's constructor sets it (from the model's
    // animation block), with that block loaded; -1 for another vehicle or a missing block
    // (SaBootstrapBikeRider.cpp).
    int32 BikeRideGroup(ASaVehicle& Car);
    // CCarEnterExit::AddInCarAnim (0x64F720) for an occupant drawn by the host: a bike's
    // BIKE_RIDE of its ride group, otherwise the car's sitting clip.
    sa::InCarAnimation OccupantInCarAnimation(ASaVehicle& Car, int32 Seat);
    // CPed::SetPedPositionInCar (0x5DF910) in the car's drawn frame: a bike's seat in its lean
    // matrix (DrawnChassis draws the lean), a car's PedPositionInCar.
    FTransform OccupantSeatTransform(const ASaVehicle& Car, int32 Seat) const;
    void StepAmbientPed(const sa::PopulationPed& Ped, bool bWalking, float StepSeconds);
    void DrawAmbientPeds(float Alpha);
    // CPed::Say of an ambient ped (FSaAudio::PedSay) and the speech its step asked for.
    void AmbientPedSay(int32 PedId, int32 Context, float Probability = 1.f);
    // The physics of an ambient ped (SaBootstrapAmbientPeds.cpp,
    // docs/notes/ambient-ped-physics.ru.md): a CPed of the peds' world with its own
    // CPedIntelligence and damage state. Cars knock it down, the player's ped and other peds
    // collide with it; while no task holds it, it wanders its path as before.
    struct FAmbientPedPhysics
    {
        sa::PedPhysicsState State;
        sa::PlayerPedState Player;              // what PedJumpContext asks for; unused by a ped that is no player
        sa::PedDamageWorld Damage;
        sa::PedIntelligence Intelligence;
        TUniquePtr<sa::PedJumpContext> Context; // refers to the members above and the ped's clump
        int32 PopulationId{};
        int32 Model{-1};
        bool bSafeAfterFrame{};                 // in a safe position when its own frame ended
        bool bTasked{};                         // a task tree (fall, get up, die) ran last step
        bool bDead{};
        uint32 BodyLogMs{};                     // -SaBodyLog: the last line's game time
        bool bBodyPartLogged{};                 // RemoveBodyPart's node was logged
        bool bStanding{};                       // -SaTestPedAt: stands where it was put
        bool bTouchedByPlayer{};                // logged once
        std::int32_t LastTaskType{-1};
        // The reactions (SaBootstrapPedReactions.cpp).
        float HeadingChangeRate{7.5f};          // CPedStats::m_fHeadingChangeRate, degrees per time step
        float HeadingTurnFactor{0.1f};          // CPed +0x564 (0.1 from CPed::CPed, 0x5E8238): the turn's ramping share (bug 320)
        std::uint32_t LastResponses{};          // PedIntelligence::responses already logged
        bool bReacting{};                       // a response task of the reactions is the active task
        std::int32_t ReactionRoot{-1};
        std::int32_t MoveAnim{-1};              // the move state whose clip is blended in, -1 none
        float ReactionStartDistance{};          // from the player when the response began (log)
        // The fight (SaBootstrapPedCombat.cpp, docs/notes/ped-combat.ru.md): the ped's weapons,
        // TASK_SECONDARY_ATTACK and what the combat tasks read of it.
        sa::PedWeapons Weapons;
        sa::PedCombatProfile CombatProfile;
        sa::PedCombatAttack Combat;
        std::int32_t LoggedDecisions{};         // damage decisions already logged
        std::int32_t LoggedNotPorted{};         // the not-ported task last logged
        std::uint32_t LoggedAttacks{};
        std::int8_t LoggedStrikeMove{-1};       // diagnostic: the move whose strike point was logged
        bool bFightLogged{};
        bool bDecisionMakerForced{};
        // Getting round a car in the way (SaBootstrapPedAvoidance.cpp, docs/notes/ped-avoidance.ru.md):
        // CVehiclePotentialCollisionScanner and the CTaskComplexWalkRoundCar it starts.
        sa::VehiclePotentialCollisionScanner CarScanner;
        TUniquePtr<sa::WalkRoundCar> WalkRound;
        int32 WalkRoundPoint{};                 // CTaskComplexFollowPointRoute's current point
        // Getting round another ped (bug 247): CPedIntelligence::ProcessStaticCounter and the
        // CTaskComplexAvoidOtherPedWhileWandering a CEventPotentialWalkIntoPed starts.
        sa::StaticCounter StaticCounter;
        TUniquePtr<sa::AvoidOtherPedWhileWandering> AvoidPed;
        uint32 AvoidStandUntil{};               // CTaskSimpleStandStill's end
        // Getting round an object in the way (bug 247): CObjectPotentialCollisionScanner and the
        // CTaskComplexWalkRoundObject a CEventPotentialWalkIntoObject or CEventObjectCollision starts.
        sa::ObjectPotentialCollisionScanner ObjectScanner;
        TUniquePtr<sa::WalkRoundObject> WalkRoundObject;
        int32 WalkRoundObjectPoint{};           // CTaskComplexFollowPointRoute's current point
        uint32 WalkRoundObjectStandUntil{};     // CTaskSimpleStandStill's end
        // The CEventVehicleCollision or CEventObjectCollision the collision scan of this step
        // raised (PedProcessFirst), answered by the wander's next step.
        std::int32_t PendingCollisionEntity{-1};
        bool bPendingObjectCollision{};
        sa::VehicleCollisionEvent PendingVehicleCollision;
    };
    // The reactions of the ambient peds to the player's shots, aimed gun and vehicle
    // (SaBootstrapPedReactions.cpp, docs/notes/ped-reactions.ru.md).
    TUniquePtr<sa::PedDecisionMakers> PedDecisions; // on the heap: 60 KB of tables
    sa::PedTypes PedTypeTable;
    sa::PedReactionWorld PedReactions;
    bool PedReactionsLoaded{};
    bool bPushedVehicleDriven{};                // -SaVehiclePushDriven
    void LoadPedReactions(const FString& ContentRoot);
    bool ResolvePedThreat(const sa::PedThreat& Threat, sa::PedThreatState& State);
    void SetupAmbientPedReactions(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped);
    void AddAmbientPedEvent(const sa::PedReactionEvent& Event, int32 OnlyPopulationId);
    // The ped cheats (SaBootstrapPedCheats.cpp, docs/notes/cheats.ru.md).
    void CheatPedsAttackPlayer();
    void CheatMayhem();
    void CheatNewAmbientPed(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped);
    // CGameLogic::LaRiotsActiveHere (0x441C10) at the player's coordinates.
    bool LaRiotsActiveHere() const;
    // CGangWars (SaBootstrapGangWars.cpp, docs/notes/gang-wars.ru.md).
    void UpdateGangWars(const sa::Vector3& PlayerCoors, bool bHeliOrPlane);
    void ApplyGangWarsTestOptions(FSaGangWarsWorld& World);
    void GangRadarAreas(std::vector<sa::ui::RadarArea>& Areas) const;
    void GangWarsKill(std::int32_t PedType, bool bPlayerInVehicle);
    void ScriptGangWars(EGangWarsCommand Command, std::int32_t Value, std::string_view Zone);
    void GangWarsMissionCleanup();
    void GangWarsPlayerWastedOrBusted();
    sa::Vector3 GangWarsPlayer{}; // FindPlayerCoors of the last UpdateGangWars
    void PedGunShotEvent(const sa::Vector3& Start, const sa::Vector3& End, bool bNoSound);
    void PedGunAimedEvent(int32 PopulationId); // CEventGunAimedAt from the player
    void PedDangerScan();
    void StepAmbientPedReaction(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped, sa::AnimBlendClump& Clump);
    // The answer to damage and the melee AI (SaBootstrapPedCombat.cpp, docs/notes/ped-combat.ru.md).
    void SetupAmbientPedCombat(FAmbientPedPhysics& Physics);
    void StepAmbientPedCombat(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped, sa::AnimBlendClump& Clump);
    bool DamagePlayerFromPed(FAmbientPedPhysics& Attacker, std::int32_t Weapon, std::int32_t Amount, std::int16_t Piece,
                             std::uint8_t Direction);
    void CreateAmbientPedPhysics(const sa::PopulationPed& Ped, bool bStanding);
    void RemoveAmbientPedPhysics(int32 PopulationId);
    // One step of an ambient ped with physics; false when the ped has none (the caller moves it
    // along its path without collision, as before).
    bool StepAmbientPedPhysics(sa::PopulationPed& Ped, float StepSeconds);
    void SnapshotAmbientPed(const sa::PopulationPed& Ped);
    FAmbientPedPhysics* FindAmbientPedPhysics(const sa::PedPhysicsState& Ped);
    void SpawnTestPed();
    // -SaTestCrowd=x,y,count: that many wandering ambient peds put round x, y (checks, profiles).
    void SpawnTestCrowd();
    // CShadows casts the peds' shadows onto buildings only (CastShadowEntityXY): a ped's mesh is
    // marked in the custom stencil (r.CustomDepth=3) and the shadow materials leave it out, so a
    // ped's real-time shadow no longer darkens its own back (bug 80).
    static constexpr int32 kNoPedShadowStencil = 1;
    static void MarkNoPedShadow(UPrimitiveComponent& Mesh)
    {
        Mesh.SetRenderCustomDepth(true);
        Mesh.SetCustomDepthStencilValue(kNoPedShadowStencil);
    }
    // The walk round a car (SaBootstrapPedAvoidance.cpp): the scan of a walking ped, and the
    // task's step; true while the task moves the ped (WalkX, WalkY this step's way).
    void ScanAmbientPedForCars(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped, const sa::PedWander& Wander);
    // CWorld::ProcessLineOfSight(start, end, buildings, vehicles, peds, objects) as the route round
    // a car asks it (CPedGeometryAnalyser): the collision world's lists, then the peds' collision
    // spheres other than Self's, the nearest hit wins; CarId is the entity the route goes round.
    sa::pedgeometry::LineHit PedLineOfSight(const sa::Vector3& Start, const sa::Vector3& End, std::int32_t CarId,
        const sa::PedPhysicsState* Self);
    // CPed::CalculateNewVelocity's heading turn (sa::CalculateNewHeading, 0x5E4C50) of an ambient
    // ped: the current heading towards the aiming one at the stats' rate times RateMultiplier.
    void TurnAmbientPedHeading(FAmbientPedPhysics& Physics, float RateMultiplier);
    bool StepAmbientPedWalkRound(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped, float StepSeconds,
        float& WalkX, float& WalkY);
    // The walk round another ped (SaBootstrapPedAvoidance.cpp, bug 247): the ped scanner's 16
    // nearest peds, the scan of a walking ped, and the avoid task's step (true while it walks).
    sa::AvoidPedList AmbientPedScanner(const sa::PedPhysicsState& Self) const;
    sa::AvoidPed AvoidPedOf(const sa::PedPhysicsState& Other) const;
    void ScanAmbientPedForPeds(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped, const sa::PedWander& Wander);
    bool StepAmbientPedAvoidPed(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped, float StepSeconds,
        float& WalkX, float& WalkY);
    // The walk round an object and the ped's own response to touching a car or an object
    // (SaBootstrapPedAvoidance.cpp, bug 247).
    std::int32_t NearestPedObject(const sa::Vector3& P);
    bool PedObjectTarget(std::int32_t Entity, sa::WalkRoundObjectTarget& Out);
    void ScanAmbientPedForObjects(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped, const sa::PedWander& Wander);
    bool StartAmbientPedWalkRoundObject(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped, std::int32_t ObjectId,
        std::int32_t MoveState, const sa::Vector3& Target, const TCHAR* Why);
    bool StepAmbientPedWalkRoundObject(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped, float StepSeconds,
        float& WalkX, float& WalkY);
    bool StartAmbientPedWalkRoundCar(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped, ASaVehicle* Car,
        std::int32_t MoveState, std::int32_t ForceDirection, const sa::Vector3& Target, const TCHAR* Why);
    void QueueAmbientPedCollisionEvent(FAmbientPedPhysics& Physics, const sa::PedPhysicsState& Ped, std::int32_t Entity,
        float Intensity);
    void AnswerAmbientPedCollisionEvent(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped, const sa::PedWander& Wander);
    void ScanAmbientPedWanderNodes(FAmbientPedPhysics& Physics, sa::PedWander& Wander);
    void ReportPlayerAgainstPeds();
    // One ambient car: its actor and model id.
    struct FTrafficCar
    {
        TWeakObjectPtr<ASaVehicle> Actor;
        int32 Model{-1};
        int32 Type{-1};             // the popcycle car type it was made as (13 police: a law enforcer)
        sa::AutoPilot Pilot;        // the car's CAutoPilot (CarAI.h)
        sa::RailsCar Rails;         // what CCarCtrl::UpdateCarOnRails keeps of the car on rails
        int32 Id{};
        sa::TrafficCrew Crew;
        sa::VehicleHorn Horn;       // the car's horn counter, pattern and timer (CarHorn.h)
        const void* AudioKey{};     // its CAEVehicleAudioEntity in FSaAudio (the actor it was made for)
        sa::VehicleFade Fade;       // its clump alpha (VehicleFade.h, docs/notes/car-fade.ru.md)
        bool bFadeStartedInView{}; // its fade-in began on screen: only then the smooth fade shows at every distance (bug 336)
    };
    // -SaCaptureCarFade (diagnostic): while the watched car fades in, the camera looks at it from
    // 12 m, front left, so the frame series shows it (the game's own camera before and after).
    void AimTrafficFadeCapture();
    void CreateTrafficCrew(FTrafficCar& Entry, int32 Rating);
    // CAutomobile::ProcessControl's audio and horn for a traffic car (docs/notes/traffic-audio.ru.md):
    // the start of the step serves its audio entity; after the AI, PlayHornIfNecessary.
    void ServeTrafficAudio(FTrafficCar& Entry, ASaVehicle& Car);
    // cTransmission::CalculateGearForSimpleCar for a traffic car on rails (SaBootstrapSimpleCarGear.cpp,
    // docs/notes/core-host-usage.ru.md): its gear follows CAutoPilot::m_fActualSpeed / 50.
    void StepSimpleCarGear(FTrafficCar& Entry, ASaVehicle& Car);
    void TrafficHorn(FTrafficCar& Entry, std::uint8_t Status);
    void StepTrafficCrew(FTrafficCar& Entry, float StepSeconds);
    void StepInCarDeath(FTrafficCar& Entry, int32 Seat); // SaBootstrapBodies.cpp: CTaskComplexDieInCar
    void RemoveTrafficCrew(FTrafficCar& Entry);
    void RequestTrafficPed(int32 Model);
    // Starts reading vehicles/<name>.glb for a car model (CStreaming::RequestModel); false when
    // the model has no automobile entry or is loaded or being read.
    bool RequestTrafficCarModel(int32 Model);
    // CStreaming::StreamCopModels (0x40A150) for the current level, or LoadInitialPeds' call.
    void StreamCopModels(bool bInitial);
    // The skin of a ped model read from its GLB on a worker thread, started with the read of its
    // mesh, so that the first ped of the model does not parse the file on the game thread.
    struct FPedSkinRead
    {
        TMap<FString, FTransform> Rest;
        TMap<int32, FString> BoneNodes;
        TArray<FSaSkinJoint> Joints;
        FString Error;
        bool bOk{};
    };
    void StartPedSkinRead(int32 Model);
    void PlaceTrafficCrewCamera(); // -SaTrafficCrewCamera: diagnostic offscreen view only.
    // Taking an occupied car (SaBootstrapCarJack.cpp, docs/notes/carjack.ru.md): a ped the
    // player pulled out or one leaving the car, from its in-car seat to a ped on foot.
    struct FCarJackPed
    {
        int32 OccupantId{};             // the ambient ped while it sits in the car
        int32 Model{-1};
        int32 PedType{4};
        TWeakObjectPtr<ASaVehicle> Car;
        int32 Door{};                   // the door it leaves by
        int32 Anim{-1};                 // the anim that takes it out (CAR_jacked*, CAR_getout*)
        int32 Event{};                  // CEventDraggedOutCar (7) or CEventPedEnteredMyVehicle (17)
        std::int32_t Task{200};         // the decision maker's task for the event
        bool bWasDriver{};
        float DelaySeconds{};           // a passenger's wait before it gets out
        int32 Stage{};                  // 0 waiting, 1 the anim out, 2 getting up, 3 done
        int32 PopulationId{INDEX_NONE}; // the ped on foot it becomes
        // A script ped (bug 309): its script handle, 0 for a traffic occupant. It stays the
        // script's ped out of the car (OccupantId is its drawn ambient ped throughout).
        std::int32_t ScriptPed{};
        float Health{100.f};            // the script ped's CPed::m_fHealth
    };
    TArray<FCarJackPed> CarJackPeds;
    int32 NextCarJackPedId{-200000};
    bool IsTrafficCar(const ASaVehicle* Car) const;
    // CVehicle::SetupLighting (0x553F20) for one car: sa::SetupLightingForEntity with the car's
    // contact surface brightness and bRenderScorched, handed to its materials.
    void LightVehicle(ASaVehicle& Car, const sa::FrameLights& Frame);
    void TakeTrafficCar(ASaVehicle* Car, FSaVehicleSession& Session);
    sa::CarDoorVehicle CarDoorVehicleOf(const ASaVehicle& Car, const FSaVehicleSession& Session) const;
    // CVehicleAnimGroupData (VehicleAnimGroupData.h, SaBootstrapCarJack.cpp): m_vehicleAnimGroups,
    // set from handling.cfg's anim group lines as cHandlingDataMgr::LoadHandlingData does, with
    // ComputeAnimDoorOffsets' lazily filled door offsets. A cache, so the const queries fill it.
    std::span<sa::VehicleAnimationGroup> VehicleAnimGroupData(const ASaVehicle& Car) const;
    int32 VehicleAnimGroupIndex(const ASaVehicle& Car) const; // pHandling->AnimGroup
    int32 VehicleGroupForAnim(const ASaVehicle& Car, int32 Anim) const; // GetGroupForAnim 0x639FC0
    sa::Vector3 VehicleAnimDoorOffset(const ASaVehicle& Car, int32 Kind) const; // GetAnimDoorOffset 0x645600
    mutable std::array<sa::VehicleAnimationGroup, 30> VehicleAnimGroupTable{};
    mutable bool bVehicleAnimGroupTableSet{};
    mutable bool bVehicleAnimDoorOffsetWarned{};
    sa::CarDoorWorld CarDoorWorldFor(const ASaVehicle& Car);
    bool ChoosePlayerCarDoor(bool bLog = true); // CCarEnterExit::GetNearestCarDoor for the player's press
    void StartCarJack();                // after the door is open: the pull-out, if a seat is taken
    // CTaskSimpleWaitUntilPedIsOutCar (WaitPedOutCar.h) of CTaskComplexEnterCar after a pull-out the
    // player quit: started by the car task, stepped on foot (PedCarRollOut). True while it runs.
    void StartWaitPedOutCar();
    bool StepWaitPedOutCar();
    sa::WaitPedOutCarServices PlayerWaitPedOutCarServices();
    // The same for the script peds in a script car (bug 309, SaBootstrapCarJack.cpp).
    void StartScriptCarJack(const sa::CarDoorVehicle& V, int32 Seat);
    void StartScriptPassengersLeaving(const sa::CarDoorVehicle& V);
    void StartScriptDriverLeaving();
    // The decision maker's task for an event of a script ped in the player's car (mission
    // default decision maker, CPed::SetCharCreatedBy 0x5E47E0).
    std::int32_t ScriptOccupantEventTask(const FSaScriptWorld::FCarOccupant& Ped, std::int32_t EventType);
    // StepCarJack for a script ped once it is out of the seat: getting up, then its response.
    // True when the ped is done with.
    bool StepScriptCarJackPed(FCarJackPed& Jacked);
    void SayCarJackLines();             // CTaskSimpleCarSlowDragPedOut's first step: the victim's or CJ's line
    // CPed::Say of a vehicle's driver (CAutomobile::VehicleDamage's crash line): CJ in his car, a
    // traffic car's driver, else nobody this host speaks for.
    void VehicleDriverSay(ASaVehicle* Car, int32 Context, float Probability);
    void StartPassengersLeaving();      // CCarEnterExit::MakeUndraggedPassengerPedsLeaveCar
    void StartDriverLeaving();          // through the passenger door: the driver is told to get out
    void StepCarJack(float StepSeconds);
    void SpawnCarJackTestCar();         // -SaCarJackCarAt=x,y,heading: a traffic car with its crew, parked
    bool bCarJackTestCarDone{};
    // The large streamed-world state lives on the heap: UHT property offsets are 16-bit.
    struct FStreamedState
    {
        sa::EntryExitManager EntryExits;   // CEntryExitManager of the streamed world
        sa::PopCycle PopCycleData;
        sa::TheZones PopZones;
        sa::GangWars GangWars;             // CGangWars: the war state over PopZones' densities
        sa::PopulationGroups PopGroups;
        sa::PathFind Paths;
        sa::PedStats PopStats;
        sa::Population PedPopulation;
        TMap<int32, TWeakObjectPtr<AActor>> PopulationActors;
        TMap<int32, sa::PedWander> PedWanders; // each ambient ped's CTaskComplexWanderStandard
        // Each ped model's name and animation group (PEDS.IDE, CAnimManager group id).
        TMap<int32, FString> PedModelNames;
        TMap<int32, int32> PedModelAnimGroups;
        // CPedModelInfo's voice fields per ped model (PEDS.IDE; IncrementVoice moves the next one).
        TMap<int32, sa::AudioPedVoice> PedVoices;
        // A ped model's skin as its ambient peds animate it: the 32 bones' parents and inverse
        // binds from the model's GLB, the cooked skeletal mesh's bone for each and its reference
        // pose in component space.
        struct FAmbientPedModel
        {
            bool bValid{};
            std::vector<sa::AnimSkinBone> SkinBones;
            TArray<int32> FrameParent;
            TArray<FTransform> InverseBind;
            TArray<int32> FrameBones;
            TArray<FTransform> ReferenceComponent;
        };
        TMap<int32, FAmbientPedModel> AmbientPedModels;
        // An ambient ped's clump (walk or idle of its group) and its pose at the last two steps.
        struct FAmbientPed
        {
            int32 Model{-1};
            sa::AnimBlendClump Clump;
            TUniquePtr<FAmbientPedPhysics> Physics; // null for a car's occupant, or without the peds' world
            bool bWalking{};
            TArray<FQuat> PreviousRotations, CurrentRotations;
            TArray<FVector> PreviousTranslations, CurrentTranslations;
            FVector PreviousPosition{FVector::ZeroVector}, CurrentPosition{FVector::ZeroVector};
            FQuat PreviousRotation{FQuat::Identity}, CurrentRotation{FQuat::Identity};
            bool bPose{};
            TWeakObjectPtr<UPoseableMeshComponent> Mesh;
            // The clump alpha last drawn and the alpha-blended materials while it is below 255.
            int32 DrawnAlpha{255};
            TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> FadeMaterials;
            TWeakObjectPtr<ASaVehicle> InCarVehicle;
            FTransform InCarLocal{FTransform::Identity};
            // CTaskSimpleIKManager's LOOK_AT slot and its chain (SaBootstrapIkLookAt.cpp).
            std::shared_ptr<FSaPedLookAt> LookAt;
            // CTaskComplexUseAttractor of a seat, step or shelter attractor (SaBootstrapPedAttractorUse.cpp);
            // declared after the clump, so it goes first and its tasks still reach their associations.
            std::shared_ptr<FSaPedAttractorUse> AttractorUse;
            // The CEventGunAimedAt the ped's event group stored (CEventGroup::Add's clone), kept while
            // it is the ped's current event (SaBootstrapPedReactions.cpp).
            std::unique_ptr<sa::GunAimedAtEvent> GunAimedEvent;
        };
        // Declared before the peds and the allocators that register fields in it, so it outlives them.
        FSaEntityReferences EntityReferences;
        // CPedGroupIntelligence::m_pEventResponseTaskAllocator of the player's group while it answers
        // CEventPlayerCommandToGroupAttack (SaBootstrapPlayerGroup.cpp).
        std::unique_ptr<sa::PlayerCommandAttackAllocator> PlayerAttack;
        TMap<int32, TUniquePtr<FAmbientPed>> AmbientPeds;
        TMap<int32, int32> AmbientPedWorldIds; // PedPhysicsState::worldId -> population id
        bool bTestPedSpawned{};                // -SaTestPedAt
        bool bTestCrowdSpawned{};              // -SaTestCrowd
        int32 WalkRoundsStarted{};             // CTaskComplexWalkRoundCar (smoke log)
        int32 WalkRoundsDone{};
        int32 WalkRoundsAborted{};
        int32 AvoidPedsStarted{};              // CTaskComplexAvoidOtherPedWhileWandering (smoke log)
        int32 AvoidPedScans{};                 // ped scans of walking ambient peds (smoke log)
        int32 AvoidPedScansNear{};             // ... with a ped in the scanner
        int32 AvoidPedEvents{};                // ... that raised CEventPotentialWalkIntoPed
        int32 AvoidPedsDone{};
        int32 AvoidPedsQuit{};
        int32 WalkRoundObjectsStarted{};       // CTaskComplexWalkRoundObject (smoke log)
        int32 WalkRoundObjectsDone{};
        int32 WalkRoundObjectsAborted{};
        int32 CollisionWalkRounds{};           // walks round a car or object the ped touched
        int32 WanderNodesBlocked{};            // CTaskComplexWander::ScanForBlockedNodes stopped a walk
        int32 AmbientPedsKnockedDown{};        // smoke log
        int32 AmbientPedsKilled{};
        int32 NextCarId{};
        // The script cars the traffic AI sees (bug 8): the id the drivers order them by (the
        // creation order, as for the traffic) and when each last made progress (CAutoPilot +0x3B0,
        // sa::NoteVehicleProgress).
        struct FScriptCarSeen
        {
            int32 Id{};
            std::uint32_t LastMoved{};
        };
        TMap<TWeakObjectPtr<ASaVehicle>, FScriptCarSeen> ScriptCarsSeen;
        int32 ScriptCarsSeenByTraffic{};       // smoke log: script cars in the drivers' view, last step
        double CarDistance{};       // metres driven by ambient cars (smoke log)
        double PedDistance{};       // metres walked by ambient peds
        FStreamableManager PedLoader;
        TMap<int32, TSharedPtr<FStreamableHandle>> PedMeshReads;
        TMap<int32, TFuture<TSharedPtr<FPedSkinRead>>> PedSkinReads;
        TMap<int32, FSoftObjectPath> PedMeshPaths;
        sa::PedStreaming PedSlots;
        TMap<int32, TStrongObjectPtr<USkeletalMesh>> PedMeshes;
        bool bPopulationReady{};
        bool bPopulationZonesLoaded{};
        int32 PopulationSpawned{};
        int32 PopulationRemoved{};
        std::uint32_t PopCyclePrevious{};
        // The renderer inputs of the last drawn frame: the camera the step's population sees.
        sa::RendererInputs LastInputs;
        bool bHasInputs{};
        // CRenderer::ms_bInTheSky as the last step saw it (the drawn frames' scans read it).
        bool bInTheSky{};
        // CCarCtrl and the car models CStreaming holds (vehicles/<name>.glb read and decoded
        // on worker threads).
        sa::CarCtrl Cars;
        sa::TrafficOccupants Occupants;
        TSet<int32> MissingTrafficPeds;
        TUniquePtr<FSaVehicleData> VehicleData;
        FString ContentRoot;
        TMap<int32, FString> CarModelNames;
        TMap<int32, TSharedPtr<FSaVehicleModel>> CarModels;
        TMap<int32, TFuture<TSharedPtr<FSaVehicleModel>>> CarModelReads;
        std::vector<int32> LoadedCars;    // CPopulation::m_AppropriateLoadedCars
        int32 FramesBeforeNextCarModel{}; // CStreaming::StreamVehiclesAndPeds (0x965530)
        // CStreaming::StreamCopModels (0x40A150): the cop bike toggle. The cop cars it loads go to
        // CPopulation::m_InAppropriateLoadedCars in the exe, not to LoadedCars.
        sa::cop::CopModelStreamingState CopStreaming;
        TSet<int32> OutOfZoneCarModels;
        TArray<FTrafficCar> TrafficCars;
        int32 CarsCreated{};
        int32 CarsRemoved{};
        // Evidence for the car fade (docs/notes/car-fade.ru.md): cars that started to fade in while
        // in view or out of it, and cars put to fade out in view past the removal distance.
        int32 CarsFadeStartedInView{};
        int32 CarsFadeStartedOutOfView{};
        int32 CarsFadedOut{};
        // -SaCaptureCarFade: the first car that starts fading in in view, photographed at each
        // alpha it is drawn with (DrawTraffic).
        int32 FadeCaptureCar{-1};
        int32 FadeCaptureShots{};
        int32 FadeCaptureAlpha{-1};
        // Evidence for the smoke log of the traffic keeping apart (LogTrafficOverlaps, UpdateTraffic).
        int32 StuckCarsRemoved{};
        int64 CarStepsOnRails{};    // car-steps under CCarCtrl::UpdateCarOnRails
        int64 CarStepsPhysics{};    // and under real physics
        int32 CarsOffRailsHit{};    // put under real physics by a collision
        int32 CarsOffRailsTurn{};   // and by the route turning back
        int32 CarHornsStarted{};    // CAutomobile::PlayCarHorn set a traffic car's horn counter
        int32 CarsCreatedTouching{};
        int32 CarsCreatedRepeated{};
        TArray<FVector4f> RecentCarSpawns;       // x, y, z and the time in ms
        float ClosestCarPair{1.0e9f};
        int64 CarPairStepsSpheres{};
        int64 CarPairStepsBoxes{};
        float DeepestCarOverlap{};
        int64 CarPairStepsModels{};
        float DeepestCarPenetration{};
        int32 CarOverlapsLogged{};
        double LongestCarSpawnMs{};
    };
    TUniquePtr<FStreamedState> Streamed;
    // An ambient ped's clump alpha drawn (DrawAmbientPeds; M_GtaPed_Alpha while it fades).
    void DrawAmbientPedAlpha(FStreamedState::FAmbientPed& Ambient, class UPoseableMeshComponent& Mesh, int32 PedAlpha);
    TMap<int32, int32> AmbientAlphaScratch;
    UPROPERTY(Transient)
    TObjectPtr<class UMaterialInterface> PedFadeMaterial;
    // The player's vehicle (SaBootstrapVehicle.cpp). Kept here, before the class passes 64 KB:
    // UHT stores a property's offset in 16 bits (FPropertyParamsBaseWithOffset::Offset).
    UPROPERTY()
    TObjectPtr<ASaVehicle> Vehicle;
    bool bPedFadeMaterialMissingLogged{};
    void LoadInterface();
    FSaInterface::FPlayer InterfacePlayer() const;
    // CPlayerInfo::m_nDisplayMoney (bug 89); unset until the first step copies m_nMoney.
    std::int32_t DisplayMoney{};
    bool bDisplayMoneySet{};
    // The station buttons over the steps of one 30 FPS frame, and in the last frame (bug 85).
    bool RadioFrameUp{}, RadioFrameDown{}, RadioPrevFrameUp{}, RadioPrevFrameDown{};
    int32 RadioFrameWheelNotches{};               // bug 274: wheel notches on the station buttons, next positive
    bool RadioFrameSkip{}, RadioPrevFrameSkip{}; // VEHICLE_RADIO_TRACK_SKIP over the audio frame
    int32 DisplayMoneyFrames{};         // 30 FPS frames of the current roll-up (log only)
    sa::PlayerUpsideDownState PlayerUpsideDown; // CPlayerInfo::m_nTimesUpsideDownInARow (bug 194)
    std::int32_t DisplayMoneyLogged{-1};
    std::int32_t CurrentMoney() const;
    void LogRamFrame(float Alpha);   // -SaRamFrameLog (bug 78)
    // Weapons (SaBootstrapWeapons.cpp): weapon.dat and melee.dat, CJ's slots, the weapon in
    // the right hand and the HUD's weapon fields.
    void LoadWeapons(const FString& ContentRoot);
    void UpdatePedWeapons(bool OnFoot);
    void PedWeaponSwitch(); // CPlayerPed::ProcessWeaponSwitch under ProcessControl's gate (bug 210)
    // CPed::RemoveWeaponWhenEnteringVehicle(0) / ReplaceWeaponWhenExitingVehicle for CJ: the
    // car tasks call them where the exe's CTaskSimpleCarGetIn / SetPedInAsDriver / GetOut /
    // SetPedOut do (bug 178).
    void PedWeaponsEnterVehicle(const TCHAR* Task);
    void PedWeaponsLeaveVehicle(const TCHAR* Task);
    // The driver's drive-by (SaBootstrapDriveBy.cpp): CVehicle::DoDriveByShootings in the car's
    // step, FireFromCar and FireInstantHitFromCar's line with the auto-aim.
    void StepDriverDriveBy(const sa::VehicleFrameInput& In);
    void FireDriverFromCar(sa::Weapon& Weapon, bool bLeft, bool bRight, float TimeStep);
    bool FireDriverInstantHitFromCar(bool bLeft, bool bRight, float TimeStep);
    // FireInstantHitFromCar2 (0x73CBA0): the gun-shot event, the line test and DoBulletImpact
    // (SaBootstrapWeapons.cpp, beside the ped's shot).
    void FireDriveByLine(std::int32_t Type, const sa::WeaponInfo& Info, const sa::Vector3& Start, const sa::Vector3& End);
    // CTaskSimpleGangDriveBy of the player (SaBootstrapDriveBy.cpp, docs/notes/drive-by.ru.md):
    // the Driveby cheat's free aim from the driver's seat (CTaskSimpleCarDrive::ProcessPed) and
    // TASK_DRIVE_BY (0x0713) on the player. FireGangDriveByShot is CWeapon::Fire's instant hit
    // with the point where the line leaves the car (SaBootstrapWeapons.cpp).
    void StepPlayerGangDriveBy(const sa::VehicleFrameInput& In);
    void StartPlayerGangDriveBy(const sa::GangDriveByTask& Task, const TCHAR* Why);
    void FireGangDriveByShot(const sa::Vector3& Muzzle, const sa::Vector3& Origin, const sa::ShotCamera& Camera);
    // CWeapon::Fire's instant hit for a ped that is not the player (a script ped's
    // CTaskSimpleGangDriveBy::FireGun, bug 257; SaBootstrapWeapons.cpp): FireInstantHit with the
    // ped as the shooter and its target, the player and his vehicle in the line test, and
    // DoBulletImpact with that ped as the firer. True when the weapon fired.
    bool FireNpcShot(FNpcShot& Shot, const sa::Vector3& Muzzle, const sa::Vector3& Origin);
    // CWeapon::GenerateDamageEvent (0x73A530) of a script ped's bullet on the player's ped.
    bool DamagePlayerFromShot(const FNpcShot& Shot, std::int32_t Weapon, std::int32_t Damage, std::int32_t Piece,
                              std::int32_t Direction);
    bool bShotByNpc{}; // ShotHitsVehiclesAndPeds: the player's ped and vehicle are in the lists
    TOptional<sa::GangDriveByTask> PlayerGangDriveBy;
    bool bGangDriveByCameraMode{};         // the task asked for MODE_AIMWEAPON_FROMCAR (55)
    bool bGangDriveByWarned{}, bGangDriveBySpeechLogged{};
    // CPlayerPed::ProcessAnimGroups: the motion group of the weapon in the hand (SaBootstrapWeaponAnims.cpp).
    void UpdatePedAnimGroup();
    void PlaceWeaponModel(const TArray<FTransform>& Global);
    sa::WeaponOwner PedWeaponOwner(std::int32_t Type) const;
    void ShowWeaponModel(std::int32_t Model);
    // The jetpack (SaBootstrapJetPack.cpp, docs/notes/jetpack.ru.md): CTaskSimpleJetPack in CJ's
    // primary slot from the Jetpack cheat, the jetpack pickup or -SaJetPack; its model on the
    // back, the thruster FX and the dropped pickup. The flight runs in CWorld::Process's step.
    void StartJetPack(const TCHAR* Why);
    bool JetPackActive() const { return PedJetPack.IsSet(); }
    bool JetPackArmWeapon() const;                 // ProcessControlInput's ProcessPlayerWeapon gate
    void StepJetPack(sa::PedPhysicsState& Ped, sa::PedPhysicsFrameInput& Frame); // ProcessPed in ProcessControl
    void PlaceJetPackModel(const TArray<FTransform>& Global);
    void JetPackMissing(const TCHAR* What);
    FSaFxHost* JetPackFxHost();                    // the explosions' FX host (SaBootstrapExplosions.cpp)
    void CreateJetPackPickup(const sa::Vector3& Near);
    TOptional<sa::JetPackTask> PedJetPack;
    bool bJetPackPending{};                        // the start waits for the jump/fall tasks to end
    bool bJetPackCommandLineRead{};                // -SaJetPack seen
    float JetPackStartZ{};                         // for the flight log
    int32 JetPackLogSteps{};
    int32 JetPackFx[2]{-1, -1};                    // FxSystem_c* m_pFxSysL / m_pFxSysR
    TSet<FString> JetPackMissingLogged;
    UPROPERTY()
    TObjectPtr<UProceduralMeshComponent> JetPackMesh; // m_pJetPackClump, drawn at the spine
    // Pickups (SaBootstrapPickups.cpp, docs/notes/pickups.ru.md): CPickups on the step, the
    // scripts' pickup commands and the drawn objects. -SaPickupAt=type,model,x,y,z[,ammo].
    void LoadPickups(const FString& ContentRoot);
    // M_GtaDisplayDecode, kept alive while the level's post process volumes blend it.
    UPROPERTY()
    TObjectPtr<class UMaterialInterface> DisplayDecode;
    void ApplyBrightness();
    int32 AppliedBrightness = -1; // m_PrefsBrightness last given to DisplayDecode
    int32 AppliedBrightnessRamp = -1; // whether the gamma ramp was applied (exclusive fullscreen)
    void StepPickups();
    // Garages (SaBootstrapGarages.cpp, docs/notes/garages.ru.md): CGarages on the step after
    // CPickups::Update, the garage door objects' poses, the Pay'n'Spray's respray and message.
    void StepGarages();
    void GarageDoorStreamed(int32 CollisionEntity, bool bAdded);
    // CCamera::CamControl's garage camera for the player's vehicle (bug 294): the mode it asks
    // for (MODE_FIXED or MODE_CAM_ON_A_STRING); sets bCameraJustCameOutOfGarage.
    int16 StepGarageCamera(const sa::Vector3& Target);
    // MODE_FIXED of the garage camera (CCam::Process_Fixed), blended and drawn.
    void DrawGarageCameraView(const sa::Vector3& Target, sa::FollowCameraState& Camera);
    bool CameraPlayerIsInGarage() const;
    // The ped target's garage camera (CamControl's ped branch, its zone test at 0x5291AA) is not
    // ported: on foot the
    // garage fields are cleared, as when the car camera leaves the zone, and it is logged once.
    void StepGarageCameraOnFoot();
    TUniquePtr<FSaGarageState> GarageState; // on the heap: UHT property offsets are 16-bit
    // CWanted::ClearWantedLevelAndGoOnParole (0x5625A0) on the player's CWanted.
    void ClearWantedLevelAndGoOnParole();
    // The cheats' calls into the pickups' player (SaBootstrapPickups.cpp): CPed::GiveDelayedWeapon
    // (0x5E89B0), CPickups::GivePlayerGoodiesWithPickUpMI(MI_PICKUP_ADRENALINE, 0) and the clear
    // of CPlayerPedData's adrenaline bit. False without the pickups (no -SaContentRoot).
    bool PickupGiveDelayedWeapon(int32 Type, int32 Ammo);
    bool PickupGiveAdrenaline();
    bool PickupClearAdrenaline();
    // The player's wanted level (SaBootstrapWanted.cpp, docs/notes/wanted.ru.md).
    void StepWanted();
    void CheatWantedLevel(int32 Level);
    int32 PlayerWantedLevel() const;
    TUniquePtr<FSaWantedState> WantedState; // on the heap: UHT property offsets are 16-bit
    // CRoadBlocks (SaBootstrapRoadBlocks.cpp, docs/notes/police.ru.md): GenerateRoadBlocks after
    // the traffic's GenerateRandomCars, CreateRoadBlockBetween2Points for each block, and the
    // cops of RemoveDistantCars within 54.5 m. -SaNoRoadBlocks switches it off.
    void StepRoadBlocks();
    void BuildRoadBlock(const sa::RoadBlockSpan& Span);
    void MakeRoadBlockCops(FSaRoadBlockState::FCar& Car);
    TUniquePtr<FSaRoadBlockState> RoadBlockState;
    // CHeli::UpdateHelis and the police heli's AI (SaBootstrapPoliceHelis.cpp).
    void StepPoliceHelis();
    TUniquePtr<FSaPoliceHeliState> PoliceHeliState;
    // CHeli's searchlight registry (sa::heli::Registry, CHeli::HeliSearchLights): InitHelis at the
    // start and before a load, emptied by CHeli::UpdateHelis before the vehicles step, filled by
    // each helicopter's PreRender (HeliPreRenderSearchLight). SaBootstrapPoliceHelis.cpp.
    void UpdateHeliSearchLights();
public:
    void HeliPreRenderSearchLight(ASaVehicle& Heli);
private:
    sa::heli::Registry HeliLights;
    bool bHeliLightsInitialised{};
    // The 3D markers and the scripts' big messages (SaBootstrapMarkers.cpp, docs/notes/markers.ru.md).
    FSaMissionSystems& Missions();
    sa::markers3d::MarkerWorld MarkerWorldNow();
    void LoadMarkerModels();
    void StepMissionSystems();
    void DrawMissionMarkers();
    void SpectateBlipCamera(); // -SaSpectateBlip (SaBootstrapMarkers.cpp)
    // CTheScripts::HighlightImportantArea for a locate with its highlight flag set.
    void HighlightScriptArea(uint32 Id, float X1, float Y1, float X2, float Y2, float Z);
    // ALTER_WANTED_LEVEL(_NO_DROP) and CLEAR_WANTED_LEVEL on the player's CWanted.
    void ScriptSetWantedLevel(int32 Level, bool bNoDrop);
    TUniquePtr<FSaMissionSystems> MissionSystems;
    // CGameLogic::Update's wasted path, CRestart and the resurrection (SaBootstrapPlayerDeath.cpp).
    FSaPlayerDeath& PlayerDeath();
    void StepGameLogic();
    // Diagnostics for bug 245 (SaBootstrapCollisionProbe.cpp): -SaCollisionProbeAt lists what
    // collides in a column at a game time, and the player's standing-on entity is logged once
    // per entity with what draws it.
    void StepCollisionProbe();
    FString DescribeCollisionEntity(int32 Entity) const;
    struct FCollisionProbe
    {
        uint32 TimeMs{};
        float X{}, Y{}, Top{}, Bottom{};
    };
    TArray<FCollisionProbe> CollisionProbes;
    bool bCollisionProbesParsed{};
    int32 ProbeStandingOn{-1};
    TSet<int32> ProbeStandingLogged;
    float ProbeGrid[5]{};
    uint32 ProbeGridTimeMs{};
    bool bProbeGridPending{};
    // Fine: the money taken when punished; AtPolice: the closest police station, not a hospital.
    void ResurrectPlayer(bool PunishPlayer, int32 Fine = 100, bool AtPolice = false);
    TUniquePtr<FSaPlayerDeath> PlayerDeathState;
    // Saved games (SaBootstrapSave.cpp, docs/notes/savegame.ru.md): -SaSaveAt= / -SaSaveFile=
    // and -SaLoadFile=, in the original's file format.
    void StartSaveGame();
    void StepSaveGame(bool bBeforeStep);
    bool SaveGameTo(const FString& Path);
    bool LoadGameFrom(const FString& Path);
    void LogSaveState(const TCHAR* What) const;
    TUniquePtr<sa::save::SaveGame> SavedGame; // the blocks of the loaded file, or a new game's
    float SaveAtSeconds{-1.f};
    FString SaveFilePath;
    FString LoadFilePath;
    bool bSaveDone{};
    bool bLoadPending{};
    // The loaded file's entry-exit block waits for CEntryExitManager::Init and the IPL lines
    // when the world was not streamed in yet (ApplyLoadedEntryExits).
    bool bEntryExitsLoadPending{};
    void ApplyLoadedEntryExits();
    int32 StepsSinceLoad{-1};
    void CreateWaitingPickups();
    void DrawPickups(float Alpha);
    sa::PickupFrame PickupFrame() const;
    // CEntity::PreRender of the pickup objects after CPickups::Update: CPickups::DoPickUpEffects
    // (snapshots drawn only through the camera, their corona at night). SaBootstrapPickups.cpp.
    void PickupPreRender(const sa::PickupFrame& Frame, sa::PickupWorld& World);
    // CWeapon::TakePhotograph (0x73C1F0) for the player: CPickups::PictureTaken in MODE_CAMERA.
    bool TakePlayerPhotograph();
    std::int32_t ScriptCreatePickup(int Model, int Type, sa::Vector3 Position, std::uint32_t Ammo, std::uint32_t MoneyPerDay,
        const char* Message);
    // Kind: 0 money (MoneyPerDay != 0: permanent), 1 protection, 2 locked property, 3 property
    // for sale, 4 snapshot, 5 horseshoe, 6 oyster.
    std::int32_t ScriptCreateSpecialPickup(int Kind, sa::Vector3 Position, int Value, int MoneyPerDay, const char* Message);
    bool ScriptPickupCollected(std::int32_t Handle);
    void ScriptRemovePickup(std::int32_t Handle);
    sa::Vector3 ScriptPickupCoordinates(std::int32_t Handle) const;
    void ScriptPickupMoneyPerDay(std::int32_t Handle, std::uint16_t Money);
    TUniquePtr<FSaPickupState> PickupState; // on the heap: UHT property offsets are 16-bit
    // Script objects (SaBootstrapScriptObjects.cpp, docs/notes/script-objects.ru.md): what
    // CREATE_OBJECT makes, drawn from its glb, its clump turned by PLAY_OBJECT_ANIM. Handles are
    // CObjectPool-like references above the map objects' 350 slots.
public:
    static bool IsScriptObjectHandle(std::int32_t Handle) { return (Handle >> 8) >= 350; }
    std::int32_t ScriptObjectCreate(int32 Model, const sa::Vector3& At, bool bNoOffset);
    bool ScriptObjectExists(std::int32_t Handle) const;
    void ScriptObjectDelete(std::int32_t Handle);
    const sa::Matrix* ScriptObjectMatrix(std::int32_t Handle) const;
    int32 ScriptObjectModel(std::int32_t Handle) const;
    void ScriptObjectSetPosition(std::int32_t Handle, const sa::Vector3& At);
    void ScriptObjectSetHeading(std::int32_t Handle, float Degrees);
    void ScriptObjectSetArea(std::int32_t Handle, int32 Area);
    void ScriptObjectSetVisible(std::int32_t Handle, bool bVisible);
    bool ScriptObjectPlayAnim(std::int32_t Handle, const std::string& Anim, const std::string& Block, float Delta, bool bLoop,
        bool bPlayOnce);
    bool ScriptObjectIsPlayingAnim(std::int32_t Handle, const std::string& Anim) const;
    float ScriptObjectAnimTime(std::int32_t Handle, const std::string& Anim) const;
    void ScriptObjectNotPorted(const FString& What);
private:
    void StepScriptObjects();
    void DrawScriptObjects(float Alpha);
    void ClearScriptObjects();
    TUniquePtr<FSaScriptObjectState> ScriptObjectState;
    // Vehicles (SaBootstrapVehicle.cpp): -SaVehicle=<name> places one automobile.
    void SpawnVehicle();
    // Trains (SaBootstrapTrains.cpp): sa::Trains on the step, one ASaVehicle per carriage.
    void LoadTrains();
    sa::TrainWorld TrainWorld();
    void StepTrains();
    void DrawTrains(float Alpha);
    TUniquePtr<FSaTrainState> Trains;
    void UpdateVehicle();
    void FinishVehicleStep();
    // A vehicle in water (SaBootstrapVehicleWater.cpp): the player's breath and drowning in it, its
    // splash particles; after the vehicle's step.
    void StepVehicleWater(class ASaVehicle& Car, bool bPlayerInside);
    void ApplyInVehicleDrowning();
    // CWorld::Process (0x5684A0) for the vehicles: after the ProcessControl of the player's car
    // (UpdateVehicle) and of the traffic under physics (StepTrafficControl), the collision passes
    // over all of them together (sa::ProcessVehicleCollisionPasses), then each car's PreRender
    // and the host's work after its step. docs/notes/car-ram.ru.md.
    void StepVehiclesJointly();
    struct FJointVehicle
    {
        TWeakObjectPtr<ASaVehicle> Car;
        bool bFinish = true;          // ASaVehicle::FinishStep after the passes (not a car off rails)
    };
    TArray<FJointVehicle> JointVehicles;
    // Bug 213: the script's parked bikes run their ProcessControl like any vehicle in CWorld::Process
    // (CCarCtrl::CreateCarForScript leaves them STATUS_ABANDONED with
    // m_bIsStaticWaitingForCollision until the collision under them is in). SaBootstrapScripts.cpp.
    void StepParkedScriptBikes();
    void FinishParkedScriptBikes();
    void DrawParkedScriptBikes(float Alpha);
    TArray<TWeakObjectPtr<ASaVehicle>> ParkedBikesStepped;
    // Script cars a recording plays back whose ProcessControl ran this step (bug 241): their
    // PreRender and the drawn snapshot follow the recording's frame (FSaScriptWorld::Step).
    TSet<const ASaVehicle*> RecordedCarsStepped;
    TSet<const ASaVehicle*> ScriptCarsWaitingForCollision;
    // CVehicleRecording: content/recordings registered at start; on the step the requested files
    // are read and the playbacks restored (CWorld::Process, before the vehicles' ProcessControl).
    void LoadCarRecordings(const FString& ContentRoot);
    void StepCarRecordings();
    int64 CarRecordingsStep{-1}; // the SimSteps value StepCarRecordings last ran at
    struct FCameraTick;
    bool StepVehicleCamera(const FCameraTick& Tick, const sa::PadInput& CyclePad);
    // The vehicle cinematic camera (car zoom 5, SaBootstrapObbeCamera.cpp): the camera mode its last
    // TakeControl chose, and the drawing of the fixed and DW views (false: the car camera draws).
    int16 StepObbeCamera(const FCameraTick& Tick, const sa::FollowCarVehicle& Target);
    bool DrawObbeCameraView(int16 CamMode, const sa::Vector3& Target);
    // The enter and leave car tasks: true while they own the ped this step.
    bool UpdatePedCarTask();
    // CTaskComplexGoToCarDoorAndStandStill's CTaskSimpleGoToPoint for the player (one step).
    bool PedGoToCarDoor(const sa::PlayerControlInputs& In, sa::PlayerControlOutputs& Out);
    // CTaskSimpleCarJumpOut after the ped left the car, then CTaskComplexGetUpAndStandStill, in place
    // of CTaskSimplePlayerOnFoot (SaBootstrapVehicle.cpp, docs/notes/leave-car.ru.md).
    bool PedCarRollOut(const sa::PlayerControlInputs& In, sa::PlayerControlOutputs& Out);

    // The fixed step (docs/notes/fixed-step.ru.md): the game runs in steps of 1/SimHz s of
    // real time, 0..MaxStepsPerFrame of them per Unreal frame; the frame draws between the
    // last two steps. Input is polled every frame and kept until a step takes it. A frame runs
    // at most MaxStepsPerFrame steps and drops the rest (5 at 30 Hz; docs/notes/sim-rate.ru.md).
    int32 MaxStepsPerFrame{5};
    double StepSeconds() const { return 1.0 / SimHz; }
    float StepTimeStep() const { return 50.f / static_cast<float>(SimHz); } // CTimer::ms_fTimeStep
    // 33, 33, 34 ms at 30 Hz: step N of a 1/SimHz s clock in whole milliseconds.
    uint32 StepMilliseconds(uint32 Step) const
    {
        return static_cast<uint32>((static_cast<uint64>(Step) + 1) * 1000 / SimHz - static_cast<uint64>(Step) * 1000 / SimHz);
    }
    void PollInput();
    void TakeStepInput();
    // The step trace (SaBootstrapTrace.cpp, docs/notes/trace-recorder.ru.md): -SaTrace=<file>
    // writes one record per step in the format tools/trace-recorder writes from the original;
    // -SaTraceInput=<file> gives the steps the timer, pad and mouse of such a trace.
    struct FTraceInput
    {
        int32 Step{};                      // the row's step number in its trace
        uint32 StepMs{};
        float TimeStep{};
        sa::ControllerState Pad;
        float MouseX{}, MouseY{};
    };
    TUniquePtr<FArchive> TraceFile;
    TArray<FTraceInput> TraceInput;
    int32 TraceInputNext{INDEX_NONE};      // the row the next step takes; INDEX_NONE without a replay
    const FTraceInput* TraceRow{};         // the row driving the step being run
    // -SaTraceResample (docs/notes/sim-rate.ru.md): the rows drive the steps by game time instead
    // of one row a step, so one trace replays alike at any -SaSimHz. TraceResampled is the
    // step's row: the pad of the row its start falls in, the mouse counts of the rows it covers
    // in proportion, the port's own step time.
    bool bTraceResample{};
    FTraceInput TraceResampled;
    double TraceRowConsumedMs{};           // of the row TraceInputNext, already given to steps
    TArray<double> TraceRowStartMs;        // each row's start in the rows' time
    uint32 TraceResampledSteps{};          // steps the resampled rows have driven
    int32 TraceStartSteps{};               // -SaTraceStart=<steps>: steps before the first record and row
    bool bTraceStep{};                     // the step being run is recorded
    uint32 TraceRecords{};
    sa::ControllerState TracePad;          // the state CPad::Update took this step
    sa::Vector3 TraceViewSource{}, TraceViewFront{}; // the view CCamera::Process left (after the blend)
    // -SaTraceFrom=<step>: the state recorded after that step is the start, the rows after it
    // are replayed (0 without the option); -SaTraceTo=<step>: the last row replayed.
    TMap<FString, FString> TraceStartValues; // the start row by field name
    bool bTraceStartPending{};
    int32 TraceRecordStep{};               // the step number the record being written gets
    float TraceMouseAccelVertical{-1.f};   // the start row's m_fMouseAccelVertical; < 0: not given
    bool bTraceHighFpsAimWalk{};           // -SaTraceHighFpsAimWalk: ControlGunMove's step as HighFpsFixes
    void InitTrace();
    void TraceApplyStart();
    bool TraceReplaying() const { return TraceInputNext != INDEX_NONE; }
    void TraceBeginStep();
    void TraceStepInput();
    void TraceEndStep();
    bool StepKeyDown(const FKey& Key) const;
    void SimulationStep();
    void InterfaceTick();
    void InterfaceFrame(float DeltaSeconds);
    // TheCamera.Process for the follow cameras (docs/notes/frame-camera.ru.md): once per drawn
    // frame with that frame's time step, mouse and the interpolated target (TickCamera), or
    // once per step while a trace is replayed (each row is a frame of the original).
    struct FCameraTick
    {
        float TimeStep{1.f};               // CTimer::ms_fTimeStep of the frame
        uint32 TimeInMilliseconds{};       // CTimer::m_snTimeInMilliseconds of the frame
        float MouseX{}, MouseY{};          // DirectInput counts of the frame (y grows downwards)
        float Alpha{1.f};                  // where between the last two steps the target is drawn
        bool bInterpolated{};              // the target is taken between the steps (drawn frame)
    };
    void StepCamera();
    void TickCamera(float Alpha);
    void ProcessCamera(const FCameraTick& Tick);
    void ProcessCameraModes(const FCameraTick& Tick, const sa::PadInput& CyclePad);
    void DrawFrame(float Alpha, float DeltaSeconds);
    void DrawCamera(float Alpha);
    // CTimer of the drawn frames: the camera's time step and clock (UpdateFixed with the frame's length).
    sa::GameTimer FrameTimer;
    float FrameMouseX{}, FrameMouseY{};    // raw counts since the last drawn frame's camera
    // The game mode reads PlayerInput after the player controller has folded this frame's input
    // into it (a tick prerequisite, ADR 0171); -SaInputBeforeController keeps the engine's order.
    bool bInputAfterController{};
    float FrameMouseWheel{};               // wheel delta since then, 120 a notch
    // The aim camera of this drawn frame set the ped's heading (Process_AimWeapon's SetHeading):
    // the drawn ped turns with it at once.
    bool bCameraAimHeadingSet{};
    float CameraAimHeading{};
    uint32 CameraTimeMs{};                 // CTimer::m_snTimeInMilliseconds the camera runs at
    bool bCameraFollowRateFix{true};       // off with -SaCameraFollowRateExe (a deviation, FollowCameraInputs::followRateFix)
    bool bSmoothAimStrafe{};               // -SaSmoothAimStrafe (a deviation, FollowCameraInputs::targetFilterAnyRate)
    bool bCameraSmoothClock{};             // -SaCameraSmoothClock (a deviation): the camera's clock keeps real time
    // -SaLatencyProbe (SaBootstrapLatencyProbe.cpp).
    void InitLatencyProbe();
    void LatencyProbeInput();
    void LatencyProbeFrame(float DeltaSeconds);
    void LatencyProbeReport();
    struct FLatencyProbe
    {
        FString Kind;                      // walk, run, sprint, mouse, aim
        double SettleMs{6000.0};           // real ms before the first injection
        double PeriodMs{3007.0};           // real ms between injections (keys: half held, half released)
        int32 Count{8};                    // injections
        int32 Done{};
        bool bActive{};                    // the input is injected now
        double InjectedAtMs{-1.0};         // real ms of the frame the input was first given
        int32 InjectedFrames{};
        bool bPedSeen{}, bCameraSeen{};
        FVector BasePed{FVector::ZeroVector};
        float BaseHeading{};
        FVector BaseFront{FVector::ZeroVector}, BaseSource{FVector::ZeroVector};
        double Clock{};                    // real ms since the start
        TArray<double> PedMs, CameraMs;
        TArray<int32> PedFrames, CameraFrames;
        double FrameMsSum{};
        int32 FrameCount{};
    };
    TUniquePtr<FLatencyProbe> LatencyProbe;
    // -SaTraceFrames=<file>: one record per drawn frame's camera.
    TUniquePtr<FArchive> TraceFramesFile;
    uint32 TraceFramesRecords{};
    void TraceCameraFrame(const FCameraTick& Tick, float Alpha, float Beta);
    void FreeCamera(float DeltaSeconds);
    // The ped's frames, matrix and head height at the end of a step, and the drawn ped.
    void SnapshotPed();
    // CPedIntelligence::ProcessAfterProcCol (0x6018F0) from CWorld::Process after every
    // entity's ProcessControl and collision: the seated player on the car's matrix of this step.
    void SetPedPositionInCarAfterStep();
    // -SaSeatLog: once a second, where the drawn driver sits in the drawn car's frame.
    void LogDrawnSeat(float Alpha);
    void LogDrawnLeaveCar(float Alpha);
    void DrawPed(float Alpha);
    void DrawMovingObjects(float Alpha);
    // The step's camera position and front: the follow camera's, or the drawn camera without one.
    sa::Vector3 StepCameraPosition(sa::Vector3* Forward) const;
    bool FollowCameraActive() const;

    struct FRenderedInstance
    {
        ASaWorldBatch* Batch{};
        int32 Instance{};
    };

    // CCheat (SaBootstrapCheats.cpp, docs/notes/cheats.ru.md).
    TUniquePtr<FSaCheats> Cheats;
    sa::GameTimer Timer;
    sa::GameClock Clock;
    sa::TimeCycle TimeCycle;
    bool TimeCycleLoaded{};
    sa::Weather GameWeather;
    // main.scm (CTheScripts); -SaNoScripts leaves it out.
    FSaScriptHost ScriptHost;
    // The scripts' side of the game (SaScriptWorld.cpp) and what it asks of the game mode.
    TUniquePtr<FSaScriptWorld> ScriptWorld;
    // CTagManager (SaBootstrapTags.cpp): read from the map on first use.
    sa::TagManager& Tags();
    void ShowTagMessage(const sa::TagMessage& Message);
    sa::TagManager TagList;
    bool bTagsLoaded{};
    // CTagManager::RenderTagForPC: each tag's alpha as the streamer draws it (-1 not yet given).
    void DrawTags();
    TArray<int16> TagDrawnAlpha;
    // Shops, script menus and save points (SaBootstrapShops.cpp, docs/notes/shops.ru.md).
    FSaShopsHolder Shops;
    // The vehicle upgrades (SaVehicleUpgrades.cpp, docs/notes/garages.ru.md), made at first use.
    TSharedPtr<class FSaVehicleUpgrades> VehicleUpgrades;
public:
    class FSaVehicleUpgrades& VehicleUpgradesService();
private:
    void InitShops(const FString& ContentRoot);
    void StepShops();
    sa::scm::ScriptShops* ScriptShops();
    sa::MenuSystem* ScriptMenus();
    sa::PedClothesDesc* PlayerClothesDesc();
    void NoteEntryExitUsed(const std::string& Name);
    // Script brains of map objects and the shop scripts' commands (SaBootstrapBrains.cpp,
    // docs/notes/script-brains.ru.md).
    FSaBrainsHolder Brains;
    void InitBrains(sa::scm::ScriptWorld& World);
    void StepBrains();
    UPROPERTY()
    TArray<TObjectPtr<ASaVehicle>> ScriptCars;
    // CPlayerPed teleport (CREATE_PLAYER, SET_CHAR_COORDINATES): the ped at the point, or on
    // the ground under it, at rest, its pose and the camera following without interpolation.
    // Offset false: CRunningScript::SetCharCoordinates without the centre-to-feet offset.
    void ScriptTeleportPed(const sa::Vector3& Position, bool OnGround, bool Offset = true);
    void ScriptSetPedHeading(float Heading);
    // A parked automobile for CREATE_CAR; null when the model cannot be loaded.
    ASaVehicle* ScriptSpawnCar(const FString& Name, const sa::Vector3& Position, bool OnGround);
    void ScriptPlaceCar(ASaVehicle& Car, const sa::Vector3* Position, float Heading);
    // SET_CAR_COORDINATES: CCarCtrl::SetCoordsOfScriptCar (0x4342A0) with the model's base at
    // Position (a z of -100 or less: the ground under x, y).
    void ScriptSetCarCoordinates(ASaVehicle& Car, const sa::Vector3& Position);
    // LOAD_CUTSCENE / CLEAR_CUTSCENE with LoadCutsceneData_preload's and DeleteCutsceneData's
    // extra colour.
    void ScriptLoadCutscene(const FString& Name);
    void ScriptClearCutscene();
    // Script population control (SaBootstrapPopulationControl.cpp, docs/notes/population-control.ru.md):
    // CLEAR_AREA (CWorld::ClearExcitingStuffFromArea, peds and vehicles only) and
    // CLEAR_AREA_OF_CARS (CWorld::ClearCarsFromArea) over the ambient peds and the traffic.
    void ScriptClearArea(const sa::Vector3& Centre, float Radius);
    void ScriptClearAreaOfCars(const sa::Vector3& Min, const sa::Vector3& Max);
    // Removes the traffic cars (with their crews) whose position InArea accepts, as
    // CWorld::ClearCarsFromArea does; the player's car stays (CVehicle::CanBeDeleted).
    int32 ClearTrafficCars(TFunctionRef<bool(const sa::Vector3&)> InArea);
    // Bug 270 (SaBootstrapPopulationControl.cpp, docs/notes/population-control.ru.md): the cars
    // that are no longer the scripts' or the player's. CTheScripts::CleanUpThisVehicle (0x486670)
    // makes a mission car random (MARK_CAR_AS_NO_LONGER_NEEDED, the mission cleanup), and the
    // car the player leaves for another stays random; CCarCtrl::PossiblyRemoveVehicle then
    // takes them away out of range unless CCarCtrl keeps them as vehicles of interest.
public:
    void ReleaseScriptCar(ASaVehicle* Car);
    // ~CVehicle: CAEVehicleAudioEntity::Terminate (0x4FB8C0, from every vehicle class's
    // destructor) and the lists that named the car. ASaVehicle::EndPlay calls it.
    void VehicleEndPlay(ASaVehicle* Car);
private:
    // Per step after CWorld::Process: RegisterVehicleOfInterest for the player's car,
    // PruneVehiclesOfInterest, and the audio entities of the cars no step serves.
    void StepParkedCars();
    void LogVehicleCounts();
    // RemoveDistantCars over the random parked cars (UpdateTraffic, after the traffic's).
    void RemoveDistantParkedCars(const sa::Vector3& Centre, float CameraFrontZ, const sa::RendererInputs& Inputs);
    sa::VehiclesOfInterest VehiclesOfInterest;
    struct FRandomParkedCar
    {
        sa::VehicleFade Fade;
    };
    TMap<TWeakObjectPtr<ASaVehicle>, FRandomParkedCar> RandomParkedCars;
    int32 RandomParkedCarsRemoved{};
    // CPopulation::PedDensityMultiplier (0x8D2530) and CCarCtrl::CarDensityMultiplier
    // (0x8A5B20): SET_PED/CAR_DENSITY_MULTIPLIER, 0 while a cutscene is loaded, 1 after the
    // mission cleanup (0x468560).
    float PedDensityMultiplier{1.f};
    float CarDensityMultiplier{1.f};
    // The drawn camera at a view (the cutscene's FlyBy, the script camera).
    void ApplyCameraView(const FVector& Location, const FRotator& Rotation, float Fov);
    sa::CrtRandom Random;
    sa::Vector3 GtaOrigin{};
    bool BalanceOverridden{};
    float BalanceOverride{};
    UPROPERTY()
    TObjectPtr<UMaterialParameterCollection> WorldParameters;
    UPROPERTY()
    TArray<TObjectPtr<ASaWorldBatch>> RenderedBatches;
    sa::WorldRenderer Renderer;
    sa::CullZones Zones;
    sa::Occlusion Occluders;
    sa::WaterLevel Water;
    sa::CollisionWorld Collision;
    // -SaPed: a ped walking with WALK_player in the ported animation clump, its root
    // movement moving it and the ground height under it.
    UPROPERTY()
    TObjectPtr<AActor> PedActor;
    UPROPERTY()
    TObjectPtr<UPoseableMeshComponent> PedMesh;
    // -SaPed=cj: CJ's body from the clothes builder, skinned on the CPU each frame.
    UPROPERTY()
    TObjectPtr<UProceduralMeshComponent> PedBody;
    UPROPERTY()
    TArray<TObjectPtr<UTexture2D>> PedBodyTextures;
    struct FCjSection
    {
        TArray<int32> Vertices;  // body vertex of each section vertex
        TArray<int32> Triangles; // section vertex indices, RenderWare order
    };
    TArray<FCjSection> PedBodySections;
    sa::ClothesMesh PedBodyMesh;
    TArray<int32> PedBodyBoneFrames;        // body bone index -> clump frame
    // Declared so that the animation manager (hierarchies) and the player control (delete
    // callbacks) outlive the clump's associations.
    sa::AnimManager PedAnims;
    sa::PlayerControl PedPlayer;
    sa::AnimBlendClump PedClump;
    std::int32_t PedAnimGroup{};           // CPed::m_nAnimGroup
    bool PedWearingBalaclava{};            // CPedClothesDesc::GetIsWearingBalaclava of CJ's clothes
    float PedStartDrop{};                  // -SaPedAt's fourth number: metres above the ground at the start
    float PedStatsHeadingChangeRate{15.f}; // m_pStats->m_fHeadingChangeRate (STAT_PLAYER, from SpawnPed)
    TArray<int32> PedFrameParent;          // clump frame -> parent frame, -1 at the root
    TArray<FTransform> PedInverseBind;     // per clump frame, GTA axes
    TArray<int32> PedFrameBones;           // clump frame -> Unreal bone
    TArray<FTransform> PedReferenceComponent;
    sa::SurfaceInfos PedSurfaces;
    TUniquePtr<sa::PedPhysicsWorld> PedPhysicsWorld;
    sa::PedPhysicsState PedPhysics;
    // Level objects (object.dat rows) waiting for the ped physics world: entity, model, data.
    struct FPendingObject
    {
        std::int32_t Entity{};
        std::int32_t Model{};
        sa::PedObjectInfo Info;
        int32 RenderIndex{};
    };
    TMap<std::int32_t, int32> ObjectRenderIndex; // collision entity -> renderer entity
    TSet<std::int32_t> PedMovingObjects;         // in the moving list last frame
    TArray<FPendingObject> PendingObjects;
    TSet<int32> PedObjectsTouched;      // logged once each
    // The vehicles in the peds' collision world (docs/notes/ped-vehicles.ru.md): each live car's
    // CollisionWorld vehicle entity (CPhysical::Add), the entities of removed cars for reuse and
    // one collision model per vehicle model (CVehicleModelInfo's, with the suspension lines).
    TMap<int32, TWeakObjectPtr<ASaVehicle>> PedVehicleEntities;
    TArray<int32> FreePedVehicleEntities;
    TMap<FString, int32> PedVehicleModels;
    TSet<int32> PedVehiclesTouched;     // logged once each
    // Before the peds' CWorld::Process: every car into the ped world (matrix, sector lists,
    // CPhysical state); after it: what the peds' collision changed back into the cars.
    void SyncPedVehicles();
    void ApplyPedVehicles();
public:
    // CTaskSimpleCarSetPedOut::PositionPedOutOfCollision (0x6479B0) for the player leaving the
    // player's vehicle by Door (bug 317, PedOutOfCollision.h): the ped is moved out of a wall.
    // With KnockedOff, CPed::PositionPedOutOfCollision (0x5E0820) of that ped state alone
    // (CEventKnockOffBike::SetPedSafePosition); returns whether it placed the ped.
    bool PositionPlayerOutOfVehicleCollision(int32 Door, const TCHAR* Source,
        sa::PedPhysicsState* KnockedOff = nullptr, bool bFindClosestNode = false);
private:
    bool bOutOfCollisionBoatWarned{};
    // A vehicle knocks the ped down (docs/notes/car-hits-ped.ru.md): the collision event scan of
    // CPedIntelligence::ProcessFirst, the vehicles' own collision passes against the ped
    // (CPed::KillPedWithCar from their tail, the ped's passes again once a vehicle moved it), and
    // the vehicle CTaskSimpleGetUp looks at.
    void PedProcessFirst(sa::PedPhysicsState& Ped);
    void PedHitByVehiclePass(ASaVehicle* Car, sa::VehiclePhysicsState& State, sa::PedPhysicsState& Ped, float Intensity);
    void SyncVehiclePed(ASaVehicle* Car);
    void PedPassesAfterVehicles();
    // The vehicles another vehicle took out of their safe positions run their passes again.
    void VehiclePassesAfterVehicles();
    void LogTrafficOverlaps();
    // Vehicle against vehicle of the last minute, for the smoke log.
    int32 VehicleContacts = 0;
    int32 VehicleRepasses = 0;
    void SyncPedIgnoredVehicle(const sa::PedPhysicsState& Ped, sa::PedJumpContext& Context);
    sa::CarHitVehicle MakeCarHit(ASaVehicle* Car, const sa::VehiclePhysicsState& State, const sa::Matrix& Matrix,
        const sa::Vector3& MoveSpeed, const sa::Vector3& TurnSpeed) const;
    sa::CarHitPed MakeCarHitPed(sa::PedPhysicsState& Ped);
    void ReportCarHit(sa::PedPhysicsState& Ped, const sa::CarHitVehicle& Hit, const sa::CarHitEffects& Effects,
        float Intensity, float HealthBefore, const TCHAR* Source);
    bool PedSafeBeforeVehicles{};       // the ped was in a safe position when its own frame ended
    TUniquePtr<sa::PedJumpContext> PedJumpContext; // refers to the ped members above
    TUniquePtr<sa::PedIntelligence> PedIntelligence; // CPedIntelligence: jump, fall, get up
    std::int32_t PedLastTaskType{-1};               // logged when it changes
    sa::DummyObjects PedDummies;           // CPopulation's dummy objects of the level
    sa::PedDamageWorld PedDamage;          // CPlayerInfo / cheat state the damage response reads and writes
    sa::WeaponInfoTable WeaponTable;       // CWeaponInfo::aWeaponInfo (weapon.dat)
    sa::MeleeData MeleeTable;              // CTaskSimpleFight::m_aComboData (melee.dat)
    bool WeaponsLoaded{};
    sa::PedWeapons PedWeaponSlots;         // CJ's CPed::m_aWeapons and CPlayerPedData weapon fields
    bool bPlayerCanDoDriveBy{true};        // CPlayerInfo::m_bCanDoDriveBy (+0x153), from the save
    TMap<int32, FString> WeaponModelPaths; // legacy model id -> content/weapons/<model>.glb
    TMap<int32, FSaWeaponModel> WeaponModels;
    UPROPERTY()
    TObjectPtr<UProceduralMeshComponent> WeaponMesh; // CPed::m_pWeaponObject, drawn at BONE_R_HAND
    int32 WeaponMeshModel{-1};
    UPROPERTY()
    TArray<TObjectPtr<UTexture2D>> WeaponTextures;
    UPROPERTY()
    TObjectPtr<UTexture2D> WeaponIcon;     // the shown model's "<model>icon" for the HUD
    UPROPERTY()
    TObjectPtr<UTexture2D> WeaponCrosshair; // its "<model>CROSSHAIR" (CHud's first-person scope)
    int32 WeaponIconModel{-1};
    // Aiming and firing (SaBootstrapWeapons.cpp, docs/notes/weapons.ru.md).
    bool PedAimWanted() const;
    sa::AimWeaponPed PedAimPed() const;
    void FirePedWeapon(const sa::Vector3& Origin, const sa::Vector3& Barrel);
    // The camera weapon's photograph (SaBootstrapPhoto.cpp, docs/notes/photograph.ru.md).
    void FirePedCamera(const sa::Vector3& Origin);
    bool TakePedPhotograph();
    void PhotoFrame(float DeltaSeconds);
    void SavePhotoToGallery();
    void PhotoCaptured(int32 Width, int32 Height, const TArray<FColor>& Pixels);
    sa::PhotoState Photo;
    sa::Vector3 PhotoFireOrigin{};
    float PhotoSnapAccumulatorMs{};
    uint8 PhotoFlashShade{};
    FString PhotoPendingFile;
    FDelegateHandle PhotoCaptureHandle;
    // The player's mobile phone (SaBootstrapPhone.cpp, docs/notes/mobile-phone.ru.md).
public:
    void PlayerUseMobilePhone(bool bStart); // TASK_USE_MOBILE_PHONE (0x0729) on the player
private:
    sa::MobilePhonePed PhonePed();
    void StepPedPhone(sa::PlayerControlInputs& In, sa::PlayerControlOutputs& Out);
    void ReleasePhoneWeaponLock();
    void PhoneCommandLine();
    double PhoneCallStart{-1.0}, PhoneCallStop{-1.0};
    bool bPhoneCallParsed{};
    std::unique_ptr<sa::MobilePhoneTask> PedPhoneTask;
    sa::MobilePhonePlayerData PedPhoneData;
    bool bPedPhoneFlags{};
    // The gun task (CTaskSimpleUseGun in the secondary attack slot) and what runs it.
    void UpdatePedGun(bool OnFoot);
    // ProcessPlayerWeapon's target button for a melee weapon: free aiming and the mouse target (bug 264).
    void UpdatePedMeleeTarget(bool OnFoot);
    void InitPedDuck();
    void PedDuckPad(sa::ControllerState& Pad);
    void ControlPedDuck(bool Start, bool Ducked);
    void ProcessPedDuckTask();
    void AbortPedDuck();
    void ClearPedGunAnimation();
    sa::DuckInputs PedDuckInputs() const;
    sa::UseGunPed PedTaskView();
    std::unique_ptr<sa::DuckTask> PedDuckTask;
    TArray<double> PedDuckPressTimes;
    int32 PedDuckPressIndex{};
    uint32 PedDuckStartMs{}, PedLastShotMs{};
    bool PedHadShot{};
    void UpdatePedFight(bool OnFoot);
    void AbortPedFight();
    // CTaskSimplePlayerOnFoot::PlayerControlFighter (SaBootstrapFight.cpp); true when it asks for the duck.
    bool PedFighterControl(const sa::PlayerControlInputs& In);
    std::unique_ptr<sa::FightTask> PedFightTask;
    bool PedAutoFight{};
    void PedGunAfterPose();
    void PedWeaponAudio(const sa::WeaponEvents& Events); // the events' AddAudioEvent calls
    void AbortPedGun();
    bool EnsurePedAnimGroup(std::int32_t Group); // the group's animation block, loaded on first use
    bool PedGunMoves() const;              // the task aims a two-handed gun: PlayerControlZeldaWeapon
    sa::UseGunInputs PedGunInputs() const;
    FVector PedLocalToWorld(const FVector& Local) const;
    std::unique_ptr<sa::UseGunTask> PedGunTask;
    sa::PedIk PedIkState;                  // CPedIK's torso orientation and flags
    float PedLookPitch{};                  // CPlayerPedData::m_fLookPitch
    std::int32_t PedSwimMoveState{1};      // CPed +0x538
    bool PedAimModeWanted{};               // SetNewPlayerWeaponMode(MODE_AIMWEAPON) this step
    // CTaskSimpleIKManager's arm slots (CTaskSimpleIKPointArm, right then left) and their chains.
    std::unique_ptr<sa::IkPointArmTask> PedArmTasks[2];
    bool PedArmTargetsSelf[2]{};           // the chain's entity is the ped itself (bone 0x16)
    void ProcessPedArmTasks();             // CTaskSimpleIKManager::ProcessPed
    void UpdatePedArmChains();             // IKChainManager_c::Update for the ped's chains
    sa::AnimRwMatrix PedClumpBoneMatrix(int32 BoneId) const; // the bone's world matrix of the clump's frames now
    // The look-at IK (CTaskSimpleIKLookAt, SaBootstrapIkLookAt.cpp): g_ikChainMan's look-at
    // chains and g_boneNodeMan, the player's LOOK_AT slot, and the ambient peds' (FAmbientPed).
    std::shared_ptr<FSaIkLookAtWorld> IkLookAtWorld;
    std::shared_ptr<FSaPedLookAt> PedLookAt;
    FSaPedLookAt& PlayerLookAt();
    // IKChainManager_c::CanAcceptLookAt (0x6188B0) for a ped at Position.
    bool CanAcceptLookAt(const sa::Vector3& Position, bool bOnScreen, bool bAlive) const;
    void PlayerLookAtRequest(const TCHAR* IdString, const sa::IkLookAtInfo& Info, int32 Priority);
    void ProcessPlayerLookAt();            // CTaskSimpleIKManager::ProcessPed, the LOOK_AT slot
    void UpdatePlayerLookAtChain();        // IKChainManager_c::Update, slot 0
    void AmbientPedLookAtRequest(const sa::PopulationPed& Ped, const TCHAR* IdString, const sa::IkLookAtInfo& Info,
        int32 Priority);
    bool AmbientPedIkBusy(int32 PedId) const;
    void ProcessAmbientPedLookAt(FStreamedState::FAmbientPed& Ambient);
    void UpdateAmbientPedLookAtChain(FStreamedState::FAmbientPed& Ambient, const sa::PopulationPed& Ped);
    // NpcFirer: DoBulletImpact's firer when a script ped shot (FireNpcShot), else the player.
    void BulletImpactOfShot(std::int32_t Type, const sa::WeaponInfo& Info, const sa::InstantHitResult& Shot,
                            const FNpcShot* NpcFirer = nullptr);
    uint8 VehicleEngineStatus{};           // CAutomobile's damage manager engine status (bullets)
    FTransform PedStepFrame(int32 BoneId) const;
    int16 PedCameraMode{4};                // Cams[0].m_nMode: MODE_FOLLOWPED (4) or MODE_AIMWEAPON (53)
    bool PedFreeAiming{};                  // CPlayerPedData::m_bFreeAiming
    int32 PedGunflashSteps{};              // the gunflash frame is drawn while above zero
    sa::FollowCameraOutputs PedAimCamera;  // the last aim camera step (the shot reads it)
    // Thrown, area-effect and first-person weapons (SaBootstrapWeaponEffects.cpp, bug 31):
    // CTaskSimpleThrowProjectile, CProjectileInfo's thrown objects, CShotInfo and the
    // first-person cameras with their crosshair.
    struct FWeaponEffectsHost;
    TSharedPtr<FWeaponEffectsHost> WeaponEffects;
    std::unique_ptr<sa::ThrowProjectileTask> PedThrowTask;
    FWeaponEffectsHost& WeaponEffectsHost();
    bool UpdatePedThrow(bool OnFoot);      // false when the active weapon is not thrown
    void AbortPedThrow();
    void FirePedThrown(const sa::Vector3& Point, const sa::Vector3* Target);
    void FirePedAreaEffect(const sa::Vector3& Origin, const sa::Vector3& Barrel);
    void StepShotInfos();                  // CShotInfo::Update (before CExplosion::Update)
    void StepThrownProjectiles();          // CProjectileInfo::Update (after it)
    void DrawThrownProjectiles(float Alpha);
    // The parts that come off cars (SaBootstrapFlyingParts.cpp, bug 288): CAutomobile::
    // SpawnFlyingComponent's temporary CObjects in the moving objects' world, drawn with copies of
    // their frame's meshes, removed by CPopulation::ManageObject.
    struct FFlyingPartState
    {
        int32 Entity{-1};                  // the CollisionWorld object entity
        int32 Slot{};                      // its CObjectPool slot (the ManagePopulation slice)
        int32 Model{};
        uint32 RemovalTime{};
        sa::Vector3 BoundCentre{};
        float BoundRadius{};
        sa::Matrix Previous, Current;
        TArray<TWeakObjectPtr<UMeshComponent>> Meshes;
    };
    TArray<FFlyingPartState> FlyingPartStates;
    TMap<int32, int32> TempColModelIds;    // CTempColModels' model id -> CollisionWorld model
    void StepFlyingParts();
    void AddFlyingPart(ASaVehicle::FFlyingPart& New, int32 VehicleEntity);
    void ManageFlyingParts(const sa::Vector3& Centre, uint32 FrameCounter);
    void DrawFlyingParts(float Alpha);
    int16 PedFirstPersonMode{};            // TheCamera.m_PlayerWeaponMode for a first-person weapon (0 none)
    // The sniper rifle's shot (SaBootstrapSniper.cpp, docs/notes/sniper-shot.ru.md): CBulletInfo's
    // pool, the moon's size counter (0x8D4B60) and CWeapon::FireSniper for the player.
    sa::BulletInfos SniperBullets;
    std::int32_t MoonSizeCounter{};
    bool FirePedSniper(std::int32_t Type, std::int16_t Damage);
    void StepSniperBullets();              // CBulletInfo::Update (after CProjectileInfo::Update)
    // The ped under the mouse aim and its triangle (SaBootstrapMouseTarget.cpp,
    // docs/notes/mouse-target.ru.md).
    sa::MouseTargetState PedMouseTarget;
    void ComputePedMouseTarget(const sa::ShotCamera& Camera, std::int32_t Type, std::int32_t Skill);
    void DrawPedMouseTarget();             // Game::RenderEffects' DrawTriangleForMouseRecruitPed
    // CBulletTraces (SaBootstrapBulletTraces.cpp, docs/notes/bullet-traces.ru.md, bug 319):
    // DoBulletImpact's AddTrace of every instant-hit shot, CSpecialFX::Update's Update once a
    // 30 FPS frame, and CSpecialFX::Render's streaks every frame.
    sa::BulletTraces BulletTraceState;
    void AddShotTrace(const sa::Vector3& Start, const sa::Vector3& End, bool bPlayerFirer);
    void StepBulletTraces();
    void DrawBulletTraces(float Alpha);
    TWeakObjectPtr<AActor> BulletTraceActor;
    TWeakObjectPtr<UProceduralMeshComponent> BulletTraceMesh;
    int32 BulletTracesAdded{};
    int32 BulletPassSounds{};
    // The player's gang (SaBootstrapPlayerGroup.cpp, docs/notes/player-group.ru.md): recruiting
    // ambient peds into the scripts' player group, the follow and wait orders, the followers'
    // CTaskComplexGangFollower, their seats in the player's car and the attack order.
    struct FPlayerGroupFollower
    {
        sa::GangFollowerState Follow;
        sa::GangFollowerTask Task{sa::GangFollowerTask::SeekLeader};
        uint32 TaskEndsMs{};               // the stand-still's 500 ms, the pause's 50 ms
        int32 StaticCounter{};             // CPedIntelligence +0x274: steps without moving
        sa::Vector3 LastPosition{};
        int32 MoveState{1};                // the move clip blended in (CPed::m_nMoveState)
        bool bGather{};                    // CEventPlayerCommandToGroupGather's seek (7.5 m)
        bool bBoarding{};                  // ComputeResponseLeaderEnteredCar: to the car's door
        int32 WaitFor{-1};                 // the member it lets in first (population id, -1 the player)
        int32 Seat{-1};                    // in the player's car: the passenger seat
        TWeakObjectPtr<ASaVehicle> Car;
        int32 AttackTarget{-1};            // PlayerGaveCommand_Attack's ped (population id)
        bool bLoggedTask{};
    };
    TMap<int32, FPlayerGroupFollower> PlayerGroupFollowers; // by population id
    sa::PlayerGroupControl PlayerGroupControl;
    bool bPlayerGroupWasDriving{};         // CEventLeaderEnteredCarAsDriver once per entry
    bool bPlayerGroupMembersFollow{true};  // CPedGroup::m_bMembersEnterLeadersVehicle (+4) of the player's group
    bool StepSeatedFollower(FAmbientPedPhysics& Physics, sa::PopulationPed& Ped); // in the player's car
    void StepPlayerGroup();                // CPlayerPed::ProcessGroupBehaviour and the group's events
    void StepPlayerGroupAttack();          // the life of CTaskAllocatorPlayerCommandAttack
    // The follower's step inside StepAmbientPedPhysics: true when it moved the ped (the walk
    // vector is then the move clip's root shift).
    bool StepPlayerGroupFollower(FAmbientPedPhysics& Physics, sa::PopulationPed& Ped, bool& bMoving);
    bool IsPlayerGroupFollower(int32 PopulationId) const { return PlayerGroupFollowers.Contains(PopulationId); }
    // The membership keeps script handles (>= 0, the player -1 apart); an ambient follower is a
    // handle below -1 made from its population id. The bias keeps the negative ids of the test
    // and script-made ambient peds (-1000, ...) below -1 too: -2 - id made them positive, and
    // the scripts' step took them for script peds that do not exist and dropped them.
    static constexpr std::int32_t kAmbientGroupHandleBias = 1 << 20;
    static std::int32_t AmbientGroupHandle(int32 PopulationId) { return -2 - (PopulationId + kAmbientGroupHandleBias); }
    static int32 PopulationOfGroupHandle(std::int32_t Handle) { return -2 - Handle - kAmbientGroupHandleBias; }
    void RecruitAmbientPed(int32 WorldId);  // CPlayerPed::MakeThisPedJoinOurGroup
    void ForgetPlayerGroupFollower(int32 PopulationId);
    // CPedGroups::Process's membership half (0x5FC800, CPedGroupMembership::Process 0x5FBA60) for
    // every active group: dead members and followers beyond the group's separation leave, a new
    // leader is appointed, an empty group is removed (SaBootstrapPedGroupMembership.cpp).
    void ProcessPedGroupMembership();
    // CAccidentManager (SaBootstrapAccidents.cpp): CTaskSimpleDead::ProcessPed reports a dead
    // ambient ped; the population's removal clears its slot (CEntity::CleanUpOldReference).
    void ReportAmbientAccident(int32 PopulationId);
    void ForgetAccidentPed(int32 PopulationId);
    void LogAccidentStats();
    sa::AccidentManager AccidentStorage;           // the instance GetAccidentManager allocates
    sa::AccidentManager* AccidentInstance{};       // CAccidentManager's lazily made instance
    int32 AccidentsReported{}, AccidentsForgotten{};
    TWeakObjectPtr<AActor> MouseTargetActor;
    TWeakObjectPtr<UProceduralMeshComponent> MouseTargetMesh;
    TStrongObjectPtr<UTexture2D> MouseTargetWhite;
    UMaterialInterface* FxAlphaMaterial(UTexture2D* Texture); // the FX host's alpha material for a texture
    // CPostEffects::SpeedFX (SaBootstrapSpeedFx.cpp, docs/notes/speed-fx.ru.md).
    void DrawSpeedFx();
    // -SaSurvey=<file>: many places, clocks and weathers in one off-screen run
    // (SaBootstrapSurvey.cpp, docs/notes/colour-survey.ru.md).
    struct FSurveyShot
    {
        FString Name;
        FVector3f Eye, Look;
        int32 Hour{}, Minute{}, Weather{};
        float FilterLight{-1.f}; // the original's smoothed player lighting of the colour filter, -1: none
    };
    TArray<FSurveyShot> SurveyShots;
    int32 SurveyIndex{-1};
    double SurveyShotSeconds{};
    float SurveyWaitSeconds{8.f};
    FString SurveyPrefix;
    bool bSurveyScreenshotPending{};
    void LoadSurvey();
    bool SurveyActive() const;
    void HoldSurveyShot();
    void StepSurvey(float DeltaSeconds);
    bool PlayerDrawHidden() const;         // cutscene, or CCamera::CamControl's first-person modes
    int32 LastLoggedSniperFov{-1};
    float LastLoggedSniperFovEnd{-1.f};
    void UpdatePedFirstPersonMode();       // ProcessPlayerWeapon's first-person entry, on the step
    sa::FollowCameraOutputs ProcessPedFirstPersonCamera(const sa::FollowCameraInputs& In);
    // The explosion and fire calls of the weapons (SaBootstrapExplosions.cpp, end of the file).
    void WeaponExplosion(int32 Creator, int32 Type, const sa::Vector3& Position);
    bool WeaponExtinguish(const sa::Vector3& Position, float Radius, float Strength, std::vector<sa::Vector3>* Steam);
    bool WeaponCreepingFire(const sa::Vector3& Position);
    void WeaponSetCarsOnFire(const sa::Vector3& Position, float Radius, int32 Creator);
    void WeaponSetWorldOnFire(const sa::Vector3& Position, float Radius, int32 Creator);
    void WeaponPedFire(int32 Ped, int32 Creator);
    bool PedAutoAim{}, PedAutoFire{};      // -SaPedAim / -SaPedFire: hold the buttons (captures)
    // -SaPedAimAtPed: the aim camera is turned onto the nearest living ambient ped (checks only;
    // SaBootstrapShotDamage.cpp). The last shot's line corrects for the crosshair's offset.
    bool PedAimAtPed{};
    bool bPedAimShotValid{};
    sa::Vector3 PedAimShotDir{}, PedAimShotFront{};
    int32 PedAimTarget{INDEX_NONE};
    // The aim is on a target (both errors under 0.01 rad, the crosshair's offset known): with
    // -SaPedAimAtPed / -SaPedAimAtDriver, -SaPedFire holds the fire button only then.
    bool bPedAimOnTarget{};
    void AimAtNearestPed(sa::FollowCameraInputs& In, const sa::FollowCameraState& Camera, bool bFirstPerson = false);
    void NoteAimShot(const sa::Vector3& Start, const sa::Vector3& End);
    // Blood (SaBootstrapBlood.cpp, docs/notes/blood.ru.md): Fx_c::AddBlood, the stains of
    // CShadows' permanent and static lists, CTaskSimpleDead's pool under a dead ambient ped.
    sa::BloodState BloodFx;
    sa::PermanentShadows BloodPermanentShadows;
    sa::StaticShadows BloodStaticShadows;
    std::array<float, sa::StaticShadows::kCount> BloodStainGroundZ{};
    std::array<std::uint8_t, sa::StaticShadows::kCount> BloodStainLighting{}; // the ground's CColLighting byte
    TMap<int32, sa::DeadPedBlood> DeadPedBloods;   // by population id
    TSet<int32> DeadPedPoolsLogged;
    uint32 BloodCalls{}, BloodParticles{};
    int32 BloodSystem{-1};                          // Fx_c::m_fxSysBlood (prt_blood)
    TWeakObjectPtr<AActor> BloodStainActor;
    TWeakObjectPtr<UProceduralMeshComponent> BloodStainMesh;
    bool bBloodStainMaterialTried{};
    UMaterialInterface* BloodStainMaterial{}; // owned by the FX host's material map
    void AddBlood(const sa::Vector3& Point, const sa::Vector3& Direction, int32 Count, float Brightness, const TCHAR* Source);
    void AddBloodParticle(const sa::Vector3& Point, const sa::Vector3& Velocity, const sa::fx::ParticleMult& Mult,
        float Brightness);                          // SaBootstrapExplosions.cpp: the FX manager lives there
    UMaterialInterface* BloodPoolMaterial();        // SaBootstrapExplosions.cpp
    void StartDeadPedBlood(int32 PopulationId);
    void StepBlood();
    // CPed::PreRenderAfterTest for a ped that lost its head (RemoveBodyPart.h): the neck's blood.
    void StepHeadlessPeds();
    // The CPed fields of an ambient ped or of a traffic car's occupant a shot has reached.
    const sa::PedPhysicsState* AmbientPedState(int32 PopulationId) const;
    void DrawBlood();
    // Bodies (SaBootstrapBodies.cpp, bugs 61 and 62): bloody footprints and the peds of traffic cars
    // that a shot reaches through CheckForShootingVehicleOccupant.
    void PedFootLanded(sa::PedPhysicsState& Ped, const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent,
        std::int32_t FootEvent, const TCHAR* Who);
    void PedJumpBloodyFootprints(sa::PedPhysicsState& Ped, const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent,
        const TCHAR* Who);
    void MarkFootprintsAroundBody(int32 PopulationId, const sa::DeadPedBlood& Task, const sa::PedPhysicsState& Body);
    static int32 TrafficOccupantId(int32 Car, int32 Seat); // the ambient ped id of a traffic car's seat (-1 driver)
    // A traffic car's occupant a shot has reached: the CPed fields its damage and death use.
    struct FInCarOccupant
    {
        int32 CarId{-1};
        int32 Seat{-2};
        sa::PedPhysicsState State;   // health, flags, state; the matrix is the seat's at the shot
        sa::PedDamageWorld Damage;
        sa::DieInCarTask Task;       // CTaskComplexDieInCar once the ped is dead
        bool bDying{};
        bool bTaskStarted{};
    };
    TMap<int32, FInCarOccupant> InCarOccupants;
    bool ShotHitsVehicleOccupant(sa::InstantHitResult& Shot);
    bool PedWalkToBodyPad(sa::ControllerState& Pad); // -SaPedWalkToBody (checks only)
    bool PedWalkToBody{};
    bool PedAimAtDriver{}; // -SaPedAimAtDriver (checks only): the aim at the nearest traffic driver's head
    bool PedStopAtDeadDriver{}; // -SaPedStopAtDeadDriver (checks only): -SaPedAim/-SaPedFire let go once a shot driver is dead
    bool bPedSawDeadDriver{};   // latched: stays let go after the body is pulled out
    bool PedAimAtHead{};   // -SaPedAimAtHead (checks only): -SaPedAimAtPed aims at the head bone, not the chest
    int32 PedWalkBody{INDEX_NONE};
    sa::Vector3 PedWalkTarget{};
    std::uint32_t PedWalkLogTime{};
    bool bPedWalkDone{};
    bool ShootVehicleOccupant(int32 Id, std::int32_t Weapon, std::int32_t Damage, std::int32_t Piece, std::int32_t Direction);

    // The vehicles' particles and skidmarks (SaBootstrapVehicleFx.cpp, docs/notes/vehicle-fx.ru.md):
    // CSkidmarks, the wheels' dust and smoke, the exhaust and the overheating engine's smoke.
    sa::vehfx::Skidmarks Skidmarks;
    sa::vehfx::World VehicleFxWorld;                // the statics the functions keep (the exhaust factor)
    TMap<TWeakObjectPtr<ASaVehicle>, sa::vehfx::VehicleState> VehicleFxStates; // by vehicle
    uint32 VehicleFxNextId{1};
    std::array<int32, 17> VehicleFxSystems{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    uint32 VehicleFxParticles{}, VehicleFxLoggedUnported{};
    int32 VehicleFxLogCountdown{};
    bool bVehicleFxHealthSet{};                     // -SaVehicleHealth= applied
    bool bVehicleDoorDamageSet{};                   // -SaVehicleDoorDamage= applied
    TWeakObjectPtr<AActor> SkidmarkActor;
    TWeakObjectPtr<UProceduralMeshComponent> SkidmarkMesh;
    bool bSkidmarkMaterialTried{};
    UMaterialInterface* SkidmarkMaterial{};         // owned by the FX host's material map
    void StepVehicleFx();
    void DrawSkidmarks();
    // SaBootstrapExplosions.cpp: the FX manager's side (static systems, the overheat system).
    void AddVehicleParticle(const sa::vehfx::Particle& Particle);
    int32 CreateVehicleFxSystem(const sa::Matrix& Matrix, const char* Name, const sa::Vector3& Point);
    void SetVehicleFxParent(int32 System, const sa::Matrix& Matrix);
    sa::fx::Manager* VehicleFxManager();
    UMaterialInterface* SkidmarkTextureMaterial();
    bool VehicleFxSphereVisible(const sa::Vector3& Centre, float Radius);
    void PlayVehicleFxSystem(int32 System);
    // The weapons' particles (WeaponFx.h, docs/notes/weapon-fx.ru.md): the gun smoke and flash of
    // a shot, the bullet's impact, the area-effect weapon's system (CWeapon::m_pFxSystem).
    uint32 FxProbeFrames{};                         // -SaFxProbe= (SaBootstrapVehicleFx.cpp)
    std::uint8_t RifleGunshotCounter{};             // the byte at 0xC8A80C (every second rifle shot)
    int32 WeaponFxSystem{-1};
    // ShooterMatrix / ShooterWorldId: a ped other than the player (its gun flash follows it).
    void WeaponGunshotFx(std::int32_t Type, const sa::WeaponInfo& Info, const sa::Vector3& Muzzle,
                         const sa::Vector3& Direction, const sa::Matrix* ShooterMatrix = nullptr,
                         int32 ShooterWorldId = -1);
    void WeaponImpactFx(const sa::Vector3& Point, const sa::Vector3& Normal, std::uint32_t Surface, std::int32_t Amount,
                        float Brightness);
    void WeaponEffectFx(const char* Name, const sa::Vector3& Start, const sa::Vector3& Direction);
    void StopWeaponEffectFx();
    float PedHeadZ{};                      // the head bone's world z of the last skinned pose
    float PedHeadBreathZ{};                // 0.1 m along the head bone, for the breath under water
    sa::EntityLights PedLights;            // the ped's RenderWare lights of the last frame
    sa::ColourFilterLight ColourFilterLight; // CPostEffects' smoothed player lighting (0xC4032C)
    sa::ColourFilterTuning ColourFilterTuning; // stream.ini's pe_lighting* (CStreaming::ReadIniFile)
    float DNBalance{1.0f};                 // CCustomBuildingDNPipeline::m_fDNBalanceParam of the last frame
    bool PedVertexLighting{};              // M_GtaPedVertex is cooked: light the body per vertex
    float PedHeading{};                    // CPed::m_fCurrentRotation, radians
    bool PedAutoWalk{};                    // -SaPedAutoWalk: hold forward (captures)
    bool PedAutoJump{};                    // -SaPedAutoJump: press jump every 2 s (captures)
    float PedAutoJumpClock{};
    sa::FollowCamera PedCamera;            // TheCamera's follow-ped camera
    TUniquePtr<sa::CameraCollision> PedCameraCollision; // the cone cast's cache and state
    // The camera's flight between modes (SaBootstrapCameraTransition.cpp,
    // docs/notes/camera-transition.ru.md).
    sa::CameraTransition CamTransition;    // TheCamera's transition fields
    bool bCameraJustSwitched{};            // TheCamera.m_bJust_Switched of the last camera step (audio Doppler)
    bool bCameraLookingAway{};             // the last pushed pose looked behind or aside (FollowCameraOutputs::lookBehind)
    const TCHAR* PendingCameraCut{};       // RequestCameraCut's reason until the next drawn view takes it
    int16 ActiveCameraMode{-1};            // Cams[0].m_nMode of the last camera step (-1: none yet)
    sa::CameraTransitionCam ActiveCameraView; // that camera's own view after its step
    float ActiveCameraBeta{};              // and its m_fHorizontalAngle
    float CameraBlendWeight{1.f};          // the part of the camera's own turn the blended view shows
    float CameraAimToggleMs{};             // -SaCameraAimToggle=<ms>: aim every other period (checks)
    bool bLoggedTransitionBeta{};
    void InitCameraTransition();
    bool CameraAimToggleHeld() const;
    // CamControl's switch to a mode: starts the transition and restarts the camera as
    // CCamera::StartTransition does. False when the mode is shown at once.
    bool BeginCameraMode(int16 Mode, sa::FollowCameraState& Camera);
    bool bCameraJustCameOutOfGarage{};     // CCamera::m_bJustCameOutOfGarage of this frame's CamControl
    bool bGarageCameraDrawn{};             // the active MODE_FIXED is the garage camera's
    // CCamera::RestoreWithJumpCut (0x50BAB0) and what the next CamControl makes of it: the
    // player's follow camera (on foot or in the car) restarts behind its target, the flight ends
    // and the drawn camera cuts. Bug 229.
    void CameraRestoreWithJumpCut(const TCHAR* Why);
    // CCamera::SetCameraDirectlyBehindForFollowPed_CamOnAString (0x50BD40).
    void CameraSetBehindPlayer(const TCHAR* Why);
    // CCamera::Init (0x5BC520) as CGame::ReInitGameObjectVariables runs it before a load: the
    // ped camera's CCam and CCamera fields from scratch (the zoom levels are the save's).
    void CameraReinitialiseForLoad();
    // The follow camera the player's state shows: the car's in a car, the ped's on foot.
    sa::FollowCameraState& PlayerFollowCamera();
    // The camera's step as CCamera::Process shows it: blended with the old view while flying.
    sa::FollowCameraOutputs BlendCamera(const sa::FollowCameraOutputs& Out, const sa::FollowCameraState& Camera,
        const sa::Vector3& FrontBefore, bool bTargetIsVehicle, const sa::Vector3& TargetPosition);
    sa::PadInput PedPad;                   // CPad 0 (keyboard and mouse)
    sa::Vector3 PedCameraForward{0.f, 1.f, 0.f};
    float PedCameraOrientation{};
    TArray<FString> EntityModelNames;
    bool WaterLoaded{};
    // The water's drawing (SaBootstrapWater.cpp): once a drawn frame, after the renderer.
    void DrawWater(float Alpha, float DeltaSeconds);
    TUniquePtr<FSaWaterState> WaterState; // on the heap: UHT property offsets are 16-bit
    // CCamera::Process writes CWeather::UnderWaterness after the weather and timecycle steps.
    float CameraUnderWaterness{};
    float CameraWaterDepth{};
    TArray<FRenderedInstance> RenderedInstances;
    TArray<float> EntityFade;
    float LodDistScale{1.2f};
    sa::MenuSettings MenuSettings;          // sa_unreal.set (CMenuManager::LoadSettings)
    FString MenuSettingsPath;
    TArray<uint8> MenuSettingsFile;         // the bytes last read or written; empty when invalid
    FString SettingsIniPath;                // SaUnrealSettings.ini (the game menu's settings); empty with -SaSettings=
    int32 AppliedAntialiasing{-1};
    int32 AppliedAnisotropy{-1};
    // The HUD, radar and pause menu (needs -SaContentRoot=); null without content.
    TSharedPtr<FSaInterface> Interface;
    TSharedPtr<class FSaGraphicsOptions> GraphicsOptions; // Unreal post effects, off by default
    // The debug menu (F8, SaDebugMenu.h); null with -SaNoDebugMenu.
    TSharedPtr<class FSaDebugMenu> DebugMenu;
    bool DebugMenuTakesInput() const;
    // The debug menu's switches: the clock frozen as -SaFreezeClock, and no haze (a debug
    // deviation: the timecycle fog starts at the far clip, no heat haze).
    bool bDebugFreezeClock{};
    bool bDebugNoHaze{};
    TUniquePtr<FSaAudio> Audio;            // CAudioEngine (P8), -SaNoAudio turns it off
    // The end of this run: the game exits, or a scenario sequence starts its next scenario.
    void EndRun(const TCHAR* Why, const TCHAR* CallSite = nullptr);
    void StartAudio();
    void TickAudio();
    // The cutscene's track (SaBootstrapCutsceneAudio.cpp): CCutsceneMgr's audio calls bound to
    // Audio, and the track's status changes logged after each CAudioEngine::Service.
    void BindCutsceneAudio();
    void TickCutsceneAudio();
    uint8 CutsceneTrackStatus{};
    double CutsceneTrackSyncLogAt{};
    TUniquePtr<FSaCutscene> CutscenePlayer;
    FString CutsceneName;           // -SaCutscene=: played from the start, like a script would
    bool CutsceneStarted{};
    bool CutsceneCleared{};
    TArray<int32> CutsceneShots;    // -SaCutsceneShots=ms,ms: screenshots at cutscene times
    int32 CutsceneShot{};
    int32 CutsceneShotLastTime{}; // the time of the last drawn frame: lower means a new cutscene
    TArray<FString> CutsceneQueue;  // -SaCutscene=a,b or all: the cutscenes still to play
    void StartCutscenePlayer();
    void LoadQueuedCutscene();
    void CaptureGameShots();        // -SaGameShots=ms,ms: frames at game times
    TArray<uint32> GameShots;
    int32 GameShot{};
    bool bGameShotsParsed{};
    std::int32_t CutscenePrevExtraColour{}; // LoadCutsceneData_preload's m_PrevExtraColour
    bool CutscenePrevExtraColourOn{};
    float CutscenePrevPedDensity{1.f}; // LoadCutsceneData_preload: 0xBC1D6C
    float CutscenePrevCarDensity{1.f}; // and 0xBC1D68, restored by DeleteCutsceneData_overlay
    sa::EntityLights CutsceneLights;      // CCutsceneObject::SetupLighting
    bool CutsceneEnterDown{};       // Enter on the last step (the skip button's JustDown)
    bool StepSkipPressed{};         // IsCutsceneSkipButtonBeingPressed on the step, for the scripts
    // The FlyBy camera owns the view: a cutscene runs and its spline has started.
    bool CutsceneCameraActive() const;
    // Bug 235: the streamed world's cutscene scene (FSaWorldStreamer::SetInstantScene) follows
    // the cutscene from its load to CLEAR_CUTSCENE; -SaCutsceneStreamExe keeps the exe's streaming.
    void UpdateCutsceneScene();
    void StepCutscene();
    void DrawCutscene(float Alpha);
    int32 DrawnEntities{};
    int32 DrawnLods{};
    int32 FadingEntities{};
    int32 DirtyBatchUpdates{};
    // The game second of the last -SaTimeCycleLog line.
    uint32 LastTimeCycleLogSecond = MAX_uint32;
    FSaFrameRecorder Recorder;
    // The player's vehicle and the driving state (SaBootstrapVehicle.cpp). The UPROPERTY itself
    // is declared near the top of the private section: UHT keeps property offsets in 16 bits,
    // and this class is larger than 64 KB.
    bool PlayerInVehicle{};
    // -SaStoryPilot (FSaScriptWorld): the enter button pressed once at the next step.
    bool ScriptPilotEnterPress{};
    // TASK_ENTER_CAR_AS_DRIVER for the player: the car his enter-car task goes to (taken on the
    // next step the player is on foot with no car task).
    TWeakObjectPtr<ASaVehicle> ScriptPlayerEnterCar;
    float InterfaceAlpha{1.f}; // the drawn frame's Alpha, for the radar's centre in a vehicle
    // Steps since StepMissionSystems last ran (once per 30 FPS frame): with Rate.frames, how far a
    // drawn frame is between the markers' last two updates (bug 307).
    int32 MarkerStepsSinceFrame{};
    TUniquePtr<FSaVehicleSession> VehicleSession;
    // -SaDriveRoute= (SaBootstrapDriveRoute.cpp, a measurement harness): the player's car driven
    // along a road route by the analogue pad; the driver's pad state for this step.
    TUniquePtr<FSaRouteDriver> DriveRoute;
    void InitDriveRoute();
    void StepDriveRoute(sa::ControllerState& DriverState);
    TUniquePtr<sa::VehicleRecording> CarRecordings;
    TArray<FString> CarRecordingFiles; // by streaming index
    // -SaCarRecording=<number>[,looped][,ai]: played on the session's car once loaded.
    int32 TestCarRecording{-1};
    bool bTestCarRecordingLooped{}, bTestCarRecordingAI{}, bTestCarRecordingStarted{};
    FString PerfName;
    float FlythroughSeconds{};
    // -SaFps: frame rate overlay averaged over half a second.
    bool bFpsOverlay{};
    double FpsWindowSeconds{};
    int32 FpsWindowFrames{};
    double FpsWindowWorstMs{};
    FString FpsText; // the last half second's figures, drawn by DrawFpsOverlay
    double ElapsedMilliseconds{};
    // 30 FPS frames of -SaPedCameraTurn= / -SaPedCameraPitch= already given (bug 208).
    float ScenarioTurnFrames{}, ScenarioPitchFrames{};
    std::uint32_t DaysPassed{};
    float SmokeSeconds{};
    bool CaptureScreenshot{};
    bool ScreenshotPending{};
    int32 CaptureBurstShot{};
    // -SaCaptureEvery=<s>: the next timed capture (game host time, ms).
    double NextTimedCaptureMs{};
    // Diagnostics: accumulated costs of the per-frame and per-step parts (perf summary).
    double CostMs[6]{};
    // The cost of SimulationStep (docs/notes/sim-rate.ru.md): logged every 10 s of game time with
    // the clock and the population ("Sim rate:").
    double StepCostTotalMs{}, StepCostMaxMs{}, StepCostWindowMs{};
    uint32 StepCostCount{}, StepCostWindowCount{};
    uint32 StepCostLastLogMs{};
    void LogSimRate();
    int32 CostFrames{};
    // The GTA sky sphere of the level (/Engine/BasicShapes/Sphere at a huge scale): it follows the
    // drawn camera, as RenderWare draws the sky around the camera.
    TWeakObjectPtr<AActor> SkyActor;
    bool bSkySearched{};
    void FollowSky();

    // The fixed step: -SaSimHz=<n> (60 by default, docs/notes/sim-rate.ru.md) steps a second of
    // real time.
    int32 SimHz{60};
    // Step-rate independence (docs/notes/sim-rate.ru.md), a deliberate deviation: on whenever
    // SimHz is not 30 (-SaSimRateExe keeps the executable's per-frame code at any rate,
    // -SaSimRateScaled turns it on at 30 Hz too). Rate is this step's share of a 30 FPS frame.
    bool bSimRateScaled{};
    sa::StepRate Rate;
    double RateFrameMsCarry{};
    // The weapon tick rate (SaBootstrapWeaponTick.cpp, docs/notes/weapon-tick-rate.ru.md): CJ's
    // on-foot step with a gun as sub-steps of 1/weaponHz s, the aim walk at moveHz.
    sa::WeaponTickConfig WeaponTick;
    sa::WeaponSubStepClock WeaponTickClock;
    bool bWeaponTicking{};                     // the last step ran sub-steps
    const sa::WeaponSubStep* PedSubStep{};     // the sub-step UpdatePed runs, null at the fixed step
    double WeaponTickCostSeconds{};
    uint32 WeaponTickCostSteps{}, WeaponTickSubSteps{}, WeaponTickLogMs{};
    void ReadWeaponTickOptions(const TCHAR* CommandLine);
    bool WeaponTickWanted() const;
    void StepPlayerOnFoot();                   // UpdatePed once, or once per sub-step
    void LogWeaponTickCost(double Seconds, int32 PedSteps);
    void UpdateStepRate();
    // CTimer::m_FrameCounter for the sites that count frames: the 30 FPS count with sim-rate.
    // The 30 FPS frame counter at the last render list (RendererInputs::alphaFrames).
    uint32 RendererAlphaFrameCounter{};
    std::vector<sa::PlacementEntity> PlacementScratch; // IsPositionClearForPed's entities
    bool bRendererAlphaFrameKnown{};
    uint32 StepFrameCounter() const { return Rate.scaled ? Rate.frameCounter : Timer.State().frameCounter; }
    // The interface's tick rate: 30 Hz with sim-rate (its flashes, fades and audio service are
    // per frame of the executable), else the step's rate.
    int32 InterfaceHz() const { return bSimRateScaled ? 30 : SimHz; }
    // A press of the collect button between two 30 FPS frames, kept for the next CPickups::Update.
    bool bPickupCollectLatched{};
    double SimAccumulator{};       // real seconds not yet stepped
    uint32 SimSteps{};             // steps taken, for the 33/33/34 ms pattern
    // The interface's own real-time tick at the same rate: the menu's input and logic and the
    // HUD's flashes and fades run once per tick, as once per frame at that frame rate.
    double InterfaceAccumulator{};
    uint32 InterfaceTicks{};       // CTimer::m_FrameCounter as the interface sees it
    uint32 InterfacePauseMs{1};    // CTimer::m_snTimeInMillisecondsPauseMode, real time
    double InterfacePauseMsExact{}; // the same clock without rounding
    float InterfaceStepThisFrame{}; // ms_fTimeStep of the ticks this frame (0 without one)
    bool bNewGameRequested{};
    // The front end before a game exists (SaBootstrapFrontend.cpp, docs/notes/frontend-menu.ru.md):
    // the main menu at start, -SaFrontend=, -SaSkipFrontend, -SaSaveDir=.
    void StartFrontend();
    void TakeFrontendLoad();
    void StartScripts();
    void FrontendFrame();
    bool bFrontend{};            // WinMain's states 6 and 7: the main menu, no game yet
    // WinMain's state 8 (Game::InitialiseGame) is under way behind the loading screen; when its
    // frames are shown, FinishInitialiseGame ends it and state 9 begins.
    bool bInitialiseGamePending{};
    bool bInitialiseGameLoad{};
    void FinishInitialiseGame();
    void GameRunning();
    // CLoadingScreen (SaBootstrapLoadingScreen.cpp): the screen's statics and the frames it drew,
    // shown one per refresh; the game waits while any are left.
    sa::LoadingScreen Loading;
    TArray<sa::LoadingScreenFrame> LoadingFrames;
    double LoadingFrameAccumulator{};
    int32 LoadingSplashChanges{};
    // -SaNoLoadingWarmup (the former way): every chunk at once, a fully shown splash held while
    // FSaWorldStreamer's preload runs.
    bool bLoadingHoldsForPreload{};
    int32 LoadingPreloadHeldFrames{};
    // The default (docs/notes/loading-warmup.ru.md): the screen's chunks follow the warm-up's
    // progress (the preload, then the PSO compiles) as the exe's follow its loading, and the last
    // drawn frame stays up between them, at most -SaLoadingWarmupMax= seconds (120).
    bool bLoadingWarmupPaced{};
    bool bLoadingPreloadDone{};
    bool bLoadingWarmupDone{};
    double LoadingAfterFrontendStart{};
    double LoadingWarmupMax{120.0};
    int32 LoadingWarmupHeldFrames{};
    // CLoadingScreen's chunk count as the front end closed: the paced chunks are logged against it.
    int32 LoadingChunksAtFrontend{};
    void PaceLoadingChunks();
    void StartLoadingScreen();
    void LoadingScreenAfterFrontend();
    bool TickLoadingScreen(float DeltaSeconds);
    void ShowLoadingFrame(const sa::LoadingScreenFrame& Frame);
    void QueueLoadingFrames(const std::vector<sa::LoadingScreenFrame>& Frames);
    double LoadingScreenFramePeriod() const;
    std::uint32_t LoadingScreenClockAfterQueue() const;
    FString FrontendLoadFile;    // the save a restart from the pause menu loads
    // Keys polled every frame: held now, or pressed since the last step took them.
    std::bitset<192> KeysDown;
    std::bitset<192> KeysPressed;
    std::bitset<192> StepKeys;     // the keys of the step being run
    // The player's controls (SaBootstrapControls.cpp, docs/notes/controls.ru.md): the action
    // table of CControllerConfigManager, and CPad 0's NewState for the step being run (the
    // keyboard and mouse through the table, or -SaTraceInput's recorded state).
    sa::ControllerConfig PlayerControls;
    sa::ControllerState StepPadState;
    // CPad 0's NewState as the devices give it, also while the player has no control (the host
    // clears StepPadState then): what the scripts' IS_BUTTON_PRESSED reads (shop menus).
    sa::ControllerState ScriptPadState;
    sa::ControllerState ScriptPadPrevious; // ScriptPadState of the step before (CPad::OldState)
    struct FScriptedKey { double StartMs{}; double EndMs{}; int32 Code{}; bool bMouse{}; };
    TArray<FScriptedKey> ScriptedKeys;     // -SaKeyPress=
    void LoadControls();
    void StepControls(bool bPlayerControl);
    sa::ControllerState DevicePadState(const std::bitset<192>& Held, bool bScripted);
    void LogUnportedControls();
    // The camera view button of CCamera::CamControl (SaBootstrapCameraZoom.cpp,
    // docs/notes/follow-camera.ru.md): the step's cycle edge waits for the next camera frame.
    void LatchCameraCycle();
    sa::PadInput TakeCameraCyclePad();
    sa::CameraZoomConditions CameraZoomConditionsNow() const;
    void BeginCameraControl(sa::PadInput& OutCyclePad);
    void CameraZoomPed(const sa::PadInput& CyclePad, float TimeStep);
    bool CameraZoomCar(const sa::PadInput& CyclePad, std::int32_t Appearance, float TimeStep,
        sa::FollowCameraState& SessionCamera);
    void EndCameraControl(const sa::PadInput& CyclePad);
    void LogUnportedCameraView(const sa::FollowCameraOutputs& Out, bool bBike, bool bBoat, bool bWanted);
    sa::CameraCycleLatch CameraCycle;      // the step's cycle edge until the next camera frame
    sa::CameraCullZoneCheck CameraCull;    // CCamera's cull zone check
    int16 CameraModeBeforeControl{-1};     // the active mode when CamControl began
    bool bLoggedWheelCam{}, bLoggedBoatHead{}, bLoggedBikeFirstPerson{};
    sa::ObbeCameraState ObbeCamera;        // the cinematic camera's statics and view
    int32 ObbeDrawnIndex{-2};              // the table index of the drawn cinematic view
    bool bLoggedObbeUnported{}, bLoggedLampPostCamera{}, bLoggedObbeCopCamera{}, bLoggedObbeOtherVehicle{};
    bool bLoggedTrainCameraTransition{};
    // -SaCameraWallCheck: the vehicle camera's line of sight from the vehicle (bug 12).
    void CheckVehicleCameraWall(const sa::Vector3& Target, const sa::Vector3& Source, bool bLooking,
        const sa::FollowCameraState* Camera, const sa::Vector3& RawSource);
    bool bCameraWallCheck{};
    int32 CameraWallFrames{}, CameraWallBlocked{}, CameraWallLookFrames{}, CameraWallLookBlocked{};
    int32 CameraWallLookAtBlocked{};
    float CameraWallDeepest{};
    FString CameraWallDeepestInfo;
    // The player as CPad::GetWeapon / WeaponJustDown / GetDisplayVitalStats see it: a
    // TASK_SIMPLE_USE_GUN lets left shoulder 1 (Tab) fire and hides the vital stats.
    sa::PadInput::WeaponPed PlayerWeaponPed() const;
    bool bVitalStatsShown{};               // the vital stats window was up on the last step
    // CPlayerInfo::Process: the car the enter button takes on foot (FindClosestCarSectorList
    // with EvaluateCarPosition) among those the host lets the player drive; null for none.
    class ASaVehicle* ChoosePlayerVehicle();
    bool bEnterButtonHeld{};               // CPad 0's enter button at the last step
    // CPad 0 as CCarEnterExit::IsPlayerToQuitCarEnter reads it while CJ enters a car: the
    // player's own stick and buttons.
    sa::PadInput CarEnterPad;
    bool bCarQuitFireWarned{};             // CVehicle::m_pFire is not read by the quit check
    bool bLeaveBySpeedWarned{};            // the exit by speed is ported for automobiles and bikes only
    bool bLineUpAnimWarned{};              // a car anim the line-up is not ported for (logged once)
    bool bDrivingAnimsWarned{};            // CVehicle::ProcessDrivingAnims of a car is not ported (logged once)
    bool bDoorRouteWarned{};               // CTaskComplexFollowPointRoute's own go-to tasks (logged once)
    bool bCrawlAnimWarned{};               // the crawl anim id differs from the exe's
    bool bJumpOutDoorWarned{};             // the jump-out's door damage status is not ported
    bool bCarDoorWalkLog{};                // -SaCarDoorWalkLog: CJ and the door each step of the walk
    uint64 ControlsUnportedLogged{};       // the pad queries without a ported consumer, logged once
    float PendingMouseX{}, PendingMouseY{}; // raw counts since the last step
    sa::MouseWheelNotches WheelNotches;     // the wheel's notches since the last step (bugs 227, 252)
    int32 StepWheelNotches{};               // the step's notches, up positive (PedWeaponSwitch)
    int32 ScriptedWheelTurnsDone{};         // -SaWheelNotchesAt= entries given
    float WheelNotchRemainder{};            // part of a notch not yet given to WheelPulses
    sa::MouseButtons StepWheel{};           // this step's wheel buttons, taken once in StepControls
    float StepMouseX{}, StepMouseY{};       // the counts this step takes
    // The drawn ped between the last two steps: local frames (GTA axes), position, rotation.
    struct FPedPose
    {
        TArray<FQuat> Rotations;
        TArray<FVector> Translations;
        FVector Position{FVector::ZeroVector};
        FQuat Rotation{FQuat::Identity};
        FTransform BikeChassis{FTransform::Identity};
        bool bBikeRider{};
        sa::BikeRiderAnimsState RiderAnims;
        // The follow camera's target of the step (CCam::Process 0x527332): the ped's position, or
        // CTaskSimpleClimb::GetCameraTargetPos while it climbs. A drawn frame between two steps
        // follows this target interpolated, as it draws the ped (bug 137).
        FVector CameraTarget{FVector::ZeroVector};
        bool bClimbing{};
        bool bValid{};
    };
    FPedPose PedPosePrevious, PedPoseCurrent;
    // The view the follow camera left (CCamera::Process after the blend) and the one before:
    // a drawn frame shows the current one; a trace replay, where the camera runs per step,
    // draws between the two.
    struct FCameraPose
    {
        FVector Source{FVector::ZeroVector}, Front{1.0, 0.0, 0.0}, Up{FVector::UpVector};
        float Fov{70.f};
        int32 Mode{-1};                      // 0 on foot, 1 in the car, 2 aiming
        float NearClip{};                    // metres; 0 keeps Unreal's near plane
        bool bValid{};
    };
    FCameraPose CameraPrevious, CameraCurrent;
    // The drawn camera in GTA axes, for the renderer, weather and interface.
    sa::Vector3 DrawnCameraPosition{}, DrawnCameraForward{0.f, 1.f, 0.f}, DrawnCameraUp{0.f, 0.f, 1.f};
    bool DrawnCameraSet{};
    float DrawnNearClip{};
    void PushCameraPose(const sa::FollowCameraOutputs& Out, const sa::Vector3& Target, int32 Mode);
    sa::Vector3 DrawnPedPosition{};
    float DrawnPedHeading{};
    // The drawn player's BONE_ROOT and BONE_SPINE1 in GTA world space (DrawPed), for the ped
    // shadow request of CPed::PreRenderAfterTest whether CJ is the clothes body or a ped model.
    sa::Vector3 DrawnPedRootBone{}, DrawnPedSpine1{};
    bool DrawnPedBonesSet{};
    // Moving objects between the last two steps (Unreal transforms).
    struct FObjectPose
    {
        FTransform Previous, Current;
    };
    TMap<std::int32_t, FObjectPose> ObjectPoses;
    bool GetObjectDrawn(std::int32_t Entity, FTransform& Out) const;
    void SetObjectDrawn(std::int32_t Entity, const FTransform& Transform);

    // Breakable world objects (SaBootstrapObjects.cpp, docs/notes/breakable-objects.ru.md): the
    // streamed world's CDummyObjects in CPopulation's dummies, and what CObject::ObjectDamage
    // asks of the host after the collision code ran it.
    void StreamedDummy(int32 Entity, int32 CollisionEntity, bool bAdded);
    sa::ObjectDamager ObjectDamagerFor(std::int32_t Id) const;
    std::uint16_t ImyShashWallModel() const;
    // The collision sounds (SaBootstrapCollisionAudio.cpp): the physics' ReportCollision calls
    // of each step, passed to the audio at the 30 FPS frame tick.
    void StepCollisionAudio();
    int16 ModelIndexByName(const TCHAR* Name) const;
    TArray<TArray<sa::AudioCollisionReport>> CollisionAudioSteps;
    bool bCollisionModelsSet{};
    void HandleObjectDamage();
    void ManageDummyPopulation();               // CPopulation::ManagePopulation's objects and dummies
    TMap<std::int32_t, int32> StreamObjectEntity;  // collision entity -> streamed entity
    TMap<std::int32_t, bool> StreamObjectVisible;  // collision entity -> the placement's visibility
    TSet<FString> ObjectDamageGapsLogged;          // the unported effects, logged once each
    TSet<std::int32_t> HiddenObjects;              // smashed by ObjectDamage (drawn nowhere)

    // The pieces of broken objects (SaBootstrapBreakObjects.cpp, docs/notes/break-objects.ru.md):
    // BreakManager_c fed with the model's breakable geometry, stepped with the simulation and
    // drawn between its last two steps.
    struct FBreakHost;
    TSharedPtr<FBreakHost> BreakHost;
    void BreakObject(std::int32_t Entity, const sa::ObjectDamageResult& Result);  // BreakManager_c::Add
    void StepBreakObjects();               // BreakManager_c::Update
    void DrawBreakObjects(float Alpha);    // BreakObject_c::Render
    FString BreakContentRoot;              // the glbs of the models (objects/<ide>/<name>.glb)
    bool bLogBreakObjects{};               // -SaLogBreakObjects: every piece's pose each step

    // Explosions and fires (SaBootstrapExplosions.cpp, docs/notes/explosions-fire.ru.md): the
    // core's CExplosion and CFireManager with the vehicles and peds as their world.
    struct FExplosionHost;
    TSharedPtr<FExplosionHost> ExplosionHost;
    void StepExplosions();                 // CExplosion::Update, CFireManager::Update, the burning peds
    // gFireManager and its world for the scripts' fires (SaBootstrapOddJobs.cpp), and the fire
    // world's id of a vehicle actor (-1 for none).
    sa::FireManager* GameFireManager(sa::FireWorld*& World);
    int32 FireEntityOfVehicle(const ASaVehicle* Car) const;
    void DrawExplosions(float Alpha);      // the substitute picture of the blast and the flames
    void ApplyCameraShake();               // CCamera::Process: the shake on the drawn camera
    // Ped shadows (SaBootstrapPedShadows.cpp, docs/notes/ped-shadows.ru.md): the core's
    // CPed::PreRenderAfterTest request, CShadows::StoreShadowForPedObject and
    // CRealTimeShadowManager, drawn as projected boxes.
    struct FPedShadowHost;
    TSharedPtr<FPedShadowHost> PedShadowHost;
    void StepPedShadows();                 // CRealTimeShadowManager::Update's fade, once a step
    void DrawPedShadows();                 // the requests and the stored shadows of the drawn frame
    struct FStencilShadowHost;
    TSharedPtr<FStencilShadowHost> StencilShadowHost;
    void StepStencilShadows();             // CStencilShadows::Process: the pool and the objects' volumes, once a step
    void DrawStencilShadows();             // the cars' volumes at their drawn matrix, handed to the renderer
    // "Overlapping shadows: Single" (bug 248, ADR 0168): the screen mask of this frame's stencil
    // shadow (1 inside a volume) and the factor it darkens by, for the ped shadow materials; null
    // and 1 with the executable's stacking (-SaShadowsStack) or without stencil shadows.
    UTexture* StencilShadowStackMask(float& OutShade) const;
    // The alpha this frame's stencil shadows darken with ((strength * 50) >> 8), 0 when none are
    // drawn: "Shadow darkness: Even" scales the real-time ped shadow to it (bug 322, ADR 0179).
    uint8 StencilShadowAlpha() const;
    void DrawSunLight();                   // the Modern sun's light and lit materials (SaBootstrapSunLight.cpp)
    void DrawReflections();                // ray-traced reflections, ADR 0184 (SaBootstrapReflections.cpp)
    void StepLocalLights();                // ray-traced local light shadows, ADR 0197: the step's lights
                                           // (before RelightWithPointLights: ADR 0199 takes them out of
                                           // the entities' per-vertex list, EntityPointLights)
    void DrawLocalLights(float Alpha);     // ... drawn between the steps (SaBootstrapLocalShadows.cpp)
    void DrawGlobalIllumination();         // ray-traced GI and AO, ADR 0196 (SaBootstrapGlobalIllumination.cpp)
    // Coronas (SaBootstrapCoronas.cpp, docs/notes/lights.ru.md): the sun, the 2dfx lights of
    // the drawn buildings and objects and the vehicle lights as the core's CCoronas, drawn as
    // camera-facing sprites; the headlight beams.
    struct FCoronaHost;
    TSharedPtr<FCoronaHost> CoronaHost;
    void StepCoronas();                    // DoSunAndMoon, CCoronas::Update, then the step's registrations
    void StopCoronaIndex();                // at EndPlay: stops the 2dfx light index task and waits for it
    // Peds at attractors (SaBootstrapPedAttractors.cpp, docs/notes/ped-attractors.ru.md, bug 290):
    // the models' 2dfx ped attractors and CWorld::FindObjectsInRange for
    // CPopulation::GeneratePedsAtAttractors; -SaPopulationSpread measures the peds' spread.
    struct FPedAttractorHost;
    TSharedPtr<FPedAttractorHost> PedAttractorHost;
    void SetupPedAttractorWorld(sa::PopulationWorld& World); // the population's attractor callbacks
    void AfterPedAttractorPopulation(const sa::Vector3& Centre, double GameSeconds, int32 MadeAtAttractors);
    void LogPedAttractorStats() const;     // with the run's closing statistics
    void StopPedAttractorIndex();          // at EndPlay: stops the attractor index task and waits for it
    // The use of seat, step and shelter attractors (SaBootstrapPedAttractorUse.cpp,
    // docs/notes/ped-attractor-use.ru.md): true while the ped's CTaskComplexUseAttractor holds it
    // (no wander); bInterrupted (a response task, death, the player's group) aborts it.
    bool StepAmbientPedAttractorUse(sa::PopulationPed& Ped, bool bInterrupted);
    struct FPedAttractorUseStats
    {
        int32 Seated{}, Sheltered{}, Finished{}, Aborted{}, NoClips{}, NoClump{};
        int32 MaxSittingAtOnce{}, MaxShelteredAtOnce{}, Sitting{}, Sheltering{};
        // The "attractors" block's references the sitting sequences hold (CAnimManager::
        // AddAnimBlockRef/RemoveAnimBlockRef, ADR 0221); shared with each lease's release.
        struct FBlockRefs
        {
            int32 Held{}, Leases{}, MaxHeld{};
        };
        std::shared_ptr<FBlockRefs> AttractorsBlock{std::make_shared<FBlockRefs>()};
    } PedAttractorUseStats;
    // CPointLights (SaBootstrapPointLights.cpp, docs/notes/point-lights.ru.md): the step's list of
    // point lights (Game::Idle empties it at the step's start; fires, explosions, lamps and vehicle
    // lights add to it) and the extra directional lights it gives each lit ped and vehicle.
    sa::pointlights::PointLights PointLightList;
    sa::pointlights::D3dLightIndices PointLightD3dIndices; // RenderWare's Direct3D light indices
    TArray<TWeakObjectPtr<ASaVehicle>> PointLitVehicles;     // the vehicles LightVehicle lit this step
    bool bPointLightsConsumed{};                             // the step's list is complete (after StepCoronas)
    // ADR 0199: the step's list without the lights drawn as Unreal lights (localshadows), which
    // the per-vertex lighting reads while bEntityPointLightsFiltered (set by StepLocalLights).
    sa::pointlights::PointLights EntityPointLightList;
    bool bEntityPointLightsFiltered{};
    const sa::pointlights::PointLights& EntityPointLights() const
    {
        return bEntityPointLightsFiltered ? EntityPointLightList : PointLightList;
    }
    void BeginPointLights();                                 // Game::Idle: NumLights = 0
    void AddPointLight(std::uint8_t Type, const sa::Vector3& Position, const sa::Vector3& Direction, float Range,
        float Red, float Green, float Blue, std::uint8_t FogType, bool bGenerateExtraShadows, std::int32_t Affected);
    // CPointLights::GenerateLightsAffectingObject for an entity at Position: the anti-light
    // multiplier, the extra directional lights in Out (and the Direct3D index bookkeeping).
    float PointLightsAffecting(const sa::Vector3& Position, std::int32_t Entity, float* DynamicLighting,
        sa::EntityLights& Out);
    void RelightWithPointLights();                           // after StepCoronas: the complete list
    void LightPedComponentsWithPointLights();                // the other peds (M_GtaPed's primitive data)
    void DrawCoronas(float Alpha);         // CCoronas::Render and CVehicle::DoHeadLightBeam of the drawn frame
    float CoronasLightsMult() const;       // CCoronas::LightsMult (1 without the host)
    sa::coronas::Coronas* CoronaState();   // the core's CCoronas, null without the host
    // The visible weather and the plants (SaBootstrapWeatherFx.cpp, docs/notes/weather-fx.ru.md,
    // plants.ru.md): CWeather::AddRain at the end of CWeather::Update, then per step the rain
    // streaks, the rain grain, the heat haze, the moving fog and CPlantMgr; drawn every frame.
    void StepWeatherRain(const sa::WeatherInputs& Conditions);
    void StepWeatherFx();
    void DrawWeatherFx(float Alpha);
    void ReleaseWeatherFx();               // at EndPlay: the state refers to this world's collision
    void WaitForWorkerReads();             // at EndPlay: the model reads still on the thread pool (bug 206)
    // The sky beyond the gradient and the birds (SaBootstrapSky.cpp, docs/notes/sky.ru.md): CClouds
    // and CBirds per step after the weather effects, drawn every frame; CBirds::HandleGunShot.
    void StepSky();
    void DrawSky(float Alpha);
    void SkyGunShot(const sa::Vector3& Start, const sa::Vector3& End);
    void TakeVehicleWorldEvents(ASaVehicle* Car);
    // CVehicle::InflictDamage of the player's shot (the petrol cap blows the car up).
    // NpcDamager: a script ped's shot (bug 257) instead of the player's.
    void ShootVehicle(ASaVehicle* Car, int32 Weapon, float Amount, const sa::Vector3& Point,
                      const sa::VehicleDamager* NpcDamager = nullptr);
};
