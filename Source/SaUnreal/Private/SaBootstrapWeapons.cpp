// CJ's weapons in the bootstrap game mode: CWeaponInfo / melee data, the ped's weapon slots,
// switching (CPlayerPed::ProcessWeaponSwitch), CWeapon::Update of the active weapon, free
// aiming with a gun (the aim camera, the crosshair), the gun task (CTaskSimpleUseGun, run by the
// gun part of CTaskSimplePlayerOnFoot::ProcessPlayerWeapon) and its shots (CWeapon::Fire,
// FireInstantHit), the weapon clump drawn at the right hand (CVisibilityPlugins::
// RenderWeaponPedsForPC) and the HUD's weapon fields. What is not ported is listed in
// docs/notes/weapons.ru.md.
#include "SaBootstrapGameMode.h"
#include "SaIkLookAt.h"
#include "SaRuntimeTexture.h"
#include "SaScenarioSequence.h"
#include "SaProfile.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EntityLighting.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "TextureResource.h"

#include "AnimManager.h"
#include "SaGltfAnimations.h"
#include "BulletImpact.h"
#include "SaVehicle.h"
#include "VehicleDamage.h"
#include "UseGun.h"
#include "WeaponFire.h"
#include "SaRenderOnly.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaWeapons, Log, All);

namespace {

constexpr int32 kBoneRightHand = 24; // BONE_R_HAND
constexpr int32 kBoneSpine1 = 3;     // BONE_SPINE1 (the parachute)

// The bootstrap vehicle's entity id in the shot world when the peds' world does not hold it.
constexpr std::int32_t kShotVehicleId = -4; // not a ped id (PedPhysics.h) nor -1

// The world a shot is tested against: the level's buildings, dummies and objects from the
// collision world, then the vehicle and ped lists the game mode keeps (the collision world's
// line queries do not walk them, CollisionWorld.h), and the game's rand(). The player's own ped
// is in no list, so CJ is never in the way of his own shot.
class FShotWorld final : public sa::ShotWorld
{
public:
    FShotWorld(sa::CollisionWorld& InCollision, sa::CrtRandom& InRandom, ASaBootstrapGameMode& InMode)
        : Collision(InCollision), Random(InRandom), Mode(InMode) {}

    bool ProcessLineOfSight(const sa::Vector3& Start, const sa::Vector3& End, sa::ColPoint& Point, sa::ShotEntity& Entity,
        std::int32_t Ignore, bool IncludeBikers, bool IncludeCarTyres) override
    {
        (void)IncludeBikers; // the bikers' branch of the ped list is not ported
        sa::CollisionWorld::Query Query;
        Query.buildings = true;
        Query.vehicles = true;
        Query.peds = true;
        Query.objects = true;
        Query.dummies = true;
        Query.shootThroughCheck = true;
        std::int32_t Hit = -1;
        const bool WorldHit = Collision.ProcessLineOfSight(Start, End, Point, Hit, Query);
        // The nearest hit so far as the limit of the other lists.
        const sa::Vector3 D{End.x - Start.x, End.y - Start.y, End.z - Start.z};
        const sa::Vector3 P{Point.point.x - Start.x, Point.point.y - Start.y, Point.point.z - Start.z};
        const float Length = std::sqrt(D.x * D.x + D.y * D.y + D.z * D.z);
        float Touch = WorldHit && Length > 0.f ? std::sqrt(P.x * P.x + P.y * P.y + P.z * P.z) / Length : 1.f;
        if (Mode.ShotHitsVehiclesAndPeds(sa::LineSegment{Start, End}, Point, Touch, Entity, Ignore, IncludeCarTyres))
        {
            return true;
        }
        if (!WorldHit)
        {
            return false;
        }
        Entity.id = Hit;
        switch (Collision.KindAt(Hit))
        {
        case sa::CollisionWorld::EntityKind::Building: Entity.kind = sa::ShotEntityKind::Building; break;
        case sa::CollisionWorld::EntityKind::Dummy: Entity.kind = sa::ShotEntityKind::Dummy; break;
        case sa::CollisionWorld::EntityKind::Object: Entity.kind = sa::ShotEntityKind::Object; break;
        // The line queries do not walk the vehicle lists (CollisionWorld.h): never hit here.
        case sa::CollisionWorld::EntityKind::Vehicle: Entity.kind = sa::ShotEntityKind::Vehicle; break;
        }
        return true;
    }
    std::int32_t Rand() override { return Random.Next(); }

private:
    sa::CollisionWorld& Collision;
    sa::CrtRandom& Random;
    ASaBootstrapGameMode& Mode;
};

// CWeapon::Fire's paths for the player: the instant hit through FireInstantHit, the sniper
// rifle's scope through FireSniper (SaBootstrapSniper.cpp).
class FPlayerFirePaths final : public sa::WeaponFirePaths
{
public:
    TFunction<bool()> Instant;
    TFunction<bool()> SniperShot;
    TFunction<bool()> Photo;
    std::int16_t Mode{4};
    std::int16_t WeaponMode{};
    bool InstantHit() override { return Instant(); }
    bool Sniper() override { return SniperShot(); }
    // TakePhotograph (0x73C1F0): CPickups::PictureTaken in MODE_CAMERA (SaBootstrapPickups.cpp).
    bool Photograph() override { return Photo && Photo(); }
    bool FirstPerson() override
    {
        // FireM16_1stPerson (0x741C00): modes 34 and 45, which stock weapon.dat never gives on foot.
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: CWeapon::FireM16_1stPerson is not ported; no shot."));
        }
        return false;
    }
    // TheCamera.m_PlayerWeaponMode: the first-person weapon's mode, else MODE_AIMWEAPON while aiming.
    std::int16_t PlayerWeaponMode() const override { return WeaponMode != 0 ? WeaponMode : Mode == 53 ? Mode : std::int16_t{0}; }
    std::int16_t ActiveCameraMode() const override { return Mode; }
};

// bClamp: a HUD sprite. CSprite2d only sets the raster; the address mode in force is the clamp
// CPostEffects::Render (0x7046E0) sets before Render2dStuff and does not reset, so the sniper
// scope's black outer edge does not take the white of its inner edge (bug 134). A HUD sprite
// keeps one level (drawn 2D, it must stay sharp); a weapon model's texture gets its chain.
UTexture2D* MakeTexture(const FSaWeaponImage& Image, UObject* Outer, bool bClamp = false)
{
    FSaRuntimeTextureOptions Options;
    Options.Source = bClamp ? TEXT("WeaponHud") : TEXT("Weapons");
    Options.AddressX = Options.AddressY = bClamp ? TA_Clamp : TA_Wrap;
    Options.bMips = !bClamp;
    // RenderWeaponPedsForPC's alpha test reference (20, M_GtaPedVertex_AlphaTest) for the parts
    // drawn masked; an opaque texture is left as it is by the coverage scale.
    Options.AlphaReference = 20;
    return SaMakeRuntimeTexture(Image.Bgra, Image.Width, Image.Height, Options);
}

}

UTexture2D* SaMakeWeaponTexture(const FSaWeaponImage& Image, UObject* Outer, bool bClamp)
{
    return MakeTexture(Image, Outer, bClamp);
}

void ASaBootstrapGameMode::LoadWeapons(const FString& ContentRoot)
{
    // CWeapon::InitialiseWeapons -> CWeaponInfo::Initialise (DATA\WEAPON.DAT), then
    // CTaskSimpleFight::LoadMeleeData (DATA\melee.dat), both opened "rb".
    TArray<uint8> WeaponDat, MeleeDat;
    if (!FFileHelper::LoadFileToArray(WeaponDat, *FPaths::Combine(ContentRoot, TEXT("data"), TEXT("weapon.dat"))) ||
        !FFileHelper::LoadFileToArray(MeleeDat, *FPaths::Combine(ContentRoot, TEXT("data"), TEXT("melee.dat"))))
    {
        UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: data/weapon.dat or data/melee.dat is missing."));
        return;
    }
    std::string Problems;
    WeaponTable = sa::WeaponInfoTable();
    WeaponTable.LoadWeaponData(std::string_view(reinterpret_cast<const char*>(WeaponDat.GetData()), WeaponDat.Num()),
        PedAnims, &Problems);
    MeleeTable.Load(std::string_view(reinterpret_cast<const char*>(MeleeDat.GetData()), MeleeDat.Num()), PedAnims, &Problems);
    if (!Problems.empty())
    {
        UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: %hs"), Problems.c_str());
    }
    FString Error;
    if (!SaScanWeaponModels(FPaths::Combine(ContentRoot, TEXT("weapons")), WeaponModelPaths, Error))
    {
        UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: %s"), *Error);
    }
    WeaponsLoaded = true;
    // CPed::CPed: every slot shut down, the unarmed slot current. CPlayerPed has player data.
    PedWeaponSlots = sa::PedWeapons();
    PedWeaponSlots.hasPlayerData = true;
    // -SaWeapons=type:ammo[,type:ammo...]: CPed::GiveWeapon for each (as the script opcode
    // GIVE_WEAPON_TO_CHAR does, ammo included); -SaWeaponSlot=n makes a slot current.
    FString Give;
    if (FParse::Value(SaCommandLine(), TEXT("SaWeapons="), Give, false))
    {
        TArray<FString> Items;
        Give.ParseIntoArray(Items, TEXT(","));
        for (const FString& Item : Items)
        {
            FString TypeText, AmmoText;
            if (!Item.Split(TEXT(":"), &TypeText, &AmmoText))
            {
                TypeText = Item;
                AmmoText = TEXT("0");
            }
            const std::int32_t Type = FCString::Atoi(*TypeText);
            if (Type < 0 || Type >= sa::weapon::LastWeapon || WeaponTable.Get(Type)->slot < 0)
            {
                UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: type %d has no slot."), Type);
                continue;
            }
            const std::int32_t Slot = PedWeaponSlots.GiveWeapon(WeaponTable, Type,
                static_cast<std::uint32_t>(FCString::Atoi(*AmmoText)), PedWeaponOwner(Type), false);
            UE_LOG(LogSaWeapons, Display, TEXT("Weapons: %hs (%d) in slot %d, ammo %u, clip %u."),
                sa::WeaponInfoTable::WeaponName(Type), Type, Slot, PedWeaponSlots.slots[Slot].totalAmmo,
                PedWeaponSlots.slots[Slot].ammoInClip);
        }
    }
    int32 Slot = -1;
    if (FParse::Value(SaCommandLine(), TEXT("SaWeaponSlot="), Slot) && Slot >= 0 && Slot < sa::PedWeapons::kSlotCount)
    {
        sa::PedWeapons::SwitchInputs In;
        PedWeaponSlots.MakeChangesForNewWeapon(WeaponTable, PedWeaponSlots.slots[Slot].type, In,
            [this](std::int32_t Type) { return PedWeaponOwner(Type).skill; });
    }
    UE_LOG(LogSaWeapons, Display, TEXT("Weapons: weapon.dat and melee.dat loaded, %d weapon models."), WeaponModelPaths.Num());
}

