// TASK_DRIVE_BY of a script ped (bug 257, docs/notes/drive-by.ru.md): CTaskSimpleGangDriveBy
// (GangDriveBy.h, read from gta_sa.exe 1.0 US) run for a ped the mission script made, with the
// ped's own weapon slots, its drawn clump and the shot of a ped that is not the player
// (ASaBootstrapGameMode::FireNpcShot). INTRO1's Ballas passenger shoots at CJ this way.
#include "SaAudio.h"
#include "SaScriptEntities.h"
#include "SaBootstrapGameMode.h"
#include "SaScriptWorld.h"
#include "SaVehicle.h"
#include "AnimManager.h"
#include "AnimManagerMoveAnims.h"
#include "BikeRiderAnims.h"
#include "TrafficOccupants.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaScriptDriveBy, Log, All);

// SaBootstrapPedCombat.cpp: a bone's world matrix and position of a ped's clump drawn at M.
sa::Matrix SaPedBoneMatrix(const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent, const sa::Matrix& M,
    int32 Bone);
sa::Vector3 SaPedBonePosition(const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent, const sa::Matrix& M,
    int32 Bone);

namespace
{
constexpr std::int32_t kTaskGangDriveBy = 0x3FE; // TASK_SIMPLE_GANG_DRIVEBY
constexpr int32 kBoneRightHand = 24;             // BONE_R_HAND (ped node 6)
constexpr int32 kBoneSpine1 = 3;                 // BONE_SPINE1: FireInstantHit's aim point at a ped

// CVehicle::m_nVehicleSubType and m_nVehicleType (as SaBootstrapDriveBy.cpp's SubTypeOf).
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

// CPed::SetPedPositionInCar (0x5DF910): the matrix of a ped seated in a car.
sa::Matrix SeatedMatrix(const ASaVehicle& Car, std::int32_t Seat)
{
    const FSaVehicleModel& Model = Car.Model();
    if (Model.IsBike)
    {
        return sa::PedPositionOnBike(Car.RiderChassisMatrix(), sa::BikeDriverSeat(Car.Physics()), Model.BackSeat, Seat);
    }
    return sa::PedPositionInCar(Car.Physics().matrix, Model.FrontSeat, Model.BackSeat, Seat, Model.AnimGroup);
}

sa::gang_drive_by::Seat SeatOf(std::int32_t Seat)
{
    using S = sa::gang_drive_by::Seat;
    switch (Seat)
    {
    case -1: return S::Driver;
    case 0: return S::FrontPassenger; // m_apPassengers[0]
    case 1: return S::RearLeft;
    case 2: return S::RearRight;
    default: return S::Other;
    }
}

}

// CTaskSimpleGangDriveBy's calls for a script ped: its clump, its CPedIK, the mode's shot.
class FSaScriptDriveByHooks final : public sa::GangDriveByHooks
{
public:
    FSaScriptDriveByHooks(ASaBootstrapGameMode& InMode, FScriptEntities::FPed& InPed, sa::AnimManagerMoveAnims& InAnims)
        : Mode(InMode), Ped(InPed), Anims(InAnims) {}

    TFunction<sa::Vector3(int32)> Bone;
    TFunction<sa::Vector3(int32)> TargetBone;
    TFunction<sa::Vector3(const sa::Vector3&)> Hand;
    TFunction<void(const sa::Vector3&, const sa::Vector3&, std::int32_t, const sa::Vector3*)> Shoot;
    TFunction<bool(const sa::Vector3&, const sa::Vector3&)> Los;
    bool bModelAdded{};
    bool bWindowOpened{};

