// Interiors on the host: CEntryExitManager::Update (sa::EntryExitManager) each 30 Hz step with
// the transition's walk, fixed camera, pad lock, fades, area switch and teleport, and
// SWITCH_ENTRY_EXIT. docs/notes/interiors.ru.md.
#include "SaBootstrapGameMode.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include "AnimManagerMoveAnims.h"
#include "SaCutscene.h"
#include "SaMissionSystems.h"
#include "SaPlayerDeath.h"
#include "SaScriptWorld.h"
#include "ScriptWorldShops.h"
#include "SaVehicle.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaInteriors, Log, All);

namespace
{
enum : uint32
{
    kLoggedZoneName = 1 << 1,
    kLoggedDoor = 1 << 2,
    kLoggedAmbient = 1 << 3,
    kLoggedShop = 1 << 4,
    kLoggedGang = 1 << 5,
    kLoggedVisibleObjects = 1 << 6,
};
// The entry/exit cones' marker ids: 0xE0000000 | pool index (the pool has 400 entries).
constexpr uint32 kEnexConeIdBase = 0xE0000000u;
}

bool ASaBootstrapGameMode::UpdateEntryExits(const sa::Vector3& Player, const sa::Vector3& Camera, const sa::Vector3& CameraForward)
{
    if (!Streamed)
    {
        return false;
    }
    const auto LogOnce = [this](uint32 Bit, const TCHAR* What)
    {
        if (!(EnexLoggedOnce & Bit))
        {
            EnexLoggedOnce |= Bit;
            UE_LOG(LogSaInteriors, Display, TEXT("Interiors: not ported: %s (docs/notes/interiors.ru.md)."), What);
        }
    };
    sa::EntryExitManager& Manager = Streamed->EntryExits;
    const uint32 Now = Timer.State().timeInMilliseconds;
    sa::EntryExitInputs In;
    In.player = Player;
    In.currArea = CurrArea;
    In.clockHours = Clock.State().hours;
    In.timeMs = Now;
    In.inVehicle = Vehicle && PlayerInVehicle;
    if (In.inVehicle)
    {
        // CVehicle::m_nVehicleType (+0x590): the automobile family (helis, planes, quads too) is 0,
        // bikes and BMXs 9; the model's handling flag 8 (IS_BIG) keeps big ones out.
        const FSaVehicleModel& Model = Vehicle->Model();
        In.vehicleType = Model.IsBike ? sa::kEnexVehicleBike : Model.Boat ? 5 : Model.Train ? 6 : sa::kEnexVehicleAutomobile;
        In.vehicleIsBig = Vehicle->Handling().HasModelFlag(0x8);
    }
    // bDontShowMarkers: the cutscene, CPad::DisablePlayerControls (SET_PLAYER_CONTROL off and the
    // transition's own bit), no co-op game, no replay; ms_bDisabled is not ported (no command sets it here).
    In.controlsDisabled = (CutscenePlayer && CutscenePlayer->IsProcessing()) || (ScriptWorld && !ScriptWorld->PlayerControl()) ||
        bEnexControlsOff;
    // CPlayerPed::CanPlayerStartMission: no wanted level check here (CWanted is the mission systems'), the
    // ped must be alive and on foot or driving.
    In.canPlayerStartMission = PedActor != nullptr;
    In.fading = PlayerDeath().Fader.fading;
    In.gotoDoorTask = bEnexWalk && Manager.WalkActive(Now);
    In.cameraPosition = Camera;
    In.cameraForward = CameraForward;
    const sa::CameraFrustum Frustum = Streamed->LastInputs.camera;
    In.sphereVisible = [&Frustum](const sa::Vector3& Centre, float Radius) { return Frustum.IsSphereVisible(Centre, Radius); };

    const sa::EntryExitFrame Frame = Manager.Update(In);
    if (!Frame.cones.empty())
    {
        // 0x440F2E: C3dMarkers::PlaceMarkerCone(enex, centre + (0, 0, 1), 2.0, 255, 255, 0, 255,
        // 1024, 1.0, 5, 0) for each marker in front of the camera (bug 249: without them nothing
        // shows where a door's entry box is). The executable's id is the CEntryExit pointer; here
        // the pool index in a range the blips' ids (counter << 16 | index) do not reach.
        FSaMissionSystems& Systems = Missions();
        const sa::markers3d::MarkerWorld World = MarkerWorldNow();
        for (const sa::EntryExitFrame::Cone& Cone : Frame.cones)
        {
            sa::Vector3 At = Cone.position;
            sa::markers3d::PlaceMarkerCone(Systems.Markers, World, kEnexConeIdBase | static_cast<uint32>(Cone.index), At, 2.0f,
                255, 255, 0, 255, 1024, 1.0f, 5, false);
        }
    }
    if (Frame.started == -1 && Manager.Active() == -1 && Manager.ExitEnterState() == 0)
    {
        // Diagnostics (bug 249): the player in the box of an open marker without a transition
        // is logged once per marker with what CEntryExitManager::Update and TransitionStarted read.
        const std::vector<sa::EntryExit>& Pool = Manager.EntryExits();
        for (int32 Index = 0; Index < static_cast<int32>(Pool.size()); ++Index)
        {
            const sa::EntryExit& Enex = Pool[Index];
            if (Enex.deleted || !Enex.enableAccess || !Manager.IsInArea(Index, Player) || EnexRefusalsLogged.Contains(Index))
            {
                continue;
            }
            EnexRefusalsLogged.Add(Index);
            UE_LOG(LogSaInteriors, Display,
                TEXT("Interiors: the player is in entry/exit %hs (%d) but no transition starts: controls off %d (cutscene %d, "
                     "script %d, transition %d), state %d, hour %u in %u..%u, can start a mission %d, in a vehicle %d, flags 0x%04X."),
                Enex.name.c_str(), Index, In.controlsDisabled ? 1 : 0, CutscenePlayer && CutscenePlayer->IsProcessing() ? 1 : 0,
                ScriptWorld && !ScriptWorld->PlayerControl() ? 1 : 0, bEnexControlsOff ? 1 : 0, Manager.ExitEnterState(),
                static_cast<unsigned>(In.clockHours), static_cast<unsigned>(Enex.timeOn), static_cast<unsigned>(Enex.timeOff),
                In.canPlayerStartMission ? 1 : 0, In.inVehicle ? 1 : 0, static_cast<unsigned>(Enex.flags));
        }
    }
    if (Frame.started != -1)
    {
        const sa::EntryExit& Enex = Manager.EntryExits()[Frame.started];
        UE_LOG(LogSaInteriors, Display, TEXT("Interiors: entry/exit %hs started (spawn %hs, %s)."), Enex.name.c_str(),
            Manager.EntryExits()[Manager.SpawnPoint()].name.c_str(),
            Manager.Warping() ? TEXT("warp") : Frame.walkTarget ? TEXT("walk") : TEXT("vehicle or paired"));
        // CEntryExitManager::FindNearestDoor is always null here: the port has no door objects.
        LogOnce(kLoggedDoor, TEXT("FindNearestDoor and the walk through a door object"));
    }
    if (Frame.controlsDisabled)
    {
        bEnexControlsOff = true;
    }
    if (Frame.walkTarget)
    {
        // CTaskComplexGotoDoorAndOpen without a door: CTaskSimpleGoToPoint(PEDMOVE_WALK, target, 0.5).
        EnexWalk = sa::GoToPointTask::Make(sa::PedMoveState::Walk, *Frame.walkTarget, 0.5f, false, false);
        bEnexWalk = true;
    }
    if (Frame.fixedCameraPosition)
    {
        EnexCameraPosition = *Frame.fixedCameraPosition;
        EnexCameraLookAt = Frame.fixedCameraLookAt;
        bEnexCamera = true;
    }
    if (Frame.newArea)
    {
        // SetAreaCodeForVisibleObjects (on foot) keeps what is in view drawing in the new area; the
        // host's streamed buildings carry no area code to change.
        if (*Frame.newArea != CurrArea && !Frame.teleport)
        {
            LogOnce(kLoggedVisibleObjects, TEXT("SetAreaCodeForVisibleObjects (the old area's objects vanish at the switch)"));
        }
        CurrArea = *Frame.newArea;
    }
    if (Frame.fadeToBlackSeconds)
    {
        // CCamera::SetFadeColour(0, 0, 0); Fade(seconds, FADE_IN).
        PlayerDeath().Fader.Start(*Frame.fadeToBlackSeconds, true);
    }
    if (!Frame.zoneNameKey.empty())
    {
        LogOnce(kLoggedZoneName, TEXT("CHud::SetZoneName of an interior"));
    }
    if (!Frame.teleport)
    {
        return false;
    }
    bEnexControlsOff = false;
    bEnexWalk = false;
    bEnexCamera = false;
    ApplyEntryExit(*Frame.teleport);
    return true;
}