sa::WeaponOwner ASaBootstrapGameMode::PedWeaponOwner(std::int32_t Type) const
{
    // CJ: ped type PLAYER1, the focus player; CPed::GetWeaponSkill reads CStats.
    sa::WeaponOwner Result;
    Result.present = true;
    Result.pedType = 0;
    Result.focusPlayer = true;
    const int32 SkillStat=sa::WeaponInfoTable::SkillStatIndex(Type);
    const float SkillValue=SkillStat>=0 ? PlayerStats.GetStatValue(static_cast<std::uint16_t>(SkillStat)):0.f;
    Result.skill = sa::PedWeaponSkill(WeaponTable, Type, 0, SkillValue, 0);
    Result.ducking = (PedPhysics.pedFlags[0] & sa::gun_ped_flag::Ducking) != 0;
    Result.inVehicle = false;
    Result.activeTaskType = PedIntelligence ? PedIntelligence->ActiveTaskType() : -1;
    Result.hasTaskUseGun = PedGunTask != nullptr;
    // The owner's reload clip (ANIM_ID_RELOAD, else the crouch reload), for CWeapon::Update.
    const sa::AnimBlendAssociation* Reload = nullptr;
    for (const sa::AnimBlendAssociation& Association : PedClump.associations)
    {
        if (!Reload && (Association.animId == sa::gun_anim::Reload || Association.animId == sa::gun_anim::CrouchReload))
        {
            Reload = &Association;
        }
    }
    if (Reload && Reload->hierarchy)
    {
        Result.reloadAnim = true;
        Result.reloadAnimTime = Reload->currentTime;
        Result.reloadAnimStep = Reload->timeStep;
        Result.reloadAnimLength = Reload->hierarchy->totalTime;
    }
    Result.satchelSlotAmmo = static_cast<std::int32_t>(PedWeaponSlots.slots[8].totalAmmo);
    return Result;
}

void ASaBootstrapGameMode::PedWeaponsEnterVehicle(const TCHAR* Task)
{
    if (!WeaponsLoaded)
    {
        return;
    }
    const std::int32_t Before = PedWeaponSlots.Active().type;
    // CJ is m_nPedType 0 (PED_TYPE_PLAYER1).
    PedWeaponSlots.RemoveWeaponWhenEnteringVehicle(WeaponTable, 0, true, bPlayerCanDoDriveBy);
    const std::int32_t After = PedWeaponSlots.Active().type;
    UE_LOG(LogSaWeapons, Display, TEXT("Weapons: %s: %hs -> %hs, %s, saved %hs."), Task, sa::WeaponInfoTable::WeaponName(Before),
        sa::WeaponInfoTable::WeaponName(After), PedWeaponSlots.weaponObject ? TEXT("in the hand") : TEXT("no model in the hand"),
        PedWeaponSlots.savedWeapon == sa::weapon::Unidentified ? "none" : sa::WeaponInfoTable::WeaponName(PedWeaponSlots.savedWeapon));
    // The driver fires the kept weapon through CVehicle::DoDriveByShootings (SaBootstrapDriveBy.cpp).
}

void ASaBootstrapGameMode::PedWeaponsLeaveVehicle(const TCHAR* Task)
{
    if (!WeaponsLoaded)
    {
        return;
    }
    PedWeaponSlots.ReplaceWeaponWhenExitingVehicle(WeaponTable, true);
    UE_LOG(LogSaWeapons, Display, TEXT("Weapons: %s: %hs, %s."), Task, sa::WeaponInfoTable::WeaponName(PedWeaponSlots.Active().type),
        PedWeaponSlots.weaponObject ? TEXT("in the hand") : TEXT("no model in the hand"));
}

void ASaBootstrapGameMode::PedWeaponSwitch()
{
    // CPlayerPed::ProcessControl (0x60F2B0): CPlayerPed::ProcessWeaponSwitch while the ped is
    // shootable (m_nPedState < 47, not ANSWER_MOBILE), with CPad::CycleWeaponLeft/RightJustDown
    // (Q / E and the wheel by default). The port keeps no DRIVING state for a car's driver, so
    // being in the vehicle stands for m_nPedState 50 (CTaskSimpleCarSetPedInAsDriver).
    const std::int32_t PedState = PlayerInVehicle ? 50 : PedPhysics.pedState;
    if (!WeaponsLoaded || !PedIntelligence || PedIntelligence->Dying() ||
        !sa::PedWeapons::PlayerMaySwitchWeapon(PedState, false))
    {
        return;
    }
    sa::PedWeapons::SwitchInputs In;
    In.cycleRight = PedPad.CycleWeaponRightJustDown();
    In.cycleLeft = PedPad.CycleWeaponLeftJustDown();
    In.pedState = PedPhysics.pedState;
    // CTaskSimpleUseGun: its command (+0x10) and its animation (+0x2C).
    In.useGunTask = PedGunTask != nullptr;
    In.useGunCommand = PedGunTask ? static_cast<std::uint8_t>(PedGunTask->lastCommand) : 0;
    In.useGunTarget = PedGunTask && PedGunTask->anim != nullptr;
    // 0x60D9E7: CPad::GetWeapon(this), the fire button (Tab too while the gun task aims).
    In.firing = PedPad.GetWeapon(PlayerWeaponPed()) != 0;
    In.jetPack = JetPackActive();
    In.playerWeaponMode = PedFirstPersonMode;
    In.playerData85 = PedPhoneData.dontAllowWeaponChange ? 1 : 0; // CPlayerPedData::m_bDontAllowWeaponChange
    const auto Skill = [this](std::int32_t Type) { return PedWeaponOwner(Type).skill; };
    const std::int8_t Before = PedWeaponSlots.activeSlot;
    bool bChanged = PedWeaponSlots.ProcessWeaponSwitch(WeaponTable, In, Skill);
    // Bug 252: the exe runs ProcessWeaponSwitch every frame and is played uncapped, so each wheel
    // notch is a frame with the wheel down and its own switch, made at once. The pad's edge made
    // the first of the step's notches; the others switch here in the same step (no queue, nothing
    // left after the wheel stops). Which way the wheel cycles comes from the action table.
    if (StepWheelNotches != 0 && PedPad.disablePlayerControls == 0 && !PedPad.disablePlayerCycleWeapon)
    {
        sa::ControllerConfig Table = PlayerControls; // AffectPadFromMouse keeps state; a copy
        sa::ControllerPadContext Context;
        Context.playerDriving = PlayerInVehicle;
        Context.cameraMode = PedCameraMode;
        Context.controlMethod = MenuSettings.controlMethod;
        sa::MouseButtons Turn;
        Turn.wheelUp = StepWheelNotches > 0;
        Turn.wheelDown = StepWheelNotches < 0;
        sa::ControllerState Wheel;
        Table.ClearSimButtonPressCheckers();
        Table.AffectPadFromMouse(Turn, Context, Wheel);
        const bool bRight = Wheel.rightShoulder2 != 0;
        const bool bLeft = !bRight && Wheel.leftShoulder2 != 0;
        const bool bPadEdge = bRight ? In.cycleRight : (In.cycleLeft && !In.cycleRight);
        const std::int32_t Extra = (bRight || bLeft) ? sa::WheelExtraCycles(FMath::Abs(StepWheelNotches), bPadEdge) : 0;
        In.cycleRight = bRight;
        In.cycleLeft = bLeft;
        for (std::int32_t I = 0; I < Extra; ++I)
        {
            bChanged |= PedWeaponSlots.ProcessWeaponSwitch(WeaponTable, In, Skill);
        }
    }
    if (bChanged)
    {
        const sa::Weapon& Active = PedWeaponSlots.Active();
        UE_LOG(LogSaWeapons, Display, TEXT("Weapons: slot %d -> %d, %hs, ammo %u, clip %u."), Before,
            PedWeaponSlots.activeSlot, sa::WeaponInfoTable::WeaponName(Active.type), Active.totalAmmo, Active.ammoInClip);
    }
}

void ASaBootstrapGameMode::UpdatePedWeapons(bool OnFoot)
{
    if (!WeaponsLoaded || !PedIntelligence)
    {
        return;
    }
    PedWeaponSwitch();
    ReleasePhoneWeaponLock(); // SaBootstrapPhone.cpp
    // CPed::ProcessControl: the active weapon's CWeapon::Update.
    sa::Weapon& Active = PedWeaponSlots.Active();
    sa::WeaponEvents Events;
    sa::WeaponClock StepClock{Timer.State().timeInMilliseconds, Timer.State().previousTimeInMilliseconds};
    // The area-effect weapons fire once a 30 FPS frame with sim-rate (docs/notes/sim-rate.ru.md);
    // their CWeapon::Update runs on the same frames, so that Update and Fire alternate as in the
    // executable. Updated on the step between two shots, the weapon was found READY and its spray
    // system killed (StopWeaponEffect's default case), then made again by every shot (bug 133).
    const sa::WeaponInfo* UpdateInfo = WeaponTable.Get(Active.type);
    if (Rate.Tick() || !UpdateInfo || UpdateInfo->fire != sa::WeaponFire::AreaEffect)
    {
        Active.Update(WeaponTable, PedWeaponOwner(Active.type), StepClock, Events);
    }
    UpdatePedAnimGroup(); // CPlayerPed::ProcessAnimGroups, after the switch and CWeapon::Update
    PedWeaponAudio(Events);
    // The gunflash is drawn for steps; the weapon tick rate's sub-steps count once a step.
    if (PedGunflashSteps > 0 && (!PedSubStep || PedSubStep->first))
    {
        --PedGunflashSteps;
    }
    const sa::WeaponInfo* ActiveInfo = WeaponTable.Get(Active.type);
    if (ActiveInfo && ActiveInfo->fire == sa::WeaponFire::Melee)
    {
        AbortPedGun();
        UpdatePedFight(OnFoot);
        UpdatePedMeleeTarget(OnFoot);
    }
    else
    {
        AbortPedFight();
        // A first-person weapon's camera mode, then the thrown weapons' task
        // (SaBootstrapWeaponEffects.cpp); a gun task left from another weapon still runs.
        UpdatePedFirstPersonMode();
        if (!UpdatePedThrow(OnFoot) || PedGunTask)
        {
            UpdatePedGun(OnFoot);
        }
    }
}

// The systems CTaskSimpleUseGun calls. The arms point through IKChainManager_c::PointArm
// (CTaskSimpleIKPointArm with its IKChain_c); the head looks through IKChainManager_c::LookAt
// (CTaskSimpleIKLookAt, SaBootstrapIkLookAt.cpp).
class FSaPedGunHost final : public sa::UseGunHost
{
public:
    explicit FSaPedGunHost(ASaBootstrapGameMode& InMode) : Mode(InMode) {}

    bool HasDuckTask() override { return Mode.PedDuckTask != nullptr; }
    bool DuckInUseByOtherTasks() override { return Mode.PedDuckTask && Mode.PedDuckTask->IsTaskInUseByOtherTasks(); }
    bool DuckStopFireGun() override { return Mode.PedDuckTask && Mode.PedDuckTask->StopFireGun(); }
    void DuckForceStopMove() override { if (Mode.PedDuckTask) Mode.PedDuckTask->ForceStopMove(); }