    bool AnimBlockLoaded(std::int32_t Group) override
    {
        if (Group < 0 || Group >= int32(Mode.PedAnims.Definitions().size())) return false;
        const auto* Block = Mode.PedAnims.GetAnimationBlock(Mode.PedAnims.Definitions()[Group].blockName);
        return Block && Block->loaded;
    }
    // CStreaming::RequestModel of the IFP: the port reads the block at once; the task blends from
    // the next step, as after a streamed request.
    void RequestAnimBlock(std::int32_t Group) override { Mode.LoadVehicleEntryAnimations(Group); }
    void AddAnimBlockRef(std::int32_t) override {}    // the port keeps a loaded block
    void RemoveAnimBlockRef(std::int32_t) override {}
    sa::AnimAssociationState* FindAssociation(std::int32_t AnimId) override { return Anims.GetAssociation(AnimId); }
    sa::AnimAssociationState* BlendAnimation(std::int32_t Group, std::int32_t AnimId, float Delta) override
    {
        return Anims.BlendAnimation(Group, AnimId, Delta);
    }
    void SetCurrentTime(sa::AnimAssociationState& A, float Time) override { Anims.SetCurrentTime(A, Time); }
    std::int32_t Rand() override { return Mode.Random.Next(); }
    bool LineOfSightClear(const sa::Vector3& From, const sa::Vector3& To) override { return Los(From, To); }
    // CVehicle::SetWindowOpenFlag: the window's open state is not drawn by the port.
    void SetWindowOpenFlag(std::int32_t) override { bWindowOpened = true; }
    // CPed::AddWeaponModel: kept in the ped's slots; the model is not drawn on script peds.
    void AddWeaponModel(std::int32_t ModelId) override
    {
        Ped.Weapons.AddWeaponModel(ModelId);
        bModelAdded = true;
    }
    void SetPlayerWeaponCameraMode() override {} // the player only
    void SetFreeAiming() override {}
    void SetCanDoDriveBy(bool) override {}
    // bTestForShotInVehicle (+0x478 bit 20): read by CVehicle's shot-occupant test, which the
    // port runs for the player's shots at traffic only.
    void SetTestForShotInVehicle() override {}
    void SetBikeFixLeftHand() override {} // CBike::m_nFixLeftHand: the hands on the bars are not drawn for script riders
    void UpdateWeapon() override {}       // the player only; a script ped's is CCivilianPed's (UpdatePedWeapon)
    void Say(std::int16_t Context) override { Said = Context; }
    void PedIkFlags(std::uint32_t Clear, std::uint32_t Set) override { Ped.Ik.flags = (Ped.Ik.flags & ~Clear) | Set; }
    void PointGunInDirection(float Heading, float Pitch, bool bFlag, float Blend) override
    {
        // CPedIK::PointGunInDirection turns the torso; the port puts it on the clump after this
        // step's animation update (ApplyDriveByAim), as the player's is put after his.
        Ped.AimPending = true;
        Ped.AimHeading = Heading;
        Ped.AimPitch = Pitch;
        Ped.AimFlag = bFlag;
        Ped.AimBlend = Blend;
    }
    sa::Vector3 BonePosition(std::int32_t BoneId) override { return Bone(BoneId); }
    sa::Vector3 TargetBonePosition(std::int32_t BoneId) override { return TargetBone(BoneId); }
    sa::Vector3 RightHandPoint(const sa::Vector3& Offset) override { return Hand(Offset); }
    void ResetAttackButtonCounter() override {} // the player only
    void Fire(const sa::Vector3& Muzzle, const sa::Vector3& Origin, std::int32_t Target, const sa::Vector3* TargetPos) override
    {
        Shoot(Muzzle, Origin, Target, TargetPos);
    }
    void GunFlash(std::int32_t) override { Ped.GunflashSteps = 2; } // CPed::DoGunFlash: not drawn on script peds

    std::int16_t Said{-1};

private:
    ASaBootstrapGameMode& Mode;
    FScriptEntities::FPed& Ped;
    sa::AnimManagerMoveAnims& Anims;
};

