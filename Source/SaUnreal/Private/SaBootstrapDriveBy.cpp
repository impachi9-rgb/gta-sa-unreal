// The driver's drive-by: CVehicle::DoDriveByShootings (0x741FD0) in the player's vehicle step,
// CWeapon::FireFromCar (0x73FA20) and the line of FireInstantHitFromCar (0x73EC40) with
// DoDriveByAutoAiming (0x73D720). The core is DriveBy.h; FireInstantHitFromCar2 is
// FireDriveByLine (SaBootstrapWeapons.cpp). CTaskSimpleGangDriveBy (GangDriveBy.h) runs for the
// player driver with the Driveby cheat and TASK_DRIVE_BY. docs/notes/drive-by.ru.md.
#include "SaBootstrapGameMode.h"

#include "SaVehicle.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

#include "AnimManagerMoveAnims.h"
#include "Cheat.h"
#include "DriveBy.h"
#include "GangDriveBy.h"
#include "UseGun.h"
#include "VehiclePad.h"

#include <cmath>
#include <vector>

DEFINE_LOG_CATEGORY_STATIC(LogSaDriveBy, Log, All);

namespace
{
constexpr int32 kBoneRightHand = 24; // BONE_R_HAND (ped node 6, m_apBones[PED_NODE_RIGHT_HAND])
constexpr int32 kPedStateDie = 54, kPedStateDead = 55;

// The calls DoDriveByShootings makes, bound to the game mode.
class FDriveByHooks final : public sa::DriveByShootingHooks
{
public:
    TFunction<void(sa::Weapon&)> Update;
    TFunction<void(sa::Weapon&, bool, bool)> Fire;
    TFunction<void()> Flash;
    void UpdateWeapon(sa::Weapon& Weapon) override { Update(Weapon); }
    void FireFromCar(sa::Weapon& Weapon, bool bLeft, bool bRight) override { Fire(Weapon, bLeft, bRight); }
    void GunFlash(std::int32_t) override { Flash(); }
};

// FireInstantHitFromCar's rand() calls: the game's generator.
class FDriveByRand final : public sa::ShotWorld
{
public:
    explicit FDriveByRand(sa::CrtRandom& InRandom) : Random(InRandom) {}
    bool ProcessLineOfSight(const sa::Vector3&, const sa::Vector3&, sa::ColPoint&, sa::ShotEntity&, std::int32_t, bool,
        bool) override { return false; }
    std::int32_t Rand() override { return Random.Next(); }

private:
    sa::CrtRandom& Random;
};
}