    bool IkIsLooking() override { return Mode.PedLookAt && Mode.PedLookAt->IsLooking(); }
    void IkLookAt(sa::UseGunIkEntity Entity, std::int32_t Bone, const sa::Vector3* Position) override
    {
        // LookAt("TaskUseGun", ped, entity, 9999999, bone, position, true, 0.25, 250, 3, false). A
        // lock-on target entity does not exist here; the ped itself is entity 1.
        if (Entity == sa::UseGunIkEntity::Target)
        {
            return;
        }
        sa::IkLookAtInfo Look;
        Look.entity = Entity == sa::UseGunIkEntity::Self ? 1u : 0u;
        Look.duration = 9999999;
        Look.offsetBone = Bone;
        Look.offset = Position ? *Position : sa::Vector3{};
        Look.useTorso = true;
        Look.speed = 0.25f;
        Look.blendDuration = 250;
        Mode.PlayerLookAtRequest(TEXT("TaskUseGun"), Look, 3);
    }
    void IkAbortLookAt(std::int32_t BlendMs) override
    {
        if (Mode.PedLookAt)
        {
            Mode.PedLookAt->Abort(BlendMs, Mode.Timer.State().timeInMilliseconds);
        }
    }
    bool IkIsArmPointing(std::int32_t Arm) override { return Mode.PedArmTasks[Arm] != nullptr; }
    bool IkIsFacingTarget(std::int32_t Slot) override
    {
        // IKChainManager_c::IsFacingTarget(ped, slot): slots 1 and 2 are the right and left arm.
        const sa::IkPointArmTask* Task = Slot >= 1 && Slot <= 2 ? Mode.PedArmTasks[Slot - 1].get() : nullptr;
        return Task && Task->chain && Task->chain->IsFacingTarget();
    }
    void IkPointArm(std::int32_t Arm, sa::UseGunIkEntity Entity, std::int32_t Bone, const sa::Vector3* Position, float Speed,
        std::int32_t BlendMs) override
    {
        // IKChainManager_c::PointArm (0x618B60). CanAccept: the ped is alive and on screen, and
        // within 100 m of the camera (always, for the player the camera follows). A lock-on
        // target entity does not exist here.
        if (Entity == sa::UseGunIkEntity::Target || Mode.PedIntelligence->Dying())
        {
            return;
        }
        const bool Self = Entity == sa::UseGunIkEntity::Self;
        const sa::Vector3 Offset = Position ? *Position : sa::Vector3{};
        const uint32 Now = Mode.Timer.State().timeInMilliseconds;
        Mode.PedArmTargetsSelf[Arm] = Self;
        if (sa::IkPointArmTask* Task = Mode.PedArmTasks[Arm].get())
        {
            Task->UpdatePointArmInfo(Self, Bone, Offset, Speed, BlendMs, Now);
        }
        else
        {
            Mode.PedArmTasks[Arm] = std::make_unique<sa::IkPointArmTask>(Arm, Self, Bone, Offset, Speed, BlendMs);
        }
    }
    void RotateTorsoForArm(const sa::Vector3& Target) override
    {
        // CPedIK::RotateTorsoForArm: ped nodes 17 (BONE_NECK) and 1 (BONE_SPINE1).
        sa::AnimBlendClump& Clump = Mode.PedClump;
        int32 Neck = INDEX_NONE, Torso = INDEX_NONE;
        for (int32 I = 0; I < static_cast<int32>(Clump.frames.size()); ++I)
        {
            Neck = Clump.frames[I].boneId == 4 ? I : Neck;
            Torso = Clump.frames[I].boneId == 3 ? I : Torso;
        }
        if (Neck != INDEX_NONE && Torso != INDEX_NONE)
        {
            sa::RotateTorsoForArm(Clump.frames[Neck].rotation, Clump.frames[Torso].rotation, Mode.PedPhysics.currentRotation,
                Mode.PedPhysics.matrix.position, Target);
        }
    }
    void IkAbortPointArm(std::int32_t Arm, std::int32_t BlendMs) override
    {
        if (sa::IkPointArmTask* Task = Mode.PedArmTasks[Arm].get())
        {
            Task->BlendOut(BlendMs, Mode.Timer.State().timeInMilliseconds);
        }
    }

    void PointGunInDirection(float Heading, float Pitch, bool Flag, float Blend) override
    {
        // CPedIK::PointGunInDirection: ped node 1 (BONE_SPINE1) turns; the hierarchy's third
        // matrix as the last skinned pose left it gives the axis.
        sa::AnimBlendClump& Clump = Mode.PedClump;
        int32 Torso = INDEX_NONE;
        for (int32 I = 0; I < static_cast<int32>(Clump.frames.size()); ++I)
        {
            if (Clump.frames[I].boneId == 3)
            {
                Torso = I;
            }
        }
        if (Torso == INDEX_NONE || Clump.frames.size() < 3)
        {
            return;
        }
        const FVector At = Mode.PedLocalToWorld(Mode.PedStepFrame(Clump.frames[2].boneId).TransformVectorNoScale(FVector::ZAxisVector)) -
            Mode.PedLocalToWorld(FVector::ZeroVector);
        const sa::Vector3 Matrix2At{static_cast<float>(At.X), static_cast<float>(At.Y), static_cast<float>(At.Z)};
        sa::PointGunInDirection(Mode.PedIkState, Clump.frames[Torso].rotation, Mode.PedPhysics.currentRotation, Matrix2At,
            Heading, Pitch, Flag, Blend);
        Mode.PedPhysics.pedFlags[1] |= sa::gun_ped_flag::UpdateMatricesRequired;
    }
    sa::Vector3 BonePosition(std::int32_t Bone) override
    {
        const FVector P = Mode.PedLocalToWorld(Mode.PedStepFrame(Bone).GetTranslation());
        return {static_cast<float>(P.X), static_cast<float>(P.Y), static_cast<float>(P.Z)};
    }
    sa::Vector3 TransformedBonePosition(const sa::Vector3& Offset, std::int32_t Bone) override
    {
        const FVector P = Mode.PedLocalToWorld(Mode.PedStepFrame(Bone).TransformPosition(FVector(Offset.x, Offset.y, Offset.z)));
        return {static_cast<float>(P.X), static_cast<float>(P.Y), static_cast<float>(P.Z)};
    }
    void FireWeapon(const sa::Vector3& Origin, const sa::Vector3& Barrel, const sa::Vector3*) override
    {
        Mode.FirePedWeapon(Origin, Barrel);
    }
    void GunFlash(std::int32_t, bool) override
    {
        // CPed::DoGunFlash: m_nWeaponGunflashAlpha's fade is not ported; the frame shows 2 steps.
        Mode.PedGunflashSteps = 2;
    }

private:
    ASaBootstrapGameMode& Mode;
};

void ASaBootstrapGameMode::ClearPedGunAnimation()
{
    if (PedGunTask)
    {
        sa::UseGunPed Ped = PedTaskView();
        FSaPedGunHost Host(*this);
        PedGunTask->ClearAnim(Ped, Host);
    }
}

bool ASaBootstrapGameMode::EnsurePedAnimGroup(std::int32_t Group)
{
    // CStreaming loads a weapon's animation block with its model (CWeaponInfo::m_eAnimGroup ->
    // CAnimManager::GetAnimationBlockIndex); here the block is read when the gun task first
    // needs the group.
    if (Group < 0 || Group >= static_cast<std::int32_t>(PedAnims.Definitions().size()))
    {
        return false;
    }
    const std::string BlockName = PedAnims.Definitions()[Group].blockName;
    if (const sa::AnimBlock* Block = PedAnims.GetAnimationBlock(BlockName); Block && Block->loaded)
    {
        return true;
    }
    FString ContentRoot;
    if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        return false;
    }
    TMap<FString, sa::AnimClip> Clips;
    FString Error;
    const FString Name = UTF8_TO_TCHAR(BlockName.c_str());
    if (!SaLoadGltfAnimations(FPaths::Combine(ContentRoot, TEXT("anims"), Name + TEXT(".glb")), {}, Clips, Error))
    {
        UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: animation block %s: %s"), *Name, *Error);
        return false;
    }
    std::vector<sa::AnimBlendHierarchy> Hierarchies;
    std::string CoreError;
    for (const auto& Pair : Clips)
    {
        sa::AnimBlendHierarchy Hierarchy;
        if (!sa::BuildAnimBlendHierarchy(Pair.Value, Hierarchy, &CoreError))
        {
            UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: clip %s: %hs"), *Pair.Key, CoreError.c_str());
            return false;
        }
        Hierarchies.push_back(std::move(Hierarchy));
    }
    PedAnims.LoadAnimBlock(BlockName, std::move(Hierarchies));
    PedAnims.CreateAnimAssocGroups();
    UE_LOG(LogSaWeapons, Display, TEXT("Weapons: animation block %s loaded (%d clips)."), *Name, Clips.Num());
    return true;
}

FVector ASaBootstrapGameMode::PedLocalToWorld(const FVector& Local) const
{
    const sa::Matrix& M = PedPhysics.matrix;
    const float X = static_cast<float>(Local.X), Y = static_cast<float>(Local.Y), Z = static_cast<float>(Local.Z);
    return FVector(M.position.x + M.right.x * X + M.forward.x * Y + M.up.x * Z,
        M.position.y + M.right.y * X + M.forward.y * Y + M.up.y * Z,
        M.position.z + M.right.z * X + M.forward.z * Y + M.up.z * Z);
}

sa::UseGunInputs ASaBootstrapGameMode::PedGunInputs() const
{
    sa::UseGunInputs In;
    In.timeStep = Timer.State().timeStep;
    In.rate = Rate;
    if (PedSubStep)
    {
        // The weapon tick rate: the gun task is the executable's at weaponHz FPS (no sim-rate
        // share), its aim walk at moveHz FPS on the sub-steps that close such a frame.
        In.rate = sa::StepRate{};
        In.moveTick = PedSubStep->moveTick;
        In.moveTimeStep = PedSubStep->moveTimeStep;
    }
    In.anims = &PedAnims;
    In.weaponInfo = &WeaponTable;
    // TheCamera as its last step left it: Cams[0] is the active camera.
    sa::ShotCamera& Camera = In.camera;
    Camera.activeMode = Camera.cam0Mode = PedCameraMode;
    if (PedCameraMode == 53)
    {
        Camera.activeFront = Camera.cam0Front = PedAimCamera.front;
        Camera.activeUp = Camera.cam0Up = PedAimCamera.up;
        Camera.activeSource = PedAimCamera.source;
        Camera.activeFov = PedAimCamera.fov;
    }
    if (const APlayerController* Player = GetWorld()->GetFirstPlayerController())
    {
        int32 Width = 0, Height = 0;
        Player->GetViewportSize(Width, Height);
        if (Width > 0 && Height > 0)
        {
            Camera.aspectRatio = static_cast<float>(Width) / static_cast<float>(Height);
        }
    }
    In.hasPad = true;
    In.padWalkUpDown = PedPad.GetPedWalkUpDown();
    In.padWalkLeftRight = PedPad.GetPedWalkLeftRight();
    // CTaskSimpleFight::m_aComboData[12] (the pistol whip): its hit times and anim group.
    const sa::MeleeCombo& Whip = MeleeTable.combos[12];
    In.pistolWhipTime = {Whip.fireTime[0], Whip.fireTime[1]};
    In.pistolWhipAnimGroup = Whip.animGroup;
    return In;
}