bool FSaScriptPedHost::RunDriveByTask(std::int32_t Handle, FScriptEntities::FPed& Ped, const sa::ScriptPedTask& Task)
{
    const FScriptEntities::FCar* Car = Entities.Cars.Find(Ped.Car);
    if (Ped.Car == -1 || !Car || !Car->Actor)
    {
        // ProcessPed (0x62D3B0): not in a vehicle, the task aborts and ends.
        return true;
    }
    if (!Mode.WeaponsLoaded || !Mode.Streamed)
    {
        LogOnce(TEXT("TASK_DRIVE_BY for a script ped: no weapon data or no streamed world; the task stands without shooting."));
        return false;
    }
    TUniquePtr<ASaBootstrapGameMode::FStreamedState::FAmbientPed>* Found =
        Ped.Spawned ? Mode.Streamed->AmbientPeds.Find(Ped.DrawId) : nullptr;
    const ASaBootstrapGameMode::FStreamedState::FAmbientPedModel* Model =
        Found ? Mode.Streamed->AmbientPedModels.Find((*Found)->Model) : nullptr;
    if (!Found || !Model || !Model->bValid)
    {
        LogOnce(TEXT("TASK_DRIVE_BY for a script ped that is not drawn: it waits for its clump."));
        return false;
    }
    ASaBootstrapGameMode::FStreamedState::FAmbientPed& Ambient = **Found;
    const bool bTargetCar = Task.secondTarget >= 0;
    const std::int32_t TargetHandle = bTargetCar ? Task.secondTarget : Task.target;
    if (!Ped.HasDriveBy)
    {
        // TASK_DRIVE_BY (0x46D3B0): CTaskSimpleGangDriveBy(the car, else the ped, &point, radius,
        // fire rate, style, right side) with m_bFromScriptCommand.
        Ped.DriveBy = sa::MakeGangDriveBy(TargetHandle, &Task.point, Task.radius, static_cast<std::int8_t>(Task.fireRate),
            static_cast<sa::DriveByStyle>(static_cast<std::int8_t>(Task.driveByStyle)), Task.rightSideOnly);
        Ped.DriveBy.fromScriptCommand = true;
        Ped.HasDriveBy = true;
        UE_LOG(LogSaScriptDriveBy, Display, TEXT("Script drive-by: ped %d in car %d seat %d at %s %d, style %d, rate %d, range %.1f, %hs %u ammo."),
            Handle, Ped.Car, Ped.Seat, bTargetCar ? TEXT("car") : TEXT("ped"), TargetHandle, Task.driveByStyle, Task.fireRate,
            Task.radius, sa::WeaponInfoTable::WeaponName(Ped.Weapons.Active().type), Ped.Weapons.Active().totalAmmo);
    }
    sa::GangDriveByTask& DriveBy = Ped.DriveBy;
    const ASaVehicle& Vehicle = *Car->Actor;
    const sa::VehiclePhysicsState& State = Vehicle.Physics();
    const sa::Matrix PedMatrix = SeatedMatrix(Vehicle, Ped.Seat);
    const TArray<int32>& FrameParent = Model->FrameParent;

    sa::GangDriveByPed In;
    In.player = false;
    const sa::Weapon& Active = Ped.Weapons.Active();
    In.weaponType = Active.type;
    const auto SkillOf = [&Ped](std::int32_t Type) -> std::int32_t
    {
        // CPed::GetWeaponSkill (0x5E3B60) of a ped that is not a player.
        if (Type > 0x15 && Type < 0x21)
        {
            return Type == 0x16 && Ped.PedType == 6 ? 3 : Ped.WeaponSkill;
        }
        return 1;
    };
    In.weaponSkill = SkillOf(Active.type);
    In.weaponState = Active.state;
    In.hasWeaponObject = Ped.Weapons.weaponObject;
    In.inVehicle = In.hasVehicle = true;
    In.health = Ped.Health;
    In.position = PedMatrix.position;
    In.canPedLeanOut = sa::CanPedLeanOut(State.handling.animGroup, SubTypeOf(State), Ped.Seat == -1 || Ped.Seat == 0);
    In.vehicleSubType = SubTypeOf(State);
    In.vehicleType = State.kind == sa::VehicleKind::Bike || State.kind == sa::VehicleKind::Bmx ? 9 : 0;
    In.bikeRideGroup = State.bike.animGroup;
    In.bikeLeanAngle = State.bike.leanAngle;
    In.seat = SeatOf(Ped.Seat);
    In.vehicleMatrix = State.matrix;
    In.vehicleMoveSpeed = State.moveSpeed;
    In.boundMin = State.collision.boxMin;
    In.boundMax = State.collision.boxMax;
    In.timeInMilliseconds = Mode.Timer.State().timeInMilliseconds;
    In.timeStepMs = sa::GangDriveByStepMs(Mode.Timer.State().timeStep);
    // The target entity: the player, a script ped or a script car (m_pTargetEntity).
    bool bTargetPlayer = false;
    const FScriptEntities::FPed* TargetPed = nullptr;
    const FScriptEntities::FCar* TargetCar = nullptr;
    if (bTargetCar)
    {
        TargetCar = Entities.Cars.Find(TargetHandle);
        if (TargetCar && TargetCar->Actor)
        {
            In.target.present = true;
            In.target.kind = sa::ShotEntityKind::Vehicle;
            In.target.health = TargetCar->Actor->Physics().health;
            In.target.matrix = TargetCar->Actor->Physics().matrix;
        }
    }
    else if (TargetHandle == FSaScriptWorld::kPlayerPed)
    {
        bTargetPlayer = Mode.PedActor != nullptr;
        In.target.present = bTargetPlayer;
        In.target.kind = sa::ShotEntityKind::Ped;
        In.target.health = Mode.PedPhysics.health;
        In.target.matrix = Mode.PedPhysics.matrix;
    }
    else if (TargetHandle >= 0)
    {
        TargetPed = Entities.Peds.Find(TargetHandle);
        if (TargetPed && TargetPed->Alive)
        {
            In.target.present = true;
            In.target.kind = sa::ShotEntityKind::Ped;
            In.target.health = TargetPed->Health;
            const float H = FMath::DegreesToRadians(TargetPed->Heading);
            In.target.matrix.right = {std::cos(H), std::sin(H), 0.f};
            In.target.matrix.forward = {-std::sin(H), std::cos(H), 0.f};
            In.target.matrix.up = {0.f, 0.f, 1.f};
            In.target.matrix.position = TargetPed->Position;
        }
    }
    if (TargetHandle >= 0 && !In.target.present)
    {
        LogOnce(TEXT("TASK_DRIVE_BY's target entity is gone or not drawn: the task aims at its point."));
    }

    bool bDone = false;
    sa::AnimManagerMoveAnims Anims(Mode.PedAnims, Ambient.Clump);
    FSaScriptDriveByHooks Hooks(Mode, Ped, Anims);
    Hooks.Bone = [&Ambient, &FrameParent, PedMatrix](int32 BoneId)
    {
        return SaPedBonePosition(Ambient.Clump, FrameParent, PedMatrix, BoneId);
    };
    Hooks.TargetBone = [this, bTargetPlayer, TargetPed](int32 BoneId)
    {
        if (bTargetPlayer)
        {
            return Mode.PedClumpBoneMatrix(BoneId).pos;
        }
        if (TargetPed && TargetPed->Spawned && Mode.Streamed)
        {
            const auto* TargetAmbient = Mode.Streamed->AmbientPeds.Find(TargetPed->DrawId);
            const auto* TargetModel = TargetAmbient ? Mode.Streamed->AmbientPedModels.Find((*TargetAmbient)->Model) : nullptr;
            if (TargetModel && TargetModel->bValid)
            {
                const float H = FMath::DegreesToRadians(TargetPed->Heading);
                sa::Matrix M;
                M.right = {std::cos(H), std::sin(H), 0.f};
                M.forward = {-std::sin(H), std::cos(H), 0.f};
                M.position = TargetPed->Position;
                return SaPedBonePosition((*TargetAmbient)->Clump, TargetModel->FrameParent, M, BoneId);
            }
        }
        return TargetPed ? TargetPed->Position : sa::Vector3{};
    };
    Hooks.Hand = [&Ambient, &FrameParent, PedMatrix](const sa::Vector3& Offset)
    {
        // The weapon's fire offset through the right hand's matrix (RwV3dTransformPoints).
        const sa::Matrix Hand = SaPedBoneMatrix(Ambient.Clump, FrameParent, PedMatrix, kBoneRightHand);
        return sa::TransformPoint(Hand, Offset);
    };
    Hooks.Los = [this](const sa::Vector3& From, const sa::Vector3& To)
    {
        // GetIsLineOfSightClear(from, to, buildings only, see-through checked).
        sa::CollisionWorld::Query Query;
        Query.buildings = true;
        Query.seeThroughCheck = true;
        return Mode.Collision.GetIsLineOfSightClear(From, To, Query);
    };
    Hooks.Shoot = [&](const sa::Vector3& Muzzle, const sa::Vector3& Origin, std::int32_t, const sa::Vector3* TargetPos)
    {
        FNpcShot Shot;
        Shot.Name = Handle;
        Shot.Weapon = &Ped.Weapons.Active();
        Shot.Owner.present = true;
        Shot.Owner.skill = In.weaponSkill;
        Shot.Owner.pedType = Ped.PedType;
        Shot.Owner.inVehicle = true;
        Shot.Owner.activeTaskType = kTaskGangDriveBy;
        Shot.Shooter.id = Ped.DrawId;
        Shot.Shooter.forward = PedMatrix.forward;
        Shot.Shooter.weaponAccuracy = Ped.WeaponAccuracy;
        Shot.Shooter.pedType = Ped.PedType;
        Shot.Shooter.doomAim = true; // CPed::CPed
        Shot.Shooter.inVehicle = true;
        Shot.Shooter.vehicle = Vehicle.PedWorldEntity;
        Shot.Shooter.gunPointedSuccessfully = (Ped.Ik.flags & 1) != 0;
        if (bTargetPlayer)
        {
            // FireInstantHit's target: the player's ped, aimed at its BONE_SPINE1 (no player data
            // on the shooter); its m_vecMoveSpeed as the host keeps it.
            Shot.Target.id = Mode.PedPhysics.worldId;
            Shot.Target.kind = sa::ShotEntityKind::Ped;
            Shot.Target.position = Mode.PedPhysics.matrix.position;
            Shot.Target.isPlayerPed = true;
            Shot.Target.moveSpeed = Mode.PedPhysics.moveSpeed;
            const ASaVehicle* PlayerCar = Mode.PlayerInVehicle ? Mode.Vehicle.Get() : nullptr;
            Shot.Target.pedInCarNotBike = PlayerCar && !PlayerCar->Model().IsBike;
            Shot.Target.aimPoint = Mode.PedClumpBoneMatrix(kBoneSpine1).pos;
        }
        else if (TargetCar && TargetCar->Actor)
        {
            Shot.Target.id = TargetCar->Actor->PedWorldEntity;
            Shot.Target.kind = sa::ShotEntityKind::Vehicle;
            Shot.Target.position = TargetCar->Actor->Physics().matrix.position;
            Shot.Target.isBike = TargetCar->Actor->Model().IsBike;
        }
        else if (TargetPed)
        {
            // A script ped is in no list the shot walks: it is aimed at, never hit.
            LogOnce(TEXT("a script ped's drive-by at another script ped: that ped is in no line-test list."));
            Shot.Target.id = TargetPed->DrawId;
            Shot.Target.kind = sa::ShotEntityKind::Ped;
            Shot.Target.position = TargetPed->Position;
            Shot.Target.aimPoint = Hooks.TargetBone(kBoneSpine1);
        }
        if (TargetPos)
        {
            Shot.HasTargetPos = true;
            Shot.TargetPos = *TargetPos;
        }
        Shot.Firer.id = Ped.DrawId;
        Shot.Firer.type = 3;
        Shot.Firer.status = 1; // STATUS_SIMPLE: a ped that is not the player
        Shot.Firer.position = PedMatrix.position;
        Shot.Firer.pedType = Ped.PedType;
        Shot.Damager.id = 0x40000000; // a ped damager (SaBootstrapExplosions.cpp's kPedDamagerId)
        Shot.Damager.isPed = true;
        Shot.Matrix = PedMatrix;
        Mode.FireNpcShot(Shot, Muzzle, Origin);
    };
    if (Mode.Audio)
    {
        // The shooter's gun sounds follow it (its CAEPedWeaponAudioEntity's physical, bug 319).
        Mode.Audio->UpdatePedAudio(Ped.DrawId, PedMatrix.position);
    }
    bDone = sa::GangDriveByProcessPed(DriveBy, In, Mode.WeaponTable, Hooks);
    if (Hooks.bModelAdded)
    {
        LogOnce(TEXT("a script ped's drive-by weapon model is not drawn in its hand."));
    }
    if (Hooks.Said >= 0)
    {
        LogOnce(TEXT("a script ped's drive-by CPed::Say (contexts 30 / 31) is not ported."));
    }
    return bDone;
}