void ASaBootstrapGameMode::ApplyEntryExit(const sa::EntryExitTeleport& Teleport)
{
    // CEntryExit::TransitionFinished (0x4404A0) from LAB_004406AD: the area, m_pEnex, the camera
    // jump, CStreaming::LoadScene at the spawn point, the extra colour, the player's position and
    // heading, the fade back to the picture.
    sa::EntryExitManager& Manager = Streamed->EntryExits;
    const sa::EntryExit& From = Manager.EntryExits()[Teleport.from];
    // ped->m_pEnex (GET_NAME_OF_ENTRY_EXIT_CHAR_USED): the marker entered, null back outside.
    NoteEntryExitUsed(Teleport.enexUsed ? From.name : std::string());
    CurrArea = Teleport.area;
    // 0x44070A: CClothes::RebuildPlayerIfNeeded(player), before the food-date branch (0x440712).
    RebuildCjBodyIfNeeded(TEXT("entry/exit"));
    if (Teleport.foodDate)
    {
        UE_LOG(LogSaInteriors, Display, TEXT("Interiors: entry/exit %hs (food date): no teleport."), From.name.c_str());
        return;
    }
    // CEntryExit::TransitionFinished 0x4409E5: the shop of a reward interior (GET_LOADED_SHOP, which
    // INTMAN passes to the shop scripts such as ammu.scm).
    if (sa::scm::ScriptShops* ShopWorld = ScriptShops(); ShopWorld && (Teleport.removeLoadedShop || Teleport.loadShop))
    {
        if (Teleport.removeLoadedShop)
        {
            ShopWorld->shopping.RemoveLoadedShop();
        }
        else
        {
            ShopWorld->shopping.LoadShop(From.name);
            UE_LOG(LogSaInteriors, Display, TEXT("Interiors: CShopping::LoadShop %hs."), From.name.c_str());
        }
    }
    if (Teleport.warpGang)
    {
        UE_LOG(LogSaInteriors, Display, TEXT("Interiors: not ported: WarpGangWithPlayer (%hs)."), From.name.c_str());
    }
    Streamer->Streaming().AddIplsNeededAtPosn(Teleport.position);
    if (Teleport.inVehicle && Vehicle)
    {
        // The vehicle: z - 1 + GetDistanceFromCentreOfMassToBaseOfModel, CMatrix::SetRotateZOnly(angle).
        sa::VehiclePhysicsState& State = Vehicle->Physics();
        State.matrix.position = {Teleport.position.x, Teleport.position.y,
            Teleport.position.z - 1.0f - State.collision.boxMin.z};
        sa::SetRotateZOnly(State.matrix, Teleport.headingRadians);
        State.moveSpeed = {};
        State.turnSpeed = {};
        Vehicle->UpdateVisual();
    }
    else if (PedActor)
    {
        // FindValidTeleportPoint (0x43EAF0) is not ported: the exit point as it is. CEntity::Teleport,
        // then m_fCurrentRotation = m_fAimingRotation = angle and the matrix.
        PedPhysics.matrix.position = Teleport.position;
        PedPhysics.moveSpeed = {};
        PedPhysics.turnSpeed = {};
        ScriptSetPedHeading(Teleport.headingRadians);
        PedPosePrevious.bValid = false;
        PedPoseCurrent.bValid = false;
    }
    // TheCamera's position to the spawn point and RestoreWithJumpCut (0x440775).
    CameraRestoreWithJumpCut(TEXT("entry/exit"));
    if (APlayerController* PlayerController = GetWorld()->GetFirstPlayerController(); PlayerController && PlayerController->GetPawn())
    {
        const FVector Location((Teleport.position.x - GtaOrigin.x) * 100.0, -(Teleport.position.y - GtaOrigin.y) * 100.0,
            (Teleport.position.z - GtaOrigin.z) * 100.0);
        PlayerController->GetPawn()->SetActorLocation(Location + FVector(0, 0, 150.0));
    }
    sa::StreamingUpdateInputs Scene;
    Scene.camera = Teleport.position;
    Scene.player = Teleport.position;
    Scene.currArea = CurrArea;
    Scene.playerArea = CurrArea;
    Scene.clockHours = Clock.State().hours;
    Scene.farClipPlane = TimeCycle.Current().farClip;
    Scene.lodDistMultiplier = sa::LodDistanceMultiplier(70.f, LodDistScale) * StreamDrawBoost();
    Streamer->LoadScene(Scene);
    // ms_spawnPoint->m_nSkyColor: StartExtraColour(sky - 1, false), else StopExtraColour.
    if (Teleport.skyColour != 0)
    {
        TimeCycle.StartExtraColour(Teleport.skyColour - 1, false);
    }
    else
    {
        TimeCycle.StopExtraColour(false);
    }
    // TheCamera.Fade(1.0, FADE_OUT): back to the picture.
    PlayerDeath().Fader.Start(Teleport.fadeInSeconds, false);
    if (!(EnexLoggedOnce & kLoggedAmbient))
    {
        EnexLoggedOnce |= kLoggedAmbient;
        UE_LOG(LogSaInteriors, Display, TEXT("Interiors: not ported: CPopulation::RemoveAllRandomPeds, Request/GenerateAmbientPeds, "
            "InteriorManager_c, CAudioZones::Update, CGarages and CRubbish at the teleport (docs/notes/interiors.ru.md)."));
    }
    UE_LOG(LogSaInteriors, Display, TEXT("Interiors: entry/exit %hs: area %d at %.2f,%.2f,%.2f heading %.1f (sky %d)."),
        From.name.c_str(), static_cast<int32>(CurrArea), Teleport.position.x, Teleport.position.y, Teleport.position.z,
        Teleport.headingDegrees, static_cast<int32>(Teleport.skyColour));
}