void ASaBootstrapGameMode::StepDriverDriveBy(const sa::VehicleFrameInput& In)
{
    // CPed::DoGunFlash's flash fades in CPed::Render (ResetGunFlashAlpha, 0x5E7877) whatever the
    // ped does. On foot the port's two-step flash counts down in UpdatePedWeapons, which does not
    // run in a vehicle: here, before this step's shot (bug 201: the flash stayed on).
    if (PlayerInVehicle && PedGunflashSteps > 0)
    {
        --PedGunflashSteps;
    }
    // CTaskSimpleCarDrive::ProcessPed runs the ped's tasks before the vehicle's ProcessAI: the
    // gang drive-by clears m_bCanDoDriveBy while it is active; out of the seat it aborts.
    StepPlayerGangDriveBy(In);
    if (!WeaponsLoaded || !PlayerInVehicle || !Vehicle || !VehicleSession || !PedActor
        || VehicleSession->CarTask != ESaCarTask::Driving)
    {
        return;
    }
    FSaVehicleSession& Session = *VehicleSession;
    const sa::VehiclePhysicsState& Car = Vehicle->Physics();
    const bool bBike = Vehicle->Model().IsBike;
    if (bBike && !Session.RiderLoaded)
    {
        return; // the ride group is not loaded yet: GetRideAnimData has no group to blend from
    }
    sa::DriveByShootingInputs Db;
    Db.playerDriver = true;
    Db.canDoDriveBy = bPlayerCanDoDriveBy;
    Db.carGunFired = Session.Pad.GetCarGunFired();
    Db.bmx = Car.kind == sa::VehicleKind::Bmx;
    Db.rideAnimData = bBike;
    Db.rideAnimGroup = Car.bike.animGroup;
    Db.lowVehicle = (Car.handling.modelFlags & 4) != 0; // bLowVehicle (+0x429 bit 3) from handling.cfg
    Db.cameraMode = ActiveCameraMode;
    Db.obbeCinematicCarCam = Session.Camera.State().carZoom == 5 && CameraZoomConditionsNow().lookingAtPlayer;
    Db.padLookLeft = sa::GetLookLeft(Session.Pad);
    Db.padLookRight = sa::GetLookRight(Session.Pad);
    Db.camLookingLeft = Session.Camera.State().lookingLeft;
    Db.camLookingRight = Session.Camera.State().lookingRight;
    Db.timeInMilliseconds = In.timeInMilliseconds;
    const sa::WeaponClock ShotClock{In.timeInMilliseconds, Timer.State().previousTimeInMilliseconds};
    const float TimeStep = In.timeStep;
    FDriveByHooks Hooks;
    Hooks.Update = [this, ShotClock](sa::Weapon& Weapon)
    {
        // CWeapon::Update(weapon, nullptr): no owner, so no reload sounds or anims.
        sa::WeaponEvents Events;
        Weapon.Update(WeaponTable, sa::WeaponOwner{}, ShotClock, Events);
    };
    Hooks.Fire = [this, TimeStep](sa::Weapon& Weapon, bool bLeft, bool bRight) { FireDriverFromCar(Weapon, bLeft, bRight, TimeStep); };
    Hooks.Flash = [this] { PedGunflashSteps = 2; }; // CPed::DoGunFlash: the fade is not ported (as on foot)
    sa::DriveByShootingResult Result;
    {
        sa::AnimManagerMoveAnims Anims(PedAnims, PedClump, PedPlayer, PedControlInputs().statsHeadingChangeRate);
        Result = sa::DoDriveByShootings(Db, PedWeaponSlots.Active(), WeaponTable, Anims, Hooks);
    }
    if (Result.fired)
    {
        const sa::Weapon& W = PedWeaponSlots.Active();
        UE_LOG(LogSaDriveBy, Display, TEXT("Drive-by: %hs fired %s, clip %u, ammo %u."), sa::WeaponInfoTable::WeaponName(W.type),
            Result.left ? TEXT("left") : Result.right ? TEXT("right") : TEXT("forward"), W.ammoInClip, W.totalAmmo);
    }
}

void ASaBootstrapGameMode::FireDriverFromCar(sa::Weapon& Weapon, bool bLeft, bool bRight, float TimeStep)
{
    sa::FireFromCarInputs In;
    In.driver = true;
    In.infiniteAmmoCheat = CheatActive(sa::cheat::InfiniteAmmo);
    In.vehicleStatusNotPlayer = false; // the player's car is STATUS_PLAYER
    In.statsProgress = PlayerStats.GetPercentageProgress();
    In.timeInMilliseconds = Timer.State().timeInMilliseconds;
    sa::WeaponEvents Events;
    sa::FireFromCar(Weapon, WeaponTable, In, [&] { return FireDriverInstantHitFromCar(bLeft, bRight, TimeStep); }, Events);
    PedWeaponAudio(Events);
}