void FSaScriptPedHost::EndDriveByTask(FScriptEntities::FPed& Ped)
{
    if (!Ped.HasDriveBy)
    {
        return;
    }
    // The task goes (it ended, another replaced it, the tasks were cleared, the ped was removed):
    // MakeAbortable(ABORT_PRIORITY_IMMEDIATE) blends the clip out, then the destructor.
    TUniquePtr<ASaBootstrapGameMode::FStreamedState::FAmbientPed>* Found =
        Ped.Spawned && Mode.Streamed ? Mode.Streamed->AmbientPeds.Find(Ped.DrawId) : nullptr;
    if (Found)
    {
        sa::AnimManagerMoveAnims Anims(Mode.PedAnims, (*Found)->Clump);
        FSaScriptDriveByHooks Hooks(Mode, Ped, Anims);
        Hooks.Los = [](const sa::Vector3&, const sa::Vector3&) { return true; };
        Hooks.Shoot = [](const sa::Vector3&, const sa::Vector3&, std::int32_t, const sa::Vector3*) {};
        Hooks.Bone = Hooks.TargetBone = [](int32) { return sa::Vector3{}; };
        Hooks.Hand = [](const sa::Vector3& V) { return V; };
        sa::GangDriveByPed In;
        In.weaponType = Ped.Weapons.Active().type;
        const sa::WeaponInfo* Info = Mode.WeaponsLoaded ? Mode.WeaponTable.Get(In.weaponType) : nullptr;
        static const sa::WeaponInfo kNone{};
        if (!Ped.DriveBy.isFinished)
        {
            sa::GangDriveByMakeAbortable(Ped.DriveBy, In, Info ? *Info : kNone, 2, false, Hooks);
        }
        sa::GangDriveByDestroy(Ped.DriveBy, Hooks);
    }
    Ped.HasDriveBy = false;
    Ped.AimPending = false;
    Ped.DriveBy = sa::GangDriveByTask{};
}