bool ASaBootstrapGameMode::PedGoToEntryExit(const sa::PlayerControlInputs& In, sa::PlayerControlOutputs& Out)
{
    if (!bEnexWalk || !Streamed)
    {
        return false;
    }
    if (!Streamed->EntryExits.WalkActive(Timer.State().timeInMilliseconds))
    {
        // CTaskComplexGotoDoorAndOpen::ControlSubTask: aborted after 1000 ms.
        bEnexWalk = false;
        Streamed->EntryExits.WalkFinished();
        return false;
    }
    // CTaskSimpleGoToPoint::ProcessPed for the player, as for the walk to a car door.
    sa::GoToPointPed Ped;
    Ped.position = PedPhysics.matrix.position;
    Ped.moveSpeedX = PedPhysics.moveSpeed.x;
    Ped.moveSpeedY = PedPhysics.moveSpeed.y;
    sa::AnimManagerMoveAnims MoveAnims(PedAnims, PedClump, PedPlayer, In.statsHeadingChangeRate);
    if (sa::ProcessPlayerGoToPoint(PedPlayer, EnexWalk, Ped, PedPad, In, MoveAnims, Out))
    {
        // CreateNextSubTask after the CTaskSimpleGoToPoint (900): the task ends.
        bEnexWalk = false;
        Streamed->EntryExits.WalkFinished();
    }
    return true;
}