bool ASaBootstrapGameMode::FireDriverInstantHitFromCar(bool bLeft, bool bRight, float TimeStep)
{
    const sa::Weapon& Active = PedWeaponSlots.Active();
    const sa::WeaponInfo* Info = WeaponTable.Get(Active.type, 1);
    if (!Info)
    {
        return true;
    }
    const sa::VehiclePhysicsState& Car = Vehicle->Physics();
    sa::DriveByLineInputs In;
    In.bike = Car.kind == sa::VehicleKind::Bike;
    In.vehicle = Car.matrix;
    In.moveSpeed = Car.moveSpeed;
    In.timeStep = TimeStep;
    // The right hand's matrix: rows right, up, at, pos of the RwMatrix as in FirePedWeapon.
    const FTransform Hand = PedStepFrame(kBoneRightHand);
    const FVector Zero = PedLocalToWorld(FVector::ZeroVector);
    const auto Row = [&](const FVector& Axis)
    {
        const FVector V = PedLocalToWorld(Hand.TransformVectorNoScale(Axis)) - Zero;
        return sa::Vector3{static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z)};
    };
    const FVector P = PedLocalToWorld(Hand.GetTranslation());
    In.rightHand.right = Row(FVector::XAxisVector);
    In.rightHand.forward = Row(FVector::YAxisVector);
    In.rightHand.up = Row(FVector::ZAxisVector);
    In.rightHand.position = {static_cast<float>(P.X), static_cast<float>(P.Y), static_cast<float>(P.Z)};
    FDriveByRand Rand(Random);
    sa::DriveByLine Line = sa::DriveByShotLine(*Info, In, bLeft, bRight, Rand);
    // CWorld::FindObjectsInRange(start, |end - start|, 2D, 16, peds): the streamed peds on foot.
    // The exe walks the sectors; this walks the ped list, so only the order of equal scores differs.
    const float Radius = sa::DriveByAimRadius(Line.start, Line.end);
    std::vector<sa::DriveByAimCandidate> Candidates;
    if (Streamed)
    {
        for (const auto& Pair : Streamed->AmbientPeds)
        {
            const FStreamedState::FAmbientPed& Ambient = *Pair.Value;
            if (!Ambient.Physics || Candidates.size() >= 16)
            {
                continue;
            }
            const sa::PedPhysicsState& State = Ambient.Physics->State;
            const float Dx = State.matrix.position.x - Line.start.x, Dy = State.matrix.position.y - Line.start.y;
            if (Dx * Dx + Dy * Dy >= Radius * Radius)
            {
                continue;
            }
            sa::DriveByAimCandidate C;
            C.position = State.matrix.position;
            C.dyingOrDead = State.pedState == kPedStateDie || State.pedState == kPedStateDead;
            Candidates.push_back(C);
        }
    }
    const bool bAir = Vehicle->Model().Heli || Vehicle->Model().Plane;
    sa::DoDriveByAutoAiming(true, PedPhysics.matrix.position, Car.modelId, bAir, Car.matrix.position, Candidates,
        Line.start, Line.end);
    FireDriveByLine(Active.type, *Info, Line.start, Line.end);
    return true;
}

namespace
{
constexpr int32 kBoneSpine1 = 3;

// CTaskSimpleGangDriveBy's calls for the player, bound to the game mode and the clump's views.
class FGangDriveByHooks final : public sa::GangDriveByHooks
{
public:
    FGangDriveByHooks(sa::PedIk& InIk, sa::AnimManagerMoveAnims& InAnims, sa::CrtRandom& InRandom)
        : Ik(InIk), Anims(InAnims), Random(InRandom) {}

    TFunction<bool(int32)> BlockLoaded;
    TFunction<void(int32)> LoadBlock;
    TFunction<bool(const sa::Vector3&, const sa::Vector3&)> Los;
    TFunction<void()> CameraMode;
    TFunction<void(bool)> CanDoDriveBy;
    TFunction<void()> Update;
    TFunction<sa::Vector3(int32)> Bone;
    TFunction<sa::Vector3(const sa::Vector3&)> Hand;
    TFunction<void()> ResetCounter;
    TFunction<void(const sa::Vector3&, const sa::Vector3&)> Shoot;
    TFunction<void()> Flash;
    TFunction<void(float, float, bool, float)> Point;