void FSaScriptPedHost::ApplyDriveByAim(FScriptEntities::FPed& Ped, sa::AnimBlendClump& Clump)
{
    if (!Ped.AimPending)
    {
        return;
    }
    Ped.AimPending = false;
    const FScriptEntities::FCar* Car = Entities.Cars.Find(Ped.Car);
    const TUniquePtr<ASaBootstrapGameMode::FStreamedState::FAmbientPed>* Found =
        Mode.Streamed ? Mode.Streamed->AmbientPeds.Find(Ped.DrawId) : nullptr;
    const ASaBootstrapGameMode::FStreamedState::FAmbientPedModel* Model =
        Found ? Mode.Streamed->AmbientPedModels.Find((*Found)->Model) : nullptr;
    if (!Car || !Car->Actor || !Model || !Model->bValid || Clump.frames.size() < 3)
    {
        return;
    }
    // CPedIK::PointGunInDirection: ped node 1 (BONE_SPINE1) turns, as for the player.
    int32 Torso = INDEX_NONE;
    for (int32 I = 0; I < static_cast<int32>(Clump.frames.size()); ++I)
    {
        Torso = Clump.frames[I].boneId == kBoneSpine1 ? I : Torso;
    }
    if (Torso == INDEX_NONE)
    {
        return;
    }
    const sa::Matrix PedMatrix = SeatedMatrix(*Car->Actor, Ped.Seat);
    // The at row of the clump's frame 2 in the world (the player's Matrix2At).
    const sa::Vector3 At = SaPedBoneMatrix(Clump, Model->FrameParent, PedMatrix, Clump.frames[2].boneId).up;
    const float Rotation = std::atan2(-PedMatrix.forward.x, PedMatrix.forward.y);
    sa::PointGunInDirection(Ped.Ik, Clump.frames[Torso].rotation, Rotation, At, Ped.AimHeading, Ped.AimPitch,
        Ped.AimFlag, Ped.AimBlend);
}