bool ASaBootstrapGameMode::EntryExitCameraView(FVector& Location, FRotator& Rotation, float& Fov) const
{
    if (!bEnexCamera)
    {
        return false;
    }
    Location = FVector((EnexCameraPosition.x - GtaOrigin.x) * 100.0, -(EnexCameraPosition.y - GtaOrigin.y) * 100.0,
        (EnexCameraPosition.z - GtaOrigin.z) * 100.0);
    const FVector Target((EnexCameraLookAt.x - GtaOrigin.x) * 100.0, -(EnexCameraLookAt.y - GtaOrigin.y) * 100.0,
        (EnexCameraLookAt.z - GtaOrigin.z) * 100.0);
    const FVector Direction = Target - Location;
    Rotation = Direction.IsNearlyZero() ? FRotator::ZeroRotator : Direction.Rotation();
    Fov = 70.f;
    return true;
}

void ASaBootstrapGameMode::ScriptSwitchEntryExit(const std::string& Name, bool Enable)
{
    if (!Streamed)
    {
        return;
    }
    Streamed->EntryExits.SwitchEntryExit(Name, Enable);
    UE_LOG(LogSaInteriors, Display, TEXT("Scripts: SWITCH_ENTRY_EXIT %hs %d."), Name.c_str(), Enable ? 1 : 0);
}