bool ASaBootstrapGameMode::PedGunMoves() const
{
    // CTaskSimplePlayerOnFoot::ProcessPed: a gun task whose weapon does not aim with the arm
    // runs PlayerControlZeldaWeapon instead of PlayerControlZelda.
    return PedGunTask && PedGunTask->weaponInfo && !PedGunTask->weaponInfo->Has(sa::weapon_flag::AimWithArm);
}

void ASaBootstrapGameMode::UpdatePedMeleeTarget(bool OnFoot)
{
    // The same part of CTaskSimplePlayerOnFoot::ProcessPlayerWeapon as the guns', after the melee
    // branch (sa::ProcessPlayerGun's melee case); the fight task is UpdatePedFight's.
    if (!OnFoot || PedIntelligence->Dying())
    {
        PedMouseTarget.ped = -1;
        PedWeaponSlots.playerFlags &= ~8u;
        return;
    }
    sa::UseGunPed Ped{PedPhysics, PedWeaponSlots, PedIkState, PedClump};
    Ped.weaponSkill = PedWeaponOwner(PedWeaponSlots.Active().type).skill;
    sa::UseGunInputs In = PedGunInputs();
    if (PedCameraMode != 53)
    {
        // The follow camera as its last step left it: Compute3rdPersonMouseTarget's melee line
        // starts at the active camera's source along its front.
        sa::Vector3 Front;
        In.camera.activeSource = StepCameraPosition(&Front);
        In.camera.activeFront = In.camera.cam0Front = Front;
    }
    FSaPedGunHost Host(*this);
    sa::PlayerGunInputs Buttons;
    Buttons.padTarget = PedPad.GetTarget();
    Buttons.using1stPersonWeaponMode = false; // no melee weapon has a first-person camera
    std::unique_ptr<sa::UseGunTask> NoTask;
    const sa::PlayerGunOutputs Out = sa::ProcessPlayerGun(Ped, NoTask, Buttons, In, Host);
    if (Out.computeMouseTarget)
    {
        ComputePedMouseTarget(In.camera, PedWeaponSlots.Active().type, Ped.weaponSkill);
    }
    if (Out.clear3rdPersonMouseTarget)
    {
        PedMouseTarget.ped = -1;
    }
}

void ASaBootstrapGameMode::UpdatePedGun(bool OnFoot)
{
    PedAimModeWanted = false;
    sa::PlayerPedState& Control = PedPlayer.State();
    PedPhysics.currentRotation = Control.currentRotation;
    PedPhysics.aimingRotation = Control.aimingRotation;
    PedPhysics.moveState = static_cast<std::int32_t>(Control.moveState);
    // CPed::PreRender ran for the drawn ped: the bones are those of the last skinned pose.
    PedPhysics.pedFlags[2] |= sa::gun_ped_flag::CalledPreRender;
    const sa::Weapon& Active = PedWeaponSlots.Active();
    sa::UseGunPed Ped{PedPhysics, PedWeaponSlots, PedIkState, PedClump};
    Ped.animGroup = PedAnimGroup;
    Ped.weaponSkill = PedWeaponOwner(Active.type).skill;
    if (Active.type!=LastLoggedWeaponType || Ped.weaponSkill!=LastLoggedWeaponSkill)
    {
        const sa::WeaponInfo* Current=WeaponTable.Get(Active.type,Ped.weaponSkill);
        const int32 Stat=sa::WeaponInfoTable::SkillStatIndex(Active.type);
        UE_LOG(LogSaWeapons,Display,TEXT("Stats: weapon=%d skill=%hs stat=%.3f accuracy=%.4f time=%u."),
            Active.type,Ped.weaponSkill==0 ? "poor":Ped.weaponSkill==1 ? "gangster":"hitman",
            Stat>=0 ? PlayerStats.GetStatValue(static_cast<std::uint16_t>(Stat)):0.f,
            Current ? Current->accuracy:0.f,Timer.State().timeInMilliseconds);
        LastLoggedWeaponType=Active.type; LastLoggedWeaponSkill=Ped.weaponSkill;
    }
    Ped.swimmingMoveState = PedSwimMoveState;
    Ped.moveBlendRatio = Control.moveBlendRatio;
    Ped.lookPitch = PedLookPitch;
    const sa::UseGunInputs In = PedGunInputs();
    if (const sa::WeaponInfo* Info = WeaponTable.Get(Active.type, Ped.weaponSkill);
        Info && Info->fire != sa::WeaponFire::Melee && !EnsurePedAnimGroup(Info->animGroup))
    {
        return; // without its clips the task cannot run (the exe streams them with the model)
    }
    FSaPedGunHost Host(*this);
    if (OnFoot && !PedIntelligence->Dying())
    {
        // CTaskSimplePlayerOnFoot::ProcessPlayerWeapon for the guns (docs/notes/weapons.ru.md).
        sa::PlayerGunInputs Buttons;
        // CPad::GetWeapon(player) and GetWeapon(nullptr) (0x540180): with the gun task running
        // (targeting), left shoulder 1 (Tab) fires as well as the fire button.
        Buttons.padWeapon = PedPad.GetWeapon(PlayerWeaponPed()) != 0;
        Buttons.padWeaponNoPed = PedPad.GetWeapon(sa::PadInput::WeaponPed{}) != 0;
        Buttons.padTarget = PedPad.GetTarget();
        Buttons.padWalkUpDown = In.padWalkUpDown;
        Buttons.padWalkLeftRight = In.padWalkLeftRight;
        Buttons.activeCameraMode = PedCameraMode;
        // CCamera::Using1stPersonWeaponMode (0x50BFF0): m_PlayerWeaponMode 7, 34, 8, 51, 45, 46 or 65.
        Buttons.using1stPersonWeaponMode = PedFirstPersonMode == 7 || PedFirstPersonMode == 34 || PedFirstPersonMode == 8 ||
            PedFirstPersonMode == 51 || PedFirstPersonMode == 45 || PedFirstPersonMode == 46 || PedFirstPersonMode == 65;
        Buttons.activeCameraFront = PedCameraForward;
        Buttons.timeInMilliseconds = Timer.State().timeInMilliseconds;
        const bool Had = PedGunTask != nullptr;
        const sa::PlayerGunOutputs Out = sa::ProcessPlayerGun(Ped, PedGunTask, Buttons, In, Host);
        if (Out.cameraFire)
        {
            FirePedCamera(Out.cameraFireOrigin); // 0x6866F4: the camera fires without a gun task
        }
        PedAimModeWanted = Out.setAimWeaponMode;
        if (Out.computeMouseTarget)
        {
            // CPlayerPed::Compute3rdPersonMouseTarget (SaBootstrapMouseTarget.cpp).
            ComputePedMouseTarget(In.camera, Active.type, Ped.weaponSkill);
        }
        if (Out.clear3rdPersonMouseTarget)
        {
            PedMouseTarget.ped = -1; // CPlayerPed::Clear3rdPersonMouseTarget (0x6870ED)
        }
        if (!Had && PedGunTask)
        {
            UE_LOG(LogSaWeapons, Display, TEXT("Weapons: gun task starts, command %d, %hs."), Out.createCommand,
                sa::WeaponInfoTable::WeaponName(Active.type));
        }
    }
    if (PedGunTask)
    {
        // CTaskManager::ManageTasks: the secondary attack task, deleted when it finishes.
        const std::int8_t Last = PedGunTask->lastCommand;
        if (PedGunTask->ProcessPed(Ped, In, Host))
        {
            PedGunTask.reset();
            UE_LOG(LogSaWeapons, Display, TEXT("Weapons: gun task ends."));
        }
        else if (PedGunTask->lastCommand != Last)
        {
            UE_LOG(LogSaWeapons, Display, TEXT("Weapons: gun command %d -> %d, clip %d of group %d."), Last,
                PedGunTask->lastCommand, PedGunTask->anim ? PedGunTask->anim->animId : -1,
                PedGunTask->anim ? PedGunTask->anim->groupId : -1);
        }
    }
    PedSwimMoveState = Ped.swimmingMoveState;
    PedLookPitch = Ped.lookPitch;
    Control.moveBlendRatio = Ped.moveBlendRatio;
    Control.aimingRotation = PedPhysics.aimingRotation;
    Control.moveState = static_cast<sa::PedMoveState>(PedPhysics.moveState);
}

void ASaBootstrapGameMode::ProcessPedArmTasks()
{
    // CTaskSimpleIKManager::ProcessPed (0x6338E0): each slot's task, deleted when it is over.
    // bHasBeenRendered: the ped is drawn every frame here.
    for (std::unique_ptr<sa::IkPointArmTask>& Task : PedArmTasks)
    {
        if (Task && Task->ProcessPed(PedClump, true, true, Timer.State().timeInMilliseconds, Timer.State().timeStep, Rate))
        {
            Task.reset();
        }
    }
}

sa::AnimRwMatrix ASaBootstrapGameMode::PedClumpBoneMatrix(int32 BoneId) const
{
    // CPed::UpdateRpHAnim on the clump's frames as they are now: the bone's matrix in the world
    // (rows right, up, at, pos).
    int32 Frame = INDEX_NONE;
    for (int32 I = 0; I < static_cast<int32>(PedClump.frames.size()); ++I)
    {
        if (PedClump.frames[I].boneId == BoneId)
        {
            Frame = I;
        }
    }
    FTransform Global = FTransform::Identity;
    for (int32 I = Frame; I != INDEX_NONE && PedFrameParent.IsValidIndex(I); I = PedFrameParent[I])
    {
        const sa::AnimBlendFrame& Bone = PedClump.frames[I];
        Global = Global * FTransform(FQuat(Bone.rotation.x, Bone.rotation.y, Bone.rotation.z, Bone.rotation.w),
            FVector(Bone.translation.x, Bone.translation.y, Bone.translation.z));
    }
    const FVector Zero = PedLocalToWorld(FVector::ZeroVector);
    const auto Row = [&](const FVector& Axis)
    {
        const FVector V = PedLocalToWorld(Global.TransformVectorNoScale(Axis)) - Zero;
        return sa::Vector3{static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z)};
    };
    const FVector P = PedLocalToWorld(Global.GetTranslation());
    sa::AnimRwMatrix Matrix;
    Matrix.right = Row(FVector::XAxisVector);
    Matrix.up = Row(FVector::YAxisVector);
    Matrix.at = Row(FVector::ZAxisVector);
    Matrix.pos = {static_cast<float>(P.X), static_cast<float>(P.Y), static_cast<float>(P.Z)};
    return Matrix;
}

void ASaBootstrapGameMode::UpdatePedArmChains()
{
    // IKChainManager_c::Update (CWorld::Process, after the peds): the right arm's chain, then the
    // left's, each from the matrices of the frames as the animation and the chain before left them.
    for (int32 Arm = 0; Arm < 2; ++Arm)
    {
        sa::IkPointArmTask* Task = PedArmTasks[Arm].get();
        if (!Task || !Task->chain)
        {
            continue;
        }
        sa::IkChainTarget Target;
        if (PedArmTargetsSelf[Arm])
        {
            // The ped itself: its clump frame's matrix and CPed::GetBonePosition of the offset bone.
            const sa::Matrix& M = PedPhysics.matrix;
            Target.entity = Target.hasMatrix = true;
            Target.matrix.right = M.right;
            Target.matrix.up = M.forward;
            Target.matrix.at = M.up;
            Target.matrix.pos = M.position;
            Target.bonePosition = PedClumpBoneMatrix(Task->chain->offsetBone).pos;
        }
        Task->chain->Update(PedClump, PedClumpBoneMatrix(Task->chain->pivotBone), Target);
    }
}