    bool AnimBlockLoaded(std::int32_t Group) override { return BlockLoaded(Group); }
    void RequestAnimBlock(std::int32_t Group) override { LoadBlock(Group); }
    // The port keeps a loaded block; CAnimManager's reference counts are not ported.
    void AddAnimBlockRef(std::int32_t) override {}
    void RemoveAnimBlockRef(std::int32_t) override {}
    sa::AnimAssociationState* FindAssociation(std::int32_t AnimId) override { return Anims.GetAssociation(AnimId); }
    sa::AnimAssociationState* BlendAnimation(std::int32_t Group, std::int32_t AnimId, float Delta) override
    {
        return Anims.BlendAnimation(Group, AnimId, Delta);
    }
    void SetCurrentTime(sa::AnimAssociationState& A, float Time) override { Anims.SetCurrentTime(A, Time); }
    std::int32_t Rand() override { return Random.Next(); }
    bool LineOfSightClear(const sa::Vector3& From, const sa::Vector3& To) override { return Los(From, To); }
    void SetWindowOpenFlag(std::int32_t) override {} // the driver's seat opens no window
    void AddWeaponModel(std::int32_t) override {}    // NPCs only: the player has the model in hand
    void SetPlayerWeaponCameraMode() override { CameraMode(); }
    void SetFreeAiming() override {}                 // m_bFreeAiming: no ported code reads it
    void SetCanDoDriveBy(bool Value) override { CanDoDriveBy(Value); }
    void SetTestForShotInVehicle() override {}       // NPCs only
    void SetBikeFixLeftHand() override {}            // the cop bike group: NPC drivers only
    void UpdateWeapon() override { Update(); }
    void Say(std::int16_t Context) override { Said = Context; }
    void PedIkFlags(std::uint32_t Clear, std::uint32_t Set) override { Ik.flags = (Ik.flags & ~Clear) | Set; }
    void PointGunInDirection(float Heading, float Pitch, bool bFlag, float Blend) override
    {
        Point(Heading, Pitch, bFlag, Blend);
    }
    sa::Vector3 BonePosition(std::int32_t BoneId) override { return Bone(BoneId); }
    sa::Vector3 TargetBonePosition(std::int32_t) override { return {}; } // the player's tasks have no ped target
    sa::Vector3 RightHandPoint(const sa::Vector3& Offset) override { return Hand(Offset); }
    void ResetAttackButtonCounter() override { ResetCounter(); }
    void Fire(const sa::Vector3& Muzzle, const sa::Vector3& Origin, std::int32_t, const sa::Vector3*) override
    {
        Shoot(Muzzle, Origin);
    }
    void GunFlash(std::int32_t) override { Flash(); }

    std::int16_t Said{-1};

private:
    sa::PedIk& Ik;
    sa::AnimManagerMoveAnims& Anims;
    sa::CrtRandom& Random;
};

// CVehicle::m_nVehicleSubType of the player's vehicle.
std::int32_t SubTypeOf(const sa::VehiclePhysicsState& Car)
{
    switch (Car.kind)
    {
    case sa::VehicleKind::Bike: return 9;
    case sa::VehicleKind::Bmx: return 10;
    case sa::VehicleKind::Boat: return 5;
    case sa::VehicleKind::Heli: return 3;
    case sa::VehicleKind::Plane: return 4;
    default: return Car.subTypeOverride;
    }
}
}

void ASaBootstrapGameMode::StartPlayerGangDriveBy(const sa::GangDriveByTask& Task, const TCHAR* Why)
{
    PlayerGangDriveBy = Task;
    UE_LOG(LogSaDriveBy, Display, TEXT("Drive-by: CTaskSimpleGangDriveBy for the player (%s), style %d."), Why,
        static_cast<int32>(Task.style));
}