void FSaScriptPedHost::UpdatePedWeapon(FScriptEntities::FPed& Ped)
{
    // CCivilianPed::ProcessControl (0x5DDBF0): after CPed::ProcessControl, the active weapon's
    // CWeapon::Update unless the ped is dead (state 0x37); the reload ends there.
    if (!Mode.WeaponsLoaded || !Ped.Alive || Ped.Weapons.Active().type == sa::weapon::Unarmed)
    {
        return;
    }
    sa::Weapon& Active = Ped.Weapons.Active();
    sa::WeaponOwner Owner;
    Owner.present = true;
    Owner.skill = Active.type > 0x15 && Active.type < 0x21 ? (Active.type == 0x16 && Ped.PedType == 6 ? 3 : Ped.WeaponSkill) : 1;
    Owner.pedType = Ped.PedType;
    Owner.inVehicle = Ped.Car != -1;
    Owner.activeTaskType = Ped.HasDriveBy ? kTaskGangDriveBy : -1;
    const sa::WeaponClock Clock{Mode.Timer.State().timeInMilliseconds, Mode.Timer.State().previousTimeInMilliseconds};
    sa::WeaponEvents Events;
    Active.Update(Mode.WeaponTable, Owner, Clock, Events);
    if (Ped.GunflashSteps > 0)
    {
        --Ped.GunflashSteps;
    }
}