void ASaBootstrapGameMode::PedGunAfterPose()
{
    // CTaskSimpleUseGun::SetPedPosition: the step's shots, with the bones of the new pose.
    if (!PedGunTask || !WeaponsLoaded)
    {
        return;
    }
    const sa::Weapon& Active = PedWeaponSlots.Active();
    sa::UseGunPed Ped{PedPhysics, PedWeaponSlots, PedIkState, PedClump};
    Ped.animGroup = PedAnimGroup;
    Ped.weaponSkill = PedWeaponOwner(Active.type).skill;
    FSaPedGunHost Host(*this);
    PedGunTask->SetPedPosition(Ped, PedGunInputs(), Host);
}

void ASaBootstrapGameMode::AbortPedGun()
{
    // The task's MakeAbortable(ABORT_PRIORITY_IMMEDIATE), then the task manager deletes it.
    if (!PedGunTask)
    {
        return;
    }
    sa::UseGunPed Ped{PedPhysics, PedWeaponSlots, PedIkState, PedClump};
    Ped.animGroup = PedAnimGroup;
    Ped.weaponSkill = PedWeaponOwner(PedWeaponSlots.Active().type).skill;
    Ped.moveBlendRatio = PedPlayer.State().moveBlendRatio;
    FSaPedGunHost Host(*this);
    PedGunTask->MakeAbortable(Ped, PedGunInputs(), Host, 2);
    PedGunTask.reset();
    // CTaskSimpleIKManager::MakeAbortable(ABORT_PRIORITY_IMMEDIATE) deletes its tasks.
    if (PedLookAt)
    {
        PedLookAt->Clear();
    }
    PedArmTasks[0].reset();
    PedArmTasks[1].reset();
    PedAimModeWanted = false;
    PedWeaponSlots.playerFlags &= ~8u;
}

void ASaBootstrapGameMode::PedWeaponAudio(const sa::WeaponEvents& Events)
{
    // CWeapon::Fire and Update add their events to the owner's CAEPedWeaponAudioEntity
    // (CPed +0x394): 0x91 after a shot, 0x92 / 0x93 at the reload clip's sound times.
    const std::int32_t Type = PedWeaponSlots.Active().type;
    if (Events.said >= 0 && Audio)
    {
        // CWeapon::Fire (0x74281A): the player's CPed::Say(CTX_GLOBAL_SHOOT, 200) at a ped target.
        Audio->PlayerSay(static_cast<std::int16_t>(Events.said), 200);
    }
    for (const std::int32_t Event : Events.audio)
    {
        FString Detail;
        const bool Played = Audio && Audio->PlayerWeaponAudio(Type, Event, &Detail);
        if (Event == sa::weapon_audio::Fire)
        {
            UE_LOG(LogSaWeapons, Display, TEXT("Weapons: audio event 0x%X of %hs%s."), Event,
                sa::WeaponInfoTable::WeaponName(Type),
                Played ? TEXT(", gun sounds requested") : TEXT(" (the audio engine is off)"));
        }
        else
        {
            // CAEWeaponAudioEntity::WeaponReload (0x503690).
            const FString Text = Played ? Detail + TEXT(" requested")
                : Detail.IsEmpty() ? FString(TEXT("the audio engine is off")) : Detail;
            UE_LOG(LogSaWeapons, Display, TEXT("Weapons: reload sound 0x%X of %hs: %s."), Event,
                sa::WeaponInfoTable::WeaponName(Type), *Text);
        }
    }
}

bool ASaBootstrapGameMode::PedAimWanted() const
{
    // CTaskSimplePlayerOnFoot::ProcessPlayerWeapon asked for MODE_AIMWEAPON this step.
    return PedAimModeWanted;
}

sa::AimWeaponPed ASaBootstrapGameMode::PedAimPed() const
{
    // Process_AimWeapon reads the gun task's weapon info; without the task,
    // GetWeaponInfo(type, std).
    sa::AimWeaponPed Aim;
    const sa::Weapon& Active = PedWeaponSlots.Active();
    const sa::WeaponInfo* Info = PedGunTask && PedGunTask->weaponInfo ? PedGunTask->weaponInfo : WeaponTable.Get(Active.type);
    // The ped's right as CCamera::Process finds it: in the executable CWorld::Process runs every
    // frame before the camera, and CPed::UpdatePosition (0x5E1B10) turns a standing (or swimming)
    // ped's matrix to m_fCurrentRotation. The aim camera itself sets the heading to H and
    // m_fCurrentRotation to H - 0.05 (0x522C11), so the camera always reads H - 0.05. The world
    // here steps at 30 Hz: between steps the matrix still holds the camera's own H, on a step it
    // holds H - 0.05, and the camera's side offset (0x521D9C) jumped by ~6 mm on every step, the
    // shake of a strafing CJ (bug 49). The camera reads the matrix this frame's world would leave.
    {
        sa::Matrix World = PedPhysics.matrix;
        if ((PedPhysics.pedFlags[0] & sa::PedFlag::kIsStanding) != 0 || PedPhysics.swimming)
        {
            sa::SetRotateZOnly(World, PedPhysics.currentRotation);
        }
        Aim.right = World.right;
    }
    Aim.weaponType = Active.type;
    Aim.meleeFire = !Info || Info->fire == sa::WeaponFire::Melee;
    Aim.aimWithArm = Info && Info->Has(2);
    Aim.meleeWeapon = Active.IsTypeMelee(WeaponTable);
    Aim.newHairCut = false;   // the bootstrap CJ's clothes have no new haircut
    Aim.isDucking = (PedPhysics.pedFlags[0] & sa::gun_ped_flag::Ducking) != 0;
    Aim.fighting = PedFightTask != nullptr;
    return Aim;
}

FTransform ASaBootstrapGameMode::PedStepFrame(int32 BoneId) const
{
    // The bone's global matrix in the ped's frame at the end of the last step.
    int32 Frame = INDEX_NONE;
    for (int32 I = 0; I < static_cast<int32>(PedClump.frames.size()); ++I)
    {
        if (PedClump.frames[I].boneId == BoneId)
        {
            Frame = I;
        }
    }
    FTransform Global = FTransform::Identity;
    for (int32 I = Frame; I != INDEX_NONE && PedPoseCurrent.Rotations.IsValidIndex(I); I = PedFrameParent[I])
    {
        Global = Global * FTransform(PedPoseCurrent.Rotations[I], PedPoseCurrent.Translations[I]);
    }
    return Global;
}

void ASaBootstrapGameMode::FirePedWeapon(const sa::Vector3& Origin, const sa::Vector3& Barrel)
{
    // CTaskSimpleUseGun::FireGun's CWeapon::Fire(ped, &origin, &barrel, nullptr, nullptr, nullptr).
    sa::Weapon& Active = PedWeaponSlots.Active();
    const sa::WeaponInfo* Std = WeaponTable.Get(Active.type);
    const std::int32_t Skill = PedWeaponOwner(Active.type).skill;
    const sa::WeaponInfo* Info = WeaponTable.Get(Active.type, Skill);
    if (Std && Std->fire == sa::WeaponFire::AreaEffect)
    {
        FirePedAreaEffect(Origin, Barrel); // SaBootstrapWeaponEffects.cpp
        return;
    }
    // The camera (WEAPON_FIRE_CAMERA) goes through CWeapon::Fire to TakePhotograph.
    if (!Std || !Info || (Std->fire != sa::WeaponFire::InstantHit && Std->fire != sa::WeaponFire::Camera))
    {
        return; // the gun task's FireProjectile (rockets) and the first-person paths are not ported
    }
    const uint32 Now = Timer.State().timeInMilliseconds;
    const sa::Matrix& M = PedPhysics.matrix;
    sa::ShotShooter Shooter;
    Shooter.id = -100;
    Shooter.forward = M.forward;
    Shooter.weaponAccuracy = Info->Has(sa::weapon_flag::CanAim) ? 95 : 100; // ProcessPlayerWeapon
    Shooter.pedType = 0;
    Shooter.hasPlayerData = true;
    Shooter.ducking = (PedPhysics.pedFlags[0] & sa::gun_ped_flag::Ducking) != 0;
    if (PedGunTask && PedGunTask->skipAim)
    {
        // The shot follows ped node 6's bone (BONE_R_HAND): its matrix rows right, up, at, pos.
        const FTransform Hand = PedStepFrame(kBoneRightHand);
        const FVector Zero = PedLocalToWorld(FVector::ZeroVector);
        const auto Row = [&](const FVector& Axis)
        {
            const FVector V = PedLocalToWorld(Hand.TransformVectorNoScale(Axis)) - Zero;
            return sa::Vector3{static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z)};
        };
        const FVector P = PedLocalToWorld(Hand.GetTranslation());
        Shooter.useGunSkipAim = true;
        Shooter.skipAimBone.right = Row(FVector::XAxisVector);
        Shooter.skipAimBone.forward = Row(FVector::YAxisVector);
        Shooter.skipAimBone.up = Row(FVector::ZAxisVector);
        Shooter.skipAimBone.position = {static_cast<float>(P.X), static_cast<float>(P.Y), static_cast<float>(P.Z)};
    }
    const sa::ShotCamera Camera = PedGunInputs().camera;
    FShotWorld World(Collision, Random, *this);
    sa::InstantHitResult Shot;
    FPlayerFirePaths Paths;
    Paths.Mode = PedCameraMode;
    Paths.WeaponMode = PedFirstPersonMode;
    bool bSniper = false;
    Paths.SniperShot = [&]()
    {
        bSniper = true;
        return FirePedSniper(Active.type, static_cast<std::int16_t>(Std->damage));
    };
    bool bPhoto = false;
    Paths.Photo = [&]()
    {
        bPhoto = true;
        return TakePedPhotograph(); // SaBootstrapPhoto.cpp
    };
    bool bInstantHit = false;
    Paths.Instant = [&]()
    {
        bInstantHit = true;
        Shot = sa::FireInstantHit(*Info, Active.type, Shooter, PedWeaponSlots.attackButtonCounter, Origin, Barrel, nullptr,
            nullptr, false, Camera, Now, World);
        return true;
    };
    sa::WeaponEvents Events;
    const sa::WeaponClock ShotClock{Now, Timer.State().previousTimeInMilliseconds};
    sa::WeaponFireTarget Target;
    Target.attackButtonCounter = PedWeaponSlots.attackButtonCounter;
    Target.infiniteAmmoCheat = CheatActive(sa::cheat::InfiniteAmmo);
    if (!Active.Fire(WeaponTable, PedWeaponOwner(Active.type), ShotClock, Paths, Target, Events))
    {
        return;
    }
    if (bPhoto)
    {
        PedWeaponAudio(Events);
        UE_LOG(LogSaWeapons, Display, TEXT("Weapons: photograph taken, film %u."), Active.totalAmmo);
        return;
    }
    if (bSniper)
    {
        // The bullet flies from the next CBulletInfo::Update on; the muzzle's light and smoke
        // belong to FireInstantHit and are not part of FireSniper.
        PedWeaponAudio(Events);
        if (Events.statIncrement >= 0) IncrementPlayerStat(Events.statIncrement, 1.f);
        PedHadShot = true;
        PedLastShotMs = Now;
        UE_LOG(LogSaWeapons, Display, TEXT("Weapons: %hs fired from the scope, clip %u, ammo %u."),
            sa::WeaponInfoTable::WeaponName(Active.type), Active.ammoInClip, Active.totalAmmo);
        return;
    }
    if (Shot.recoilChanged)
    {
        PedWeaponSlots.attackButtonCounter = Shot.recoil;
    }
    // FireInstantHit's CheckForShootingVehicleOccupant: a head of a traffic car's ped on the line.
    ShotHitsVehicleOccupant(Shot);
    PedWeaponAudio(Events);
    if (Events.statIncrement>=0) IncrementPlayerStat(Events.statIncrement,1.f);
    // FireInstantHit's CEventGunShot for the peds around.
    PedGunShotEvent(Shot.shotStart, Shot.shotEnd, Shot.silenced);
    NoteAimShot(Shot.lineStart, Shot.lineEnd);
    UE_LOG(LogSaWeapons, Display, TEXT("Weapons: shot time=%u duck=%d deltaMs=%u skill=%d accuracy=%.4f."), Now,
        (PedPhysics.pedFlags[0] & sa::gun_ped_flag::Ducking) != 0, PedHadShot ? Now - PedLastShotMs : 0u,Skill,Info->accuracy);
    PedHadShot = true;
    PedLastShotMs = Now;
    UE_LOG(LogSaWeapons, Display,
        TEXT("Weapons: %hs shot, clip %u, ammo %u, muzzle %.2f, %.2f, %.2f, line %.2f, %.2f, %.2f -> %.2f, %.2f, %.2f, hit %d (kind %d) at %.2f, %.2f, %.2f."),
        sa::WeaponInfoTable::WeaponName(Active.type), Active.ammoInClip, Active.totalAmmo, Barrel.x, Barrel.y, Barrel.z,
        Shot.lineStart.x, Shot.lineStart.y, Shot.lineStart.z, Shot.lineEnd.x, Shot.lineEnd.y, Shot.lineEnd.z, Shot.hit.id,
        static_cast<int32>(Shot.hit.kind), Shot.point.point.x, Shot.point.point.y, Shot.point.point.z);
    if (bInstantHit)
    {
        // FireInstantHit with muzzle set (CWeapon::Fire's last argument): the light and
        // Fx_c::TriggerGunshot before DoBulletImpact.
        WeaponGunshotFx(Active.type, *Info, Barrel, sa::Vector3{Shot.lineEnd.x - Shot.lineStart.x,
            Shot.lineEnd.y - Shot.lineStart.y, Shot.lineEnd.z - Shot.lineStart.z});
    }
    BulletImpactOfShot(Active.type, *Info, Shot);
}