void ASaBootstrapGameMode::StepPlayerGangDriveBy(const sa::VehicleFrameInput& In)
{
    const bool bDriving = WeaponsLoaded && PlayerInVehicle && Vehicle && VehicleSession && PedActor
        && VehicleSession->CarTask == ESaCarTask::Driving;
    if (!PlayerGangDriveBy && bDriving && CheatActive(sa::cheat::Driveby))
    {
        // CTaskSimpleCarDrive::ProcessPed (0x6446B6): the Driveby cheat, a weapon in slot 4 with
        // ammo and CanPedLeanOut give the driver CTaskSimpleGangDriveBy(nullptr, nullptr, 100,
        // 100, AI_ALL_DIRN, LHS) through a CEventScriptCommand every step; the port starts one
        // when none runs (the event's handling is not ported).
        const sa::Weapon& Smg = PedWeaponSlots.slots[4];
        const sa::VehiclePhysicsState& Car = Vehicle->Physics();
        if (Smg.type != 0 && static_cast<std::int32_t>(Smg.totalAmmo) > 0
            && sa::CanPedLeanOut(Car.handling.animGroup, SubTypeOf(Car), true))
        {
            StartPlayerGangDriveBy(sa::MakeGangDriveBy(-1, nullptr, 100.f, 100, sa::DriveByStyle::AiAllDirn, false),
                TEXT("the Driveby cheat"));
        }
    }
    if (!PlayerGangDriveBy)
    {
        return;
    }
    sa::GangDriveByTask& Task = *PlayerGangDriveBy;
    sa::GangDriveByPed Ped;
    Ped.player = true;
    const sa::Weapon& Active = PedWeaponSlots.Active();
    Ped.weaponType = Active.type;
    Ped.weaponSkill = PedWeaponOwner(Active.type).skill;
    Ped.weaponState = Active.state;
    Ped.hasWeaponObject = true;
    Ped.inVehicle = bDriving;
    Ped.hasVehicle = Vehicle != nullptr && PlayerInVehicle;
    Ped.health = PedHealth();
    Ped.position = PedPhysics.matrix.position;
    Ped.timeInMilliseconds = In.timeInMilliseconds;
    Ped.timeStepMs = sa::GangDriveByStepMs(In.timeStep);
    if (Ped.hasVehicle)
    {
        const sa::VehiclePhysicsState& Car = Vehicle->Physics();
        Ped.canPedLeanOut = sa::CanPedLeanOut(Car.handling.animGroup, SubTypeOf(Car), true);
        Ped.vehicleSubType = SubTypeOf(Car);
        Ped.vehicleType = Car.kind == sa::VehicleKind::Bike || Car.kind == sa::VehicleKind::Bmx ? 9 : 0;
        Ped.bikeRideGroup = Car.bike.animGroup;
        Ped.bikeLeanAngle = Car.bike.leanAngle;
        Ped.seat = sa::gang_drive_by::Seat::Driver;
        Ped.vehicleMatrix = Car.matrix;
        Ped.vehicleMoveSpeed = Car.moveSpeed;
        Ped.boundMin = Car.collision.boxMin;
        Ped.boundMax = Car.collision.boxMax;
    }
    if (VehicleSession)
    {
        // Camera mode 55 (MODE_AIMWEAPON_FROMCAR: CCam::Process_AimWeapon in a car) is not
        // ported: the car camera keeps the view, and the task reads it as the active camera in
        // mode 55 once it has asked for that mode.
        const sa::FollowCameraState& Cam = VehicleSession->Camera.State();
        Ped.camera.activeMode = bGangDriveByCameraMode ? std::int16_t{0x37} : static_cast<std::int16_t>(ActiveCameraMode);
        Ped.camera.activeFront = Cam.front;
        Ped.camera.activeUp = Cam.up;
        Ped.camera.activeSource = Cam.source;
        Ped.camera.activeFov = Cam.fov;
        Ped.camera.cam0Mode = Ped.camera.activeMode;
        Ped.camera.cam0Front = Cam.front;
        Ped.camera.cam0Up = Cam.up;
        if (const APlayerController* Player = GetWorld()->GetFirstPlayerController())
        {
            int32 Width = 0, Height = 0;
            Player->GetViewportSize(Width, Height);
            if (Width > 0 && Height > 0)
            {
                Ped.camera.aspectRatio = static_cast<float>(Width) / static_cast<float>(Height);
            }
        }
        sa::PadInput::WeaponPed WeaponPed;
        WeaponPed.present = true;
        WeaponPed.gangDrivebyTask = true;
        Ped.padWeapon = VehicleSession->Pad.GetWeapon(WeaponPed) != 0;
    }
    if (!bGangDriveByWarned)
    {
        bGangDriveByWarned = true;
        UE_LOG(LogSaDriveBy, Warning, TEXT("Drive-by: camera mode 55 (CCam::Process_AimWeapon in a car) is not ported; "
            "the gang drive-by aims along the car camera. Passengers, AI and script peds other than the player are not run."));
    }
    const sa::ShotCamera ShotCam = Ped.camera;
    const sa::WeaponClock ShotClock{In.timeInMilliseconds, Timer.State().previousTimeInMilliseconds};
    bool bDone = false;
    {
        sa::AnimManagerMoveAnims Anims(PedAnims, PedClump, PedPlayer, PedControlInputs().statsHeadingChangeRate);
        FGangDriveByHooks Hooks(PedIkState, Anims, Random);
        Hooks.BlockLoaded = [this](int32 Group)
        {
            if (Group < 0 || Group >= int32(PedAnims.Definitions().size())) return false;
            const auto* Block = PedAnims.GetAnimationBlock(PedAnims.Definitions()[Group].blockName);
            return Block && Block->loaded;
        };
        // CStreaming::RequestModel of the IFP: the port reads the block at once; the task
        // blends from the next step, as after a streamed request.
        Hooks.LoadBlock = [this](int32 Group) { LoadVehicleEntryAnimations(Group); };
        Hooks.Los = [this](const sa::Vector3& From, const sa::Vector3& To)
        {
            // GetIsLineOfSightClear(from, to, buildings only, see-through checked).
            sa::CollisionWorld::Query Query;
            Query.buildings = true;
            Query.seeThroughCheck = true;
            return Collision.GetIsLineOfSightClear(From, To, Query);
        };
        Hooks.CameraMode = [this] { bGangDriveByCameraMode = true; };
        Hooks.CanDoDriveBy = [this](bool bValue) { bPlayerCanDoDriveBy = bValue; };
        Hooks.Update = [this, ShotClock]
        {
            sa::Weapon& W = PedWeaponSlots.Active();
            sa::WeaponEvents Events;
            W.Update(WeaponTable, PedWeaponOwner(W.type), ShotClock, Events);
            PedWeaponAudio(Events);
        };
        Hooks.Bone = [this](int32 BoneId)
        {
            const FVector P = PedLocalToWorld(PedStepFrame(BoneId).GetTranslation());
            return sa::Vector3{static_cast<float>(P.X), static_cast<float>(P.Y), static_cast<float>(P.Z)};
        };
        Hooks.Hand = [this](const sa::Vector3& Offset)
        {
            // The fire offset through the right hand's matrix (m_apBones[PED_NODE_RIGHT_HAND]).
            const FVector P = PedLocalToWorld(PedStepFrame(kBoneRightHand).TransformPosition(FVector(Offset.x, Offset.y, Offset.z)));
            return sa::Vector3{static_cast<float>(P.X), static_cast<float>(P.Y), static_cast<float>(P.Z)};
        };
        Hooks.ResetCounter = [this] { PedWeaponSlots.attackButtonCounter = 0.f; };
        Hooks.Shoot = [this, ShotCam](const sa::Vector3& Muzzle, const sa::Vector3& Origin)
        {
            FireGangDriveByShot(Muzzle, Origin, ShotCam);
        };
        Hooks.Flash = [this] { PedGunflashSteps = 2; }; // CPed::DoGunFlash: the fade is not ported
        Hooks.Point = [this](float Heading, float Pitch, bool bFlag, float Blend)
        {
            // CPedIK::PointGunInDirection: ped node 1 (BONE_SPINE1) turns, as on foot.
            int32 Torso = INDEX_NONE;
            for (int32 I = 0; I < static_cast<int32>(PedClump.frames.size()); ++I)
            {
                Torso = PedClump.frames[I].boneId == kBoneSpine1 ? I : Torso;
            }
            if (Torso == INDEX_NONE || PedClump.frames.size() < 3) return;
            const FVector At = PedLocalToWorld(PedStepFrame(PedClump.frames[2].boneId).TransformVectorNoScale(FVector::ZAxisVector))
                - PedLocalToWorld(FVector::ZeroVector);
            const sa::Vector3 Matrix2At{static_cast<float>(At.X), static_cast<float>(At.Y), static_cast<float>(At.Z)};
            sa::PointGunInDirection(PedIkState, PedClump.frames[Torso].rotation, PedPhysics.currentRotation, Matrix2At,
                Heading, Pitch, bFlag, Blend);
            PedPhysics.pedFlags[1] |= sa::gun_ped_flag::UpdateMatricesRequired;
        };
        bDone = sa::GangDriveByProcessPed(Task, Ped, WeaponTable, Hooks);
        if (bDone)
        {
            sa::GangDriveByDestroy(Task, Hooks);
        }
        if (Hooks.Said >= 0 && !bGangDriveBySpeechLogged)
        {
            bGangDriveBySpeechLogged = true;
            UE_LOG(LogSaDriveBy, Warning, TEXT("Drive-by: the gang drive-by's CPed::Say (contexts 30 / 31) is not ported."));
        }
    }
    if (bDone)
    {
        PlayerGangDriveBy.Reset();
        bGangDriveByCameraMode = false;
        UE_LOG(LogSaDriveBy, Display, TEXT("Drive-by: the player's CTaskSimpleGangDriveBy ended."));
    }
}