void ASaBootstrapGameMode::FireDriveByLine(std::int32_t Type, const sa::WeaponInfo& Info, const sa::Vector3& Start,
    const sa::Vector3& End)
{
    // FireInstantHitFromCar2 (0x73CBA0): CCrime::ReportCrime, CEventGunShot (firer: the driver),
    // CInterestingEvents, the point light, CBirds and CShadows, then ProcessLineOfSight with
    // pIgnoreEntity = the vehicle and DoBulletImpact(driver, hit, start, end, point, 0).
    static TSaPerRun<bool> bLogged;
    if (!bLogged)
    {
        bLogged = true;
        UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: FireInstantHitFromCar2's CCrime::ReportCrime, CInterestingEvents, point light, "
            "CBirds::HandleGunShot and CShadows::GunShotSetsOilOnFire are not ported."));
    }
    PedGunShotEvent(Start, End, Type == 23 || Type == 41); // silenced pistol, teargas
    FShotWorld World(Collision, Random, *this);
    sa::InstantHitResult Shot;
    Shot.lineTested = true;
    Shot.lineStart = Start;
    Shot.lineEnd = End;
    Shot.shotStart = Start;
    Shot.shotEnd = End;
    Shot.impactStart = Start;
    Shot.impactEnd = End;
    sa::ShotEntity Hit;
    sa::ColPoint Point;
    // The player's car is in no list ShotHitsVehiclesAndPeds walks: kShotVehicleId stands for it.
    if (World.ProcessLineOfSight(Start, End, Point, Hit, kShotVehicleId, false, false))
    {
        Shot.hit = Hit;
    }
    Shot.point = Point;
    UE_LOG(LogSaWeapons, Display, TEXT("Weapons: drive-by line %.2f, %.2f, %.2f -> %.2f, %.2f, %.2f, hit %d (kind %d)."),
        Start.x, Start.y, Start.z, End.x, End.y, End.z, Shot.hit.id, static_cast<int32>(Shot.hit.kind));
    BulletImpactOfShot(Type, Info, Shot);
}

void ASaBootstrapGameMode::FireGangDriveByShot(const sa::Vector3& Muzzle, const sa::Vector3& Origin,
    const sa::ShotCamera& Camera)
{
    // CTaskSimpleGangDriveBy::FireGun's CWeapon::Fire(ped, &muzzle, &muzzle, nullptr, nullptr,
    // &origin): FireInstantHit starts the line and the gun-shot events at origin, where the line
    // leaves the car's bounding box, and DoBulletImpact at the muzzle. The task runs for
    // instant-hit weapons only.
    sa::Weapon& Active = PedWeaponSlots.Active();
    const sa::WeaponInfo* Std = WeaponTable.Get(Active.type);
    const sa::WeaponInfo* Info = WeaponTable.Get(Active.type, PedWeaponOwner(Active.type).skill);
    if (!Std || !Info || Std->fire != sa::WeaponFire::InstantHit)
    {
        return;
    }
    const uint32 Now = Timer.State().timeInMilliseconds;
    sa::ShotShooter Shooter;
    Shooter.id = -100;
    Shooter.forward = PedPhysics.matrix.forward;
    Shooter.weaponAccuracy = Info->Has(sa::weapon_flag::CanAim) ? 95 : 100; // ProcessPlayerWeapon
    Shooter.pedType = 0;
    Shooter.hasPlayerData = true;
    // bInVehicle: the player's car is in no list the shot walks, so it needs no ignore id.
    Shooter.inVehicle = true;
    Shooter.gunPointedSuccessfully = (PedIkState.flags & 1) != 0;
    FShotWorld World(Collision, Random, *this);
    sa::InstantHitResult Shot;
    FPlayerFirePaths Paths;
    Paths.Mode = Camera.activeMode;
    Paths.SniperShot = [] { return false; };
    Paths.Photo = [] { return false; };
    Paths.Instant = [&]()
    {
        Shot = sa::FireInstantHit(*Info, Active.type, Shooter, PedWeaponSlots.attackButtonCounter, Origin, Muzzle, nullptr,
            nullptr, false, Camera, Now, World);
        return true;
    };
    sa::WeaponEvents Events;
    const sa::WeaponClock ShotClock{Now, Timer.State().previousTimeInMilliseconds};
    sa::WeaponFireTarget Target;
    Target.attackButtonCounter = PedWeaponSlots.attackButtonCounter;
    Target.infiniteAmmoCheat = CheatActive(sa::cheat::InfiniteAmmo);
    if (!Active.Fire(WeaponTable, PedWeaponOwner(Active.type), ShotClock, Paths, Target, Events))
    {
        return;
    }
    if (Shot.recoilChanged)
    {
        PedWeaponSlots.attackButtonCounter = Shot.recoil;
    }
    ShotHitsVehicleOccupant(Shot);
    PedWeaponAudio(Events);
    if (Events.statIncrement >= 0) IncrementPlayerStat(Events.statIncrement, 1.f);
    PedGunShotEvent(Shot.shotStart, Shot.shotEnd, Shot.silenced);
    UE_LOG(LogSaWeapons, Display,
        TEXT("Weapons: gang drive-by %hs shot, clip %u, ammo %u, line %.2f, %.2f, %.2f -> %.2f, %.2f, %.2f, hit %d (kind %d)."),
        sa::WeaponInfoTable::WeaponName(Active.type), Active.ammoInClip, Active.totalAmmo, Shot.lineStart.x,
        Shot.lineStart.y, Shot.lineStart.z, Shot.lineEnd.x, Shot.lineEnd.y, Shot.lineEnd.z, Shot.hit.id,
        static_cast<int32>(Shot.hit.kind));
    WeaponGunshotFx(Active.type, *Info, Muzzle, sa::Vector3{Shot.lineEnd.x - Shot.lineStart.x,
        Shot.lineEnd.y - Shot.lineStart.y, Shot.lineEnd.z - Shot.lineStart.z});
    BulletImpactOfShot(Active.type, *Info, Shot);
}

bool ASaBootstrapGameMode::FireNpcShot(FNpcShot& Npc, const sa::Vector3& Muzzle, const sa::Vector3& Origin)
{
    // CTaskSimpleGangDriveBy::FireGun's CWeapon::Fire(ped, &muzzle, &muzzle, target, targetPos,
    // &origin) (0x742300) for a script ped: FireInstantHit(ped, muzzle, muzzle, target,
    // targetPos, &origin, 0, 1) for the instant-hit weapons; the line and the gun-shot events
    // start at origin, DoBulletImpact at the muzzle.
    if (!Npc.Weapon)
    {
        return false;
    }
    sa::Weapon& Active = *Npc.Weapon;
    const sa::WeaponInfo* Std = WeaponTable.Get(Active.type);
    const sa::WeaponInfo* Info = WeaponTable.Get(Active.type, Npc.Owner.skill);
    if (!Std || !Info || Std->fire != sa::WeaponFire::InstantHit)
    {
        return false;
    }
    const uint32 Now = Timer.State().timeInMilliseconds;
    FShotWorld World(Collision, Random, *this);
    sa::InstantHitResult Shot;
    const sa::ShotCamera Camera; // read only for a player shooter
    FPlayerFirePaths Paths;
    Paths.Mode = 0;
    Paths.SniperShot = [] { return false; };
    Paths.Photo = [] { return false; };
    Paths.Instant = [&]()
    {
        // The player's ped and vehicle are in the line test of a shot that is not his.
        TGuardValue<bool> ByNpc(bShotByNpc, true);
        Shot = sa::FireInstantHit(*Info, Active.type, Npc.Shooter, 0.f, Origin, Muzzle,
            Npc.Target.id != -1 ? &Npc.Target : nullptr, Npc.HasTargetPos ? &Npc.TargetPos : nullptr, false, Camera, Now,
            World);
        return true;
    };
    sa::WeaponEvents Events;
    const sa::WeaponClock ShotClock{Now, Timer.State().previousTimeInMilliseconds};
    sa::WeaponFireTarget Target;
    Target.entity = Npc.Target.id != -1;
    Target.entityIsPed = Npc.Target.kind == sa::ShotEntityKind::Ped;
    Target.position = Npc.HasTargetPos;
    // CCheat's infinite ammo (0x969178) is read for every shooter (0x7428A3).
    Target.infiniteAmmoCheat = CheatActive(sa::cheat::InfiniteAmmo);
    if (!Active.Fire(WeaponTable, Npc.Owner, ShotClock, Paths, Target, Events))
    {
        return false;
    }
    static TSaPerRun<bool> bLogged;
    if (!bLogged)
    {
        bLogged = true;
        UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: a script ped's shot: the CEventGunShot for the peds around and "
            "CBirds::HandleGunShot are not ported; the weapon model is not drawn in its hand."));
    }
    // CWeapon::Fire's events to the shooter's own CAEPedWeaponAudioEntity (bug 319): the gun
    // sound at the shooter, the reload sounds of CWeapon::Update.
    for (const std::int32_t Event : Events.audio)
    {
        FString Detail;
        const bool Played = Audio && Audio->PedWeaponAudio(Npc.Firer.id, Npc.Matrix.position, Active.type, Event, &Detail);
        UE_LOG(LogSaWeapons, Display, TEXT("Weapons: script ped %d's audio event 0x%X of %hs%s."), Npc.Name, Event,
            sa::WeaponInfoTable::WeaponName(Active.type),
            Played ? (Event == sa::weapon_audio::Fire ? TEXT(", gun sounds requested") : *(TEXT(": ") + Detail + TEXT(" requested")))
                   : (Audio && Audio->Initialised() ? *(TEXT(": ") + Detail) : TEXT(" (the audio engine is off)")));
    }
    UE_LOG(LogSaWeapons, Display,
        TEXT("Weapons: script ped %d's %hs shot, clip %u, ammo %u, line %.2f, %.2f, %.2f -> %.2f, %.2f, %.2f, hit %d (kind %d)%s."),
        Npc.Name, sa::WeaponInfoTable::WeaponName(Active.type), Active.ammoInClip, Active.totalAmmo, Shot.lineStart.x,
        Shot.lineStart.y, Shot.lineStart.z, Shot.lineEnd.x, Shot.lineEnd.y, Shot.lineEnd.z, Shot.hit.id,
        static_cast<int32>(Shot.hit.kind), Shot.lineTested ? TEXT("") : TEXT(", no line (gun not pointed)"));
    if (Shot.lineTested)
    {
        WeaponGunshotFx(Active.type, *Info, Muzzle, sa::Vector3{Shot.lineEnd.x - Shot.lineStart.x,
            Shot.lineEnd.y - Shot.lineStart.y, Shot.lineEnd.z - Shot.lineStart.z}, &Npc.Matrix, Npc.Firer.id);
    }
    {
        TGuardValue<bool> ByNpc(bShotByNpc, true);
        BulletImpactOfShot(Active.type, *Info, Shot, &Npc);
    }
    return true;
}

void ASaBootstrapGameMode::BulletImpactOfShot(std::int32_t Type, const sa::WeaponInfo& Info, const sa::InstantHitResult& Shot,
    const FNpcShot* NpcFirer)
{
    // FireInstantHit's DoBulletImpact(firer, hit entity, muzzle, end, point, 0).
    sa::ImpactEntity Firer;
    Firer.id = -100;
    Firer.type = 3;
    Firer.status = 0; // STATUS_PLAYER
    Firer.position = PedPhysics.matrix.position;
    Firer.pedType = 0;
    Firer.isPlayer = true;
    Firer.hasPlayerData = true;
    if (NpcFirer)
    {
        Firer = NpcFirer->Firer;
    }
    // A script ped's bullet on the player's ped (only in the lists of a shot that is not his).
    const bool bPlayerVictim = NpcFirer && Shot.hit.kind == sa::ShotEntityKind::Ped && Shot.hit.id == PedPhysics.worldId;
    sa::ImpactEntity Victim;
    Victim.id = Shot.hit.id;
    Victim.position = Shot.hit.position;
    switch (Shot.hit.kind)
    {
    case sa::ShotEntityKind::Building: Victim.type = 1; break;
    case sa::ShotEntityKind::Vehicle: Victim.type = 2; break;
    case sa::ShotEntityKind::Ped: Victim.type = 3; break;
    case sa::ShotEntityKind::Object: Victim.type = 4; break;
    default: Victim.type = 5; break; // a dummy: DoBulletImpact's switch has no case for it
    }
    ASaVehicle* const Car = Victim.type == 2 ? ShotVehicle(Shot.hit.id) : nullptr;
    FAmbientPedPhysics* AmbientVictim = nullptr;
    if (Victim.type == 3 && Streamed)
    {
        const int32* Id = Streamed->AmbientPedWorldIds.Find(Shot.hit.id);
        TUniquePtr<FStreamedState::FAmbientPed>* Found = Id ? Streamed->AmbientPeds.Find(*Id) : nullptr;
        AmbientVictim = Found && *Found ? (*Found)->Physics.Get() : nullptr;
    }
    if (Car)
    {
        // m_nStatus as SyncPedVehicles keeps it (the parked car: STATUS_ABANDONED, 4).
        const sa::VehiclePhysicsState& State = Car->Physics();
        Victim.status = Car->GameStatus;
        Victim.health = State.health;
        Victim.mass = State.mass;
        Victim.position = State.matrix.position;
        Victim.modelId = static_cast<std::int16_t>(State.modelId);
        Victim.physicalFlags = State.physicalFlags;
        Victim.canBeDamaged = (State.vehicleFlags & 0x200000) != 0;
        Victim.hasDriver = Car->bHasDriver;
    }
    else if (bPlayerVictim)
    {
        Victim.health = PedPhysics.health;
        Victim.position = PedPhysics.matrix.position;
        Victim.pedType = 0;
        Victim.isPlayer = true;
        Victim.hasPlayerData = true;
        Victim.physicalFlags = PedPhysics.physicalFlags;
        Victim.contactSurfaceBrightness = PedPhysics.contactSurfaceBrightness;
    }
    else if (const FInCarOccupant* InCar = Victim.type == 3 ? InCarOccupants.Find(Shot.hit.id) : nullptr)
    {
        // A traffic car's ped CheckForShootingVehicleOccupant chose.
        Victim.health = InCar->State.health;
        Victim.position = InCar->State.matrix.position;
        Victim.pedType = InCar->State.pedType;
    }
    else if (AmbientVictim)
    {
        // A ped of CPopulation: no player data, not in the player's group, no target of its own.
        const sa::PedPhysicsState& State = AmbientVictim->State;
        Victim.health = State.health;
        Victim.position = State.matrix.position;
        Victim.modelId = static_cast<std::int16_t>(AmbientVictim->Model);
        Victim.physicalFlags = State.physicalFlags;
        Victim.pedType = State.pedType;
        Victim.contactSurfaceBrightness = State.contactSurfaceBrightness;
    }
    else if (Victim.type == 4)
    {
        // CObject's damage fields (object.dat's damage effect and break modes) are not carried
        // by the collision world: a plain movable object (effect 0, not static).
        Victim.health = 1000.f;
        Victim.colDamageMultiplier = 1.f;
    }
    sa::BulletImpactWorld World;
    World.statBulletsFired=PlayerStats.GetStatValue(126);
    World.statBulletsThatHit=PlayerStats.GetStatValue(128);
    World.activeCameraMode = PedCameraMode;
    World.focusPlayerPosition = PedPhysics.matrix.position;
    World.sphereVisible = [](const sa::Vector3&) { return true; };
    // CColLighting::GetCurrentLighting(colPoint.m_nLightingB, 0.5): the brightness of the impact's
    // dust and smoke (it was 0 here, which drew them black).
    World.currentLighting = [this](std::uint8_t Lighting) { return sa::ColLightingCurrent(Lighting, DNBalance); };
    // CAutomobile::BurstTyre(piece, true) of the car hit (SaVehicleTyres.cpp): its stat here,
    // its sound (AE_TYRE_BURST) is not ported.
    World.burstTyre = [this, Car](std::int32_t Piece)
    {
        if (!Car)
        {
            return false;
        }
        const sa::TyreBurst Burst = Car->BurstTyre(static_cast<uint8>(Piece), true, Random);
        if (Burst.burst)
        {
            IncrementPlayerStat(0x81, 1.f); // STAT_TIRES_POPPED_WITH_GUNFIRE
            static TSaPerRun<bool> bLoggedSound;
            if (!bLoggedSound)
            {
                bLoggedSound = true;
                UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: a tyre burst; CAEVehicleAudioEntity's AE_TYRE_BURST is not ported, no sound."));
            }
        }
        return Burst.burst;
    };
    const FInCarOccupant* InCarVictim = Victim.type == 3 ? InCarOccupants.Find(Shot.hit.id) : nullptr;
    const float VictimRotation = bPlayerVictim ? PedPhysics.currentRotation
        : AmbientVictim ? AmbientVictim->State.currentRotation
        : InCarVictim ? std::atan2(-InCarVictim->State.matrix.forward.x, InCarVictim->State.matrix.forward.y) : 0.f;
    World.localDirection = [VictimRotation](float X, float Y)
    {
        // CPed::GetLocalDirection (0x5DEF60): the quarter (0 front, 1 left, 2 back, 3 right).
        float Angle = std::atan2(-X, Y) - VictimRotation + 0.78539819f;
        while (Angle < 0.f)
        {
            Angle += 6.2831855f;
        }
        const std::int32_t Quarter = static_cast<std::int32_t>(Angle * 0.63661975f);
        return Quarter > 3 ? Quarter & 3 : Quarter;
    };
    const std::int32_t VictimId = Shot.hit.id;
    World.damageEvent = [this, Type, VictimId, AmbientVictim, NpcFirer, bPlayerVictim](std::int32_t Damage, std::int32_t Piece,
        std::int32_t Direction)
    {
        if (bPlayerVictim)
        {
            return DamagePlayerFromShot(*NpcFirer, Type, Damage, Piece, Direction);
        }
        if (NpcFirer)
        {
            // CWeapon::GenerateDamageEvent of a script ped's bullet on another ped: the ambient
            // and in-car peds' damage hosts take the player as the creator; not ported.
            static TSaPerRun<bool> bLogged;
            if (!bLogged)
            {
                bLogged = true;
                UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: a script ped's bullet on a ped other than the player: its damage event is not ported."));
            }
            return false;
        }
        if (InCarOccupants.Contains(VictimId))
        {
            return ShootVehicleOccupant(VictimId, Type, Damage, Piece, Direction);
        }
        return AmbientVictim && ShootAmbientPed(VictimId, Type, Damage, Piece, Direction);
    };
    std::vector<sa::ImpactCallRecord> Calls;
    const bool Hit = Shot.hit.id != -1 && Shot.hit.kind != sa::ShotEntityKind::None;
    sa::DoBulletImpact(Info, Type, Firer, Hit ? &Victim : nullptr, Shot.impactStart, Shot.impactEnd, Shot.point, 0,
        World, Calls);
    for (const sa::ImpactCallRecord& Call : Calls)
    {
        if (Call.call == sa::ImpactCall::Trace)
        {
            // CBulletTraces::AddTrace(start, end, weaponType, firer) (SaBootstrapBulletTraces.cpp).
            AddShotTrace(Call.u, Call.v, Firer.isPlayer);
        }
        else if (Call.call==sa::ImpactCall::StatIncrement) IncrementPlayerStat(Call.a,Call.f);
        else if (Call.call==sa::ImpactCall::WeaponHitStat) PlayerStats.UpdateStatsWhenWeaponHit(Call.a);
        else if (Call.call == sa::ImpactCall::InflictDamage && Car)
        {
            // CVehicle::InflictDamage on the car hit: the engine fire, the petrol cap and
            // BlowUpCar follow in ASaVehicle::InflictDamage and the explosions' step.
            ShootVehicle(Car, Type, Call.f, Shot.point.point, NpcFirer ? &NpcFirer->Damager : nullptr);
        }
        else if (Call.call == sa::ImpactCall::TyreBurstFx)
        {
            static TSaPerRun<bool> bLoggedFx;
            if (!bLoggedFx)
            {
                bLoggedFx = true;
                UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: g_fx.AddTyreBurst of a shot tyre is not ported."));
            }
        }
        else if (Call.call == sa::ImpactCall::ImpactFx)
        {
            // g_fx.AddBulletImpact(colPoint.point, colPoint.normal, surface, amount, lighting).
            WeaponImpactFx(Shot.point.point, Shot.point.normal, static_cast<std::uint32_t>(Call.a), Call.b, Call.f);
        }
        else if (Call.call == sa::ImpactCall::Blood)
        {
            // g_fx.AddBlood(colPoint.point, colPoint.normal, amount, victim's contact surface brightness).
            AddBlood(Shot.point.point, Shot.point.normal, Call.a, Call.f, TEXT("bullet"));
        }
        else if (Call.call == sa::ImpactCall::ObjectDamage)
        {
            UE_LOG(LogSaWeapons, Verbose, TEXT("Weapons: CObject::ObjectDamage(%.1f) on %d (not ported)."), Call.f, Victim.id);
        }
    }
}

void ASaBootstrapGameMode::ShowWeaponModel(std::int32_t Model)
{
    if (Model == WeaponMeshModel)
    {
        return;
    }
    WeaponMeshModel = Model;
    if (WeaponMesh)
    {
        WeaponMesh->ClearAllMeshSections();
    }
    WeaponTextures.Reset();
    if (Model < 0 || !PedActor)
    {
        return;
    }
    if (!WeaponModels.Contains(Model))
    {
        const FString* Path = WeaponModelPaths.Find(Model);
        FSaWeaponModel Loaded;
        FString Error;
        if (!Path || !SaLoadWeaponModel(*Path, Loaded, Error))
        {
            UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: model %d: %s"), Model, Path ? *Error : TEXT("no glb"));
            WeaponModels.Add(Model, FSaWeaponModel());
        }
        else
        {
            WeaponModels.Add(Model, MoveTemp(Loaded));
        }
    }
    const FSaWeaponModel& Weapon = WeaponModels[Model];
    if (!WeaponMesh)
    {
        WeaponMesh = NewObject<UProceduralMeshComponent>(PedActor);
        WeaponMesh->SetupAttachment(PedActor->GetRootComponent());
        SaRenderOnly(*WeaponMesh);
        WeaponMesh->RegisterComponent();
    }
    UMaterialInterface* Opaque = LoadObject<UMaterialInterface>(nullptr,
        PedVertexLighting ? TEXT("/Game/SaMaterials/Peds/M_GtaPedVertex.M_GtaPedVertex") : TEXT("/Game/SaMaterials/Peds/M_GtaPed.M_GtaPed"));
    // CVisibilityPlugins::RenderWeaponPedsForPC (0x732F30) draws the weapon with SRCALPHA /
    // INVSRCALPHA: the gunflash blends with what is behind.
    UMaterialInterface* Blended = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/World/M_GtaWorld_Alpha.M_GtaWorld_Alpha"));
    // The other alpha-textured parts (the whole brass knuckles, bug 266) are lit like the ped as
    // the body is, with z writes on and alpha test reference 20 (states 8 and 0x1E there): a
    // translucent world material wrote no depth and added the world's ambient to the ped light.
    // Masked at 20/255 with alpha to coverage by default (ADR 0133); -SaWeaponAlphaBlend blends
    // by the texture alpha without depth instead.
    UMaterialInterface* PedAlpha = nullptr;
    if (PedVertexLighting)
    {
        PedAlpha = FParse::Param(SaCommandLine(), TEXT("SaWeaponAlphaBlend"))
            ? LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Peds/M_GtaPedVertex_Alpha.M_GtaPedVertex_Alpha"))
            : LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SaMaterials/Peds/M_GtaPedVertex_AlphaTest.M_GtaPedVertex_AlphaTest"));
    }
    static TSaPerRun<bool> bLoggedPedAlpha;
    if (!PedAlpha && !bLoggedPedAlpha && Weapon.Parts.ContainsByPredicate([](const FSaWeaponPart& Part) { return Part.Blend && !Part.GunFlash; }))
    {
        bLoggedPedAlpha = true;
        UE_LOG(LogSaWeapons, Warning, TEXT("Weapons: the ped alpha weapon materials are not cooked "
            "(tools/ue_ped_vertex_material.py); alpha parts of %s use the world's translucent material."), *Weapon.Name);
    }
    for (int32 Index = 0; Index < Weapon.Parts.Num(); ++Index)
    {
        const FSaWeaponPart& Part = Weapon.Parts[Index];
        TArray<FVector> Positions;
        Positions.Init(FVector::ZeroVector, Part.Positions.Num());
        TArray<FVector2D> Uvs;
        for (const FVector2f& Uv : Part.Uvs)
        {
            Uvs.Add(FVector2D(Uv));
        }
        // The gunflash frame is drawn only while CPed::m_nWeaponGunflashAlpha is set (firing).
        WeaponMesh->CreateMeshSection_LinearColor(Index, Positions, Part.Triangles, TArray<FVector>(), Uvs,
            TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
        WeaponMesh->SetMeshSectionVisible(Index, !Part.GunFlash);
        UMaterialInterface* Parent = Part.Blend && !Part.GunFlash && PedAlpha ? PedAlpha
            : (Part.GunFlash || Part.Blend) && Blended ? Blended : Opaque;
        if (Parent)
        {
            UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, WeaponMesh);
            if (Weapon.Images.IsValidIndex(Part.Image))
            {
                UTexture2D* Texture = MakeTexture(Weapon.Images[Part.Image], WeaponMesh);
                Material->SetTextureParameterValue(TEXT("BaseColorTexture"), Texture);
                WeaponTextures.Add(Texture);
            }
            WeaponMesh->SetMaterial(Index, Material);
        }
    }
    UE_LOG(LogSaWeapons, Display, TEXT("Weapons: model %d (%s) in the hand, %d parts."), Model, *Weapon.Name, Weapon.Parts.Num());
}

void ASaBootstrapGameMode::PlaceWeaponModel(const TArray<FTransform>& Global)
{
    if (!WeaponsLoaded || !PedBody)
    {
        return;
    }
    // CPed::Render: the weapon clump when m_pWeaponObject is set (AddWeaponModel), not while
    // swimming in a vehicle or holding an object (neither is ported).
    const std::int32_t Model = PedWeaponSlots.weaponObject ? PedWeaponSlots.weaponModel : -1;
    ShowWeaponModel(Model);
    // The HUD icon is the active weapon's model, drawn or not.
    const std::int32_t IconModel = sa::PedWeapons::WeaponSlot(WeaponTable, PedWeaponSlots.Active().type) >= 0
        ? WeaponTable.Get(PedWeaponSlots.Active().type)->modelId1 : -1;
    if (IconModel != WeaponIconModel)
    {
        WeaponIconModel = IconModel;
        WeaponIcon = nullptr;
        WeaponCrosshair = nullptr;
        if (IconModel > 0)
        {
            if (!WeaponModels.Contains(IconModel))
            {
                FSaWeaponModel Loaded;
                FString Error;
                const FString* Path = WeaponModelPaths.Find(IconModel);
                WeaponModels.Add(IconModel, Path && SaLoadWeaponModel(*Path, Loaded, Error) ? MoveTemp(Loaded) : FSaWeaponModel());
            }
            const FSaWeaponModel& Weapon = WeaponModels[IconModel];
            if (Weapon.Images.IsValidIndex(Weapon.Icon))
            {
                WeaponIcon = MakeTexture(Weapon.Images[Weapon.Icon], this, true);
            }
            if (Weapon.Images.IsValidIndex(Weapon.Crosshair))
            {
                WeaponCrosshair = MakeTexture(Weapon.Images[Weapon.Crosshair], this, true);
            }
        }
    }
    if (Model < 0 || !WeaponMesh || !WeaponModels.Contains(Model))
    {
        return;
    }
    // CVisibilityPlugins::RenderWeaponPedsForPC (0x732F30): the clump's frame is the right
    // hand's matrix (the spine's for the parachute); positions in the ped's frame here.
    const int32 BoneId = PedWeaponSlots.Active().type == sa::weapon::Parachute ? kBoneSpine1 : kBoneRightHand;
    int32 Frame = INDEX_NONE;
    for (int32 I = 0; I < static_cast<int32>(PedClump.frames.size()); ++I)
    {
        if (PedClump.frames[I].boneId == BoneId)
        {
            Frame = I;
        }
    }
    if (Frame == INDEX_NONE || !Global.IsValidIndex(Frame))
    {
        return;
    }
    const FTransform& Hand = Global[Frame];
    const FSaWeaponModel& Weapon = WeaponModels[Model];
    const sa::Matrix& M = PedPhysics.matrix;
    for (int32 Index = 0; Index < Weapon.Parts.Num(); ++Index)
    {
        const FSaWeaponPart& Part = Weapon.Parts[Index];
        TArray<FVector> Positions, Normals;
        TArray<FColor> Colours;
        for (int32 V = 0; V < Part.Positions.Num(); ++V)
        {
            const FVector P = Hand.TransformPosition(FVector(Part.Positions[V]));
            const FVector N = Hand.TransformVectorNoScale(FVector(Part.Normals[V]));
            Positions.Add(FVector(P.X, -P.Y, P.Z) * 100.0);
            Normals.Add(FVector(N.X, -N.Y, N.Z).GetSafeNormal());
            if (PedVertexLighting)
            {
                // CPed::SetupLighting is set up for the weapon too: lit like the body.
                const sa::Vector3 World{
                    M.right.x * static_cast<float>(N.X) + M.forward.x * static_cast<float>(N.Y) + M.up.x * static_cast<float>(N.Z),
                    M.right.y * static_cast<float>(N.X) + M.forward.y * static_cast<float>(N.Y) + M.up.y * static_cast<float>(N.Z),
                    M.right.z * static_cast<float>(N.X) + M.forward.z * static_cast<float>(N.Y) + M.up.z * static_cast<float>(N.Z)};
                const sa::VertexColour Lit = sa::LightPedVertex(PedLights, World);
                Colours.Add(FColor(static_cast<uint8>(FMath::RoundToInt(Lit.red * 255.f)),
                    static_cast<uint8>(FMath::RoundToInt(Lit.green * 255.f)), static_cast<uint8>(FMath::RoundToInt(Lit.blue * 255.f)), 255));
            }
        }
        CSV_CUSTOM_STAT(SaUnreal, ProcSectionsWeapons, 1, ECsvCustomStatOp::Accumulate);
        WeaponMesh->UpdateMeshSection(Index, Positions, Normals, TArray<FVector2D>(), PedVertexLighting ? Colours : TArray<FColor>(),
            TArray<FProcMeshTangent>());
        if (Part.GunFlash)
        {
            WeaponMesh->SetMeshSectionVisible(Index, PedGunflashSteps > 0);
        }
    }
}
