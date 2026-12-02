// What the player's shots hit besides the level (docs/notes/weapons.ru.md, "Урон машинам и педам
// от выстрелов"): the vehicle and ped lists of the shot's CWorld::ProcessLineOfSight, and
// CWeapon::GenerateDamageEvent (DamageEvent.h) on an ambient ped a bullet hit. The ped's answer
// to the event (the hit reaction, CTaskComplexDie, the body left lying) is the reactions' and the
// ambient peds' existing code.
#include "SaBootstrapGameMode.h"

#include <bit>
#include <cmath>
#include "SaScenarioSequence.h"

#include "DamageAnim.h"
#include "DamageEvent.h"
#include "SaVehicle.h"
#include "TrafficOccupants.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaShotDamage, Log, All);

sa::ColModel SaPedBoneHitModel(const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent, const sa::Matrix& M);
sa::Vector3 SaPedBonePosition(const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent, const sa::Matrix& M,
    int32 Bone);

namespace {

// The bootstrap vehicle's id in the shot world when the peds' world does not hold it
// (SaBootstrapWeapons.cpp's kShotVehicleId).
constexpr std::int32_t kShotVehicleId = -4; // not a ped id (PedPhysics.h) nor -1

}

ASaVehicle* ASaBootstrapGameMode::ShotVehicle(std::int32_t Id) const
{
    if (Id == kShotVehicleId)
    {
        return Vehicle.Get();
    }
    const TWeakObjectPtr<ASaVehicle>* Found = PedVehicleEntities.Find(Id);
    return Found ? Found->Get() : nullptr;
}

bool ASaBootstrapGameMode::ShotHitsVehiclesAndPeds(const sa::LineSegment& Line, sa::ColPoint& Point, float& Touch,
    sa::ShotEntity& Entity, std::int32_t Ignore, bool bIncludeCarTyres, bool bVehicles)
{
    // ProcessLineOfSightSectorList (0x566EE0) of the vehicle and ped lists: each car's own
    // CColModel at its matrix, each ped's bone spheres (CPedModelInfo::AnimatePedColModelSkinned).
    // The sector walk is not repeated: the nearest hit over all lists is the same entity.
    bool Hit = false;
    // The player's shots keep his own vehicle out; a script ped's shot (bShotByNpc, bug 257)
    // tests it like any other.
    const ASaVehicle* PlayerCar = PlayerInVehicle && !bShotByNpc ? Vehicle.Get() : nullptr;
    const auto TestCar = [&](ASaVehicle* Car, std::int32_t Id)
    {
        if (!bVehicles || !Car || Car == PlayerCar || Id == Ignore)
        {
            return;
        }
        sa::VehiclePhysicsState& State = Car->Physics();
        // The body, then with bIncludeCarTyres the wheel spheres (CAutomobile::SetUpWheelColModel)
        // as CWorld::ProcessLineOfSightSectorList tests them (sa::ProcessVehicleLineOfSight).
        sa::ColModel Wheels;
        const bool bWheels = bIncludeCarTyres && Car->WheelColModel(Wheels);
        const bool bUsesCollision = (State.entityFlags & sa::VehicleEntityFlag::kUsesCollision) != 0;
        if (sa::ProcessVehicleLineOfSight(Line, State.matrix, State.collisionWithoutLines, bUsesCollision,
                bWheels ? &Wheels : nullptr, Point, Touch, true))
        {
            Hit = true;
            Entity = sa::ShotEntity{};
            Entity.id = Id;
            Entity.kind = sa::ShotEntityKind::Vehicle;
            Entity.position = State.matrix.position;
            Entity.isBike = State.kind == sa::VehicleKind::Bike || State.kind == sa::VehicleKind::Bmx;
        }
    };
    bool BootstrapListed = false;
    for (const auto& Pair : PedVehicleEntities)
    {
        ASaVehicle* Car = Pair.Value.Get();
        BootstrapListed |= Car && Car == Vehicle.Get();
        TestCar(Car, Pair.Key);
    }
    if (!BootstrapListed)
    {
        TestCar(Vehicle.Get(), kShotVehicleId);
    }
    // The player's ped is in the ped lists of a shot that is not his while he is on foot (a ped in
    // a vehicle is in no sector list; CWorld::bIncludeBikers is set for a player shooter only).
    if (bShotByNpc && !PlayerInVehicle && PedActor && PedPhysics.worldId != Ignore)
    {
        sa::ColModel Spheres = SaPedBoneHitModel(PedClump, PedFrameParent, PedPhysics.matrix);
        const sa::Matrix Identity;
        if (sa::ProcessLineOfSight(Line, Identity, Spheres, Point, Touch, false, true))
        {
            Hit = true;
            Entity = sa::ShotEntity{};
            Entity.id = PedPhysics.worldId;
            Entity.kind = sa::ShotEntityKind::Ped;
            Entity.position = PedPhysics.matrix.position;
            Entity.moveSpeed = PedPhysics.moveSpeed;
            Entity.isPlayerPed = true;
        }
    }
    if (!Streamed)
    {
        return Hit;
    }
    for (const auto& Pair : Streamed->AmbientPeds)
    {
        const FStreamedState::FAmbientPed& Ambient = *Pair.Value;
        if (!Ambient.Physics || Ambient.Physics->State.worldId == Ignore)
        {
            continue;
        }
        const FStreamedState::FAmbientPedModel* Model = Streamed->AmbientPedModels.Find(Ambient.Model);
        if (!Model || !Model->bValid)
        {
            continue;
        }
        const sa::PedPhysicsState& State = Ambient.Physics->State;
        // The spheres come in world space (AnimatePedColModelSkinnedWorld's), so the matrix is
        // the identity; the exe tests the local model at the ped's matrix (rounding may differ).
        sa::ColModel Spheres = SaPedBoneHitModel(Ambient.Clump, Model->FrameParent, State.matrix);
        const sa::Matrix Identity;
        if (sa::ProcessLineOfSight(Line, Identity, Spheres, Point, Touch, false, true))
        {
            Hit = true;
            Entity = sa::ShotEntity{};
            Entity.id = State.worldId;
            Entity.kind = sa::ShotEntityKind::Ped;
            Entity.position = State.matrix.position;
            Entity.moveSpeed = State.moveSpeed;
        }
    }
    return Hit;
}

// What GenerateDamageEvent asks of an ambient ped, with the player's ped as the creator.
class FSaShotDamageHost final : public sa::GenerateDamageEventHost
{
public:
    FSaShotDamageHost(ASaBootstrapGameMode& InMode, ASaBootstrapGameMode::FStreamedState::FAmbientPed& InAmbient)
        : Mode(InMode), Ambient(InAmbient), Physics(*InAmbient.Physics) {}
    ASaBootstrapGameMode& Mode;
    ASaBootstrapGameMode::FStreamedState::FAmbientPed& Ambient;
    ASaBootstrapGameMode::FAmbientPedPhysics& Physics;

    float Health() override { return Physics.State.health; }
    bool Blood() override { return true; }            // CLocalisation::Blood: the US build
    bool KickingWhenDown() override { return true; }  // CLocalisation::KickingWhenDown: the US build
    std::int32_t SimplestActiveTaskType() override { return Physics.Intelligence.SimplestActiveTaskType(); }
    std::int32_t ActiveTaskType() override { return Physics.Intelligence.ActiveTaskType(); }
    std::int32_t SourceActiveTaskType() override
    {
        return Mode.PedIntelligence ? Mode.PedIntelligence->ActiveTaskType() : -1;
    }
    bool HasFirstAssociation(std::uint32_t Flags) override
    {
        for (const sa::AnimBlendAssociation& A : Ambient.Clump.associations)
        {
            if ((A.flags & Flags) != 0)
            {
                return true;
            }
        }
        return false;
    }
    bool IsAlive() override { return Physics.State.pedState != 0x36 && Physics.State.pedState != 0x37; }
    void KickBody(std::int32_t AnimId) override
    {
        if (sa::AnimBlendAssociation* A = Mode.PedAnims.BlendAnimation(Ambient.Clump, 0, AnimId, 8.f))
        {
            A->SetCurrentTime(0.f);
            A->flags = static_cast<std::uint16_t>((A->flags & 0xFFF7u) | 1u);
        }
    }
    bool AffectsPed(const sa::PedDamageEvent& Event) override
    {
        return sa::DamageAffectsPed(Physics.State, Event, Physics.Damage);
    }
    void ReportCrime() override
    {
        // CCrime::ReportCrime(CRIME_DAMAGED_PED) is not ported (docs/notes/wanted.ru.md).
    }
    void ComputeDamageResponse(sa::PedDamageEvent& Event, float Damage) override
    {
        sa::ComputeDamageResponse(Physics.State, Event, Damage, false, true, Physics.Damage);
    }
    void ComputeAnim(sa::PedDamageEvent& Event, bool Death) override
    {
        // Reached by melee weapons and the damage-only types, never by an instant-hit shot.
        sa::DamageAnimEvent Anim;
        Anim.weapon = Event.weapon;
        Anim.piece = Event.piece;
        Anim.direction = Event.direction;
        Anim.damageHealth = Event.response.damageHealth;
        Anim.damageArmour = Event.response.damageArmour;
        Anim.forceDeath = Event.response.forceDeath;
        sa::DamageAnimPed Target;
        Target.position = Physics.State.matrix.position;
        Target.headZ = Physics.Context->headZ;
        Target.health = Physics.State.health;
        Target.isStanding = Physics.State.IsStanding();
        Target.moveState = Physics.State.moveState;
        Target.pedState = Physics.State.pedState;
        Target.isDucking = (Physics.State.pedFlags[0] & 0x4000000) != 0;
        Target.hasActiveTask = Physics.Intelligence.HasActiveTask();
        Target.simplestTaskType = Physics.Intelligence.SimplestActiveTaskType();
        sa::DamageAnimSource Source;
        Source.present = Source.isPed = Source.hasPlayerData = true;
        Source.position = Mode.PedPhysics.matrix.position;
        sa::DamageAnimWorld AnimWorld;
        AnimWorld.timeInMilliseconds = Event.startTime;
        AnimWorld.firstComboAnimGroup = Mode.MeleeTable.combos[0].animGroup;
        AnimWorld.fatAndMuscleModifier = Mode.PlayerStats.GetFatAndMuscleModifier(4);
        AnimWorld.weaponFire = 0;
        const sa::WeaponInfo* Info = Mode.WeaponTable.Get(Event.weapon);
        AnimWorld.weaponDamage = Info ? Info->damage : 0;
        AnimWorld.rand = Physics.Damage.rand;
        const auto Reaction = Death ? sa::ComputeDeathAnim(Anim, Target, Source, true, AnimWorld)
                                    : sa::ComputeDamageAnim(Anim, Target, Source, true, AnimWorld);
        if (Reaction.forceApplied)
        {
            Physics.State.moveSpeed.x += Reaction.force.x / Physics.State.mass;
            Physics.State.moveSpeed.y += Reaction.force.y / Physics.State.mass;
            Physics.State.moveSpeed.z += Reaction.force.z / Physics.State.mass;
        }
        Event.fallDown = Anim.fallDown;
        Event.animGroup = Anim.animGroup;
        Event.animId = Anim.animId;
        Event.animBlend = Anim.animBlend;
        Event.animSpeed = Anim.animSpeed;
    }
    void StartPartialAnim(std::int32_t Group, std::int32_t AnimId, float BlendDelta, float Speed) override
    {
        if (!Mode.EnsurePedAnimGroup(Group))
        {
            return;
        }
        sa::AnimBlendAssociation* A = sa::RpAnimBlendClumpGetAssociation(Ambient.Clump, AnimId);
        if (!A)
        {
            A = Mode.PedAnims.AddAnimation(Ambient.Clump, Group, AnimId);
        }
        if (A)
        {
            A->blendAmount = 0.f;
            A->blendDelta = BlendDelta;
            A->speed = Speed;
            A->SetCurrentTime(0.f);
        }
    }
    void BlendAnim(std::int32_t Group, std::int32_t AnimId, float BlendDelta, float Speed) override
    {
        if (!Mode.EnsurePedAnimGroup(Group))
        {
            return;
        }
        if (sa::AnimBlendAssociation* A = Mode.PedAnims.BlendAnimation(Ambient.Clump, Group, AnimId, BlendDelta))
        {
            A->speed = Speed;
        }
    }
    void AddEvent(const sa::PedDamageEvent& Event) override
    {
        // The source is the player's ped, the reactions' threat 1 (PedCombat.h).
        Physics.Intelligence.AddDamageEvent(*Physics.Context, Event, Physics.Damage, {sa::PedThreat::Kind::Ped, 1});
    }
};

bool ASaBootstrapGameMode::ShootAmbientPed(int32 WorldId, std::int32_t Weapon, std::int32_t Damage, std::int32_t Piece,
    std::int32_t Direction)
{
    const int32* Id = Streamed ? Streamed->AmbientPedWorldIds.Find(WorldId) : nullptr;
    TUniquePtr<FStreamedState::FAmbientPed>* Found = Id ? Streamed->AmbientPeds.Find(*Id) : nullptr;
    if (!Found || !*Found || !(*Found)->Physics)
    {
        return false;
    }
    FStreamedState::FAmbientPed& Ambient = **Found;
    FAmbientPedPhysics& Physics = *Ambient.Physics;
    // What AffectsPed and ComputeDamageResponse read of the player's ped as the attacker.
    sa::PedDamageWorld& Rules = Physics.Damage;
    Rules.playerPed = sa::PedDamageWorld::PlayerPed::Other;
    Rules.sourceInSameGroup = false;
    Rules.timeInMilliseconds = Timer.State().timeInMilliseconds;
    Rules.rand = [this] { return static_cast<std::int32_t>(Random.Next()); };
    Rules.attacker = {};
    Rules.attacker.isPlayer = Rules.attacker.isFocusPlayer = true;
    Rules.attacker.pedType = 0;
    // CPlayerPedData::m_bFreeAiming: the player aims freely in MODE_AIMWEAPON (lock-on is not ported).
    Rules.attacker.freeAiming = PedCameraMode == 53;
    const sa::WeaponInfo* Std = WeaponTable.Get(Weapon);
    Rules.instantHitWeapon = Std && Std->fire == sa::WeaponFire::InstantHit;
    sa::GenerateDamageEventInputs In;
    In.source = PedPhysics.worldId;
    In.sourceType = sa::DamageSource::Ped;
    In.sourceIsFocusPlayer = true;
    In.weapon = Weapon;
    In.damage = Damage;
    In.piece = Piece;
    In.direction = static_cast<std::uint8_t>(Direction);
    In.timeInMilliseconds = Rules.timeInMilliseconds;
    In.victimInVehicle = (Physics.State.pedFlags[0] & sa::PedFlag::kInVehicle) != 0;
    const sa::WeaponInfo* Poor = WeaponTable.Get(Weapon, 1);
    In.weaponFireMelee = Poor && Poor->fire == sa::WeaponFire::Melee;
    const float Before = Physics.State.health;
    FSaShotDamageHost Host(*this, Ambient);
    sa::PedDamageEvent Event;
    const sa::GenerateDamageEventResult Result = sa::GenerateDamageEvent(In, Event, Host);
    UE_LOG(LogSaShotDamage, Display,
        TEXT("Shot damage: ped %d (model %d), %hs, damage %d, piece %d, direction %d, health %.1f -> %.1f%s%s."),
        Physics.PopulationId, Physics.Model, sa::WeaponInfoTable::WeaponName(Weapon), Damage, Piece, Direction, Before,
        Physics.State.health, Event.response.healthZero ? TEXT(", killed") : TEXT(""),
        Result.eventAdded ? TEXT("") : TEXT(" (no event)"));
    return Result.returned;
}

// -SaPedAimAtPed (checks only, not in the executable): turns the aim camera onto the nearest
// living ambient ped within 30 m, as a player's mouse would. The camera's own mouse formula
// (FollowCameraAimWeapon.cpp, 0x5221FC) is inverted to get the counts; the crosshair's offset
// from the camera's front is taken from the last shot's line.
void ASaBootstrapGameMode::NoteAimShot(const sa::Vector3& Start, const sa::Vector3& End)
{
    const FVector D(End.x - Start.x, End.y - Start.y, End.z - Start.z);
    if ((!PedAimAtPed && !PedAimAtDriver) || D.IsNearlyZero())
    {
        return;
    }
    const FVector N = D.GetSafeNormal();
    // A shot fired while the camera still flies into the aim view is far off its front: such a
    // shot does not tell the crosshair's offset (more than 20 degrees either way is ignored).
    const FVector Front(PedAimCamera.front.x, PedAimCamera.front.y, PedAimCamera.front.z);
    const double Yaw = FMath::FindDeltaAngleRadians(FMath::Atan2(Front.Y, Front.X), FMath::Atan2(N.Y, N.X));
    const double Pitch = FMath::Asin(FMath::Clamp(N.Z, -1.0, 1.0)) - FMath::Asin(FMath::Clamp(Front.Z, -1.0, 1.0));
    if (FMath::Abs(Yaw) > 0.35 || FMath::Abs(Pitch) > 0.35)
    {
        return;
    }
    PedAimShotDir = {static_cast<float>(N.X), static_cast<float>(N.Y), static_cast<float>(N.Z)};
    PedAimShotFront = PedAimCamera.front;
    bPedAimShotValid = true;
}

void ASaBootstrapGameMode::AimAtNearestPed(sa::FollowCameraInputs& In, const sa::FollowCameraState& Camera, bool bFirstPerson)
{
    bPedAimOnTarget = false;
    if ((!PedAimAtPed && !PedAimAtDriver) || !Streamed)
    {
        return;
    }
    const sa::Vector3& Me = PedPhysics.matrix.position;
    const FStreamedState::FAmbientPed* Best = nullptr;
    float BestDistance = 30.f;
    sa::Vector3 AimPoint{};
    if (PedAimAtDriver)
    {
        // -SaPedAimAtDriver: the head of the nearest living traffic driver instead.
        int32 BestCar = INDEX_NONE;
        for (const FTrafficCar& Entry : Streamed->TrafficCars)
        {
            ASaVehicle* Car = Entry.Actor.Get();
            const int32 Id = TrafficOccupantId(Entry.Id, -1);
            const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Id);
            const FStreamedState::FAmbientPedModel* Model = Found && *Found ? Streamed->AmbientPedModels.Find((*Found)->Model) : nullptr;
            const FInCarOccupant* Shot = InCarOccupants.Find(Id);
            if (!Car || !Model || !Model->bValid || (Shot && Shot->bDying))
            {
                continue;
            }
            const sa::Matrix Seat = sa::PedPositionInCar(Car->Physics().matrix, Car->Model().FrontSeat, Car->Model().BackSeat, -1,
                Car->Model().AnimGroup);
            const sa::Vector3 Head = SaPedBonePosition((*Found)->Clump, Model->FrameParent, Seat, 5);
            const float Distance = FMath::Sqrt((Head.x - Me.x) * (Head.x - Me.x) + (Head.y - Me.y) * (Head.y - Me.y) +
                (Head.z - Me.z) * (Head.z - Me.z));
            if (Distance < BestDistance)
            {
                BestDistance = Distance;
                BestCar = Entry.Id;
                AimPoint = {Head.x, Head.y, Head.z + 0.1f};
            }
        }
        if (BestCar == INDEX_NONE)
        {
            return;
        }
        if (BestCar != PedAimTarget)
        {
            PedAimTarget = BestCar;
            UE_LOG(LogSaShotDamage, Display, TEXT("Aim at driver: traffic car %d, head at %.2f, %.2f, %.2f, %.1f m away."), BestCar,
                AimPoint.x, AimPoint.y, AimPoint.z, BestDistance);
        }
    }
    else
    {
    const sa::Weapon& Held = PedWeaponSlots.Active();
    const sa::WeaponInfo* HeldInfo = WeaponTable.Get(Held.type, PedWeaponOwner(Held.type).skill);
    const bool bArmAimed = !bFirstPerson && HeldInfo && HeldInfo->Has(sa::weapon_flag::AimWithArm) &&
        (PedPhysics.pedFlags[0] & sa::PedFlag::kIsDucking) == 0;
    for (const auto& Pair : Streamed->AmbientPeds)
    {
        const FAmbientPedPhysics* Physics = Pair.Value ? Pair.Value->Physics.Get() : nullptr;
        if (!Physics || Physics->bDead || Physics->State.health <= 0.f || Physics->State.pedState == 0x36 ||
            Physics->State.pedState == 0x37)
        {
            continue;
        }
        const sa::Vector3& P = Physics->State.matrix.position;
        const float Distance = FMath::Sqrt((P.x - Me.x) * (P.x - Me.x) + (P.y - Me.y) * (P.y - Me.y) + (P.z - Me.z) * (P.z - Me.z));
        // A weapon aimed with the arm reaches only the peds inside CTaskSimpleUseGun's arc around
        // the ped's heading (115 degrees left, 130 right: 0x86D61C, 0x86D620; 0x62AC99). The
        // standing player does not turn to the aim camera with it (PlayerControlZelda turns by
        // the stick only, 0x6883D0; the aim camera turns the ped only for the other weapons,
        // 0x522B69), so a ped behind gets the shots from the idle hand (bug 315). Like a player
        // who does not walk, the check aims only at the peds the arm reaches.
        if (bArmAimed)
        {
            float Angle = std::atan2(-(P.x - Me.x), P.y - Me.y) - PedPhysics.currentRotation;
            if (Angle > PI) Angle -= 2.f * PI;
            else if (Angle < -PI) Angle += 2.f * PI;
            if (Angle > std::bit_cast<float>(0x400074CCu) || Angle < std::bit_cast<float>(0xC011361Eu))
            {
                continue;
            }
        }
        if (Distance < BestDistance)
        {
            BestDistance = Distance;
            Best = Pair.Value.Get();
        }
    }
    if (!Best)
    {
        return;
    }
    const FAmbientPedPhysics& Target = *Best->Physics;
    if (Target.PopulationId != PedAimTarget)
    {
        PedAimTarget = Target.PopulationId;
        UE_LOG(LogSaShotDamage, Display, TEXT("Aim at ped: ped %d (model %d) at %.2f, %.2f, %.2f, %.1f m away, health %.1f."),
            Target.PopulationId, Target.Model, Target.State.matrix.position.x, Target.State.matrix.position.y,
            Target.State.matrix.position.z, BestDistance, Target.State.health);
    }
    // The chest: 0.3 m above the ped's origin (the pelvis, 1 m above its feet); with
    // -SaPedAimAtHead the head bone of the last step's pose.
    const sa::Vector3& P = Target.State.matrix.position;
    AimPoint = {P.x, P.y, P.z + 0.3f};
    if (const FStreamedState::FAmbientPedModel* Model = Streamed->AmbientPedModels.Find(Best->Model);
        PedAimAtHead && Model && Model->bValid)
    {
        AimPoint = SaPedBonePosition(Best->Clump, Model->FrameParent, Target.State.matrix, 5);
    }
    }
    const FVector Wanted = FVector(AimPoint.x - Camera.source.x, AimPoint.y - Camera.source.y, AimPoint.z - Camera.source.z).GetSafeNormal();
    const auto Yaw = [](const FVector& V) { return FMath::Atan2(V.Y, V.X); };
    const auto Pitch = [](const FVector& V) { return FMath::Asin(FMath::Clamp(V.Z, -1.0, 1.0)); };
    const FVector Front(Camera.front.x, Camera.front.y, Camera.front.z);
    double YawOffset = 0.0, PitchOffset = 0.0; // the shot's direction relative to the camera's front
    if (bPedAimShotValid)
    {
        const FVector Shot(PedAimShotDir.x, PedAimShotDir.y, PedAimShotDir.z);
        const FVector Then(PedAimShotFront.x, PedAimShotFront.y, PedAimShotFront.z);
        YawOffset = FMath::FindDeltaAngleRadians(Yaw(Then), Yaw(Shot));
        PitchOffset = Pitch(Shot) - Pitch(Then);
    }
    const double YawError = FMath::FindDeltaAngleRadians(Yaw(Front) + YawOffset, Yaw(Wanted));
    const double PitchError = Pitch(Wanted) - (Pitch(Front) + PitchOffset);
    // beta += mouseX * -2.5 * fov * 0.0125 * accel; alpha += mouseY * 4 * fov * 0.0125 * accel.
    // The front is (-cos beta cos alpha, -sin beta cos alpha, sin alpha): its yaw follows beta,
    // its pitch is alpha. Half the error a frame.
    const float Scale = Camera.fov * 0.0125f;
    if (bFirstPerson && In.mouseAccelHorizontal > 0.f && In.mouseAccelVertical > 0.f && Scale > 0.f)
    {
        // CCam::Process_M16_1stPerson (0x5108E5): beta += fov * 0.0125 * accel * (X * -3),
        // alpha += fov * 0.0125 * accel * (Y * 3); the scope's centre is the line, no offset.
        In.mouseX = static_cast<float>(0.5 * FMath::FindDeltaAngleRadians(Yaw(Front), Yaw(Wanted)) / (-3.0 * Scale * In.mouseAccelHorizontal));
        In.mouseY = static_cast<float>(0.5 * (Pitch(Wanted) - Pitch(Front)) / (3.0 * Scale * In.mouseAccelVertical));
        bPedAimOnTarget = FMath::Abs(FMath::FindDeltaAngleRadians(Yaw(Front), Yaw(Wanted))) < 0.01 &&
            FMath::Abs(Pitch(Wanted) - Pitch(Front)) < 0.01;
    }
    else if (In.mouseAccelHorizontal > 0.f && In.mouseAccelVertical > 0.f && Scale > 0.f)
    {
        In.mouseX = static_cast<float>(0.5 * YawError / (-2.5 * Scale * In.mouseAccelHorizontal));
        In.mouseY = static_cast<float>(0.5 * PitchError / (4.0 * Scale * In.mouseAccelVertical));
        // The crosshair's offset comes from the mouse target's line (NoteAimShot); before it is
        // known the camera's front is not where the shot goes.
        bPedAimOnTarget = bPedAimShotValid && FMath::Abs(YawError) < 0.01 && FMath::Abs(PitchError) < 0.01;
    }
    static TSaPerRun<uint32> LastLogged; // once a second of simulation, not every drawn frame
    if (Timer.State().frameCounter % 30 == 0 && LastLogged != Timer.State().frameCounter && (LastLogged = Timer.State().frameCounter, true))
    {
        UE_LOG(LogSaShotDamage, Display, TEXT("Aim at ped: error yaw %.3f pitch %.3f, shot offset yaw %.3f pitch %.3f."),
            YawError, PitchError, YawOffset, PitchOffset);
    }
}

// What GenerateDamageEvent asks of the player's ped when a script ped's bullet hits him (bug 257).
class FSaPlayerShotDamageHost final : public sa::GenerateDamageEventHost
{
public:
    FSaPlayerShotDamageHost(ASaBootstrapGameMode& InMode, const FNpcShot& InShot) : Mode(InMode), Shot(InShot) {}
    ASaBootstrapGameMode& Mode;
    const FNpcShot& Shot;

    float Health() override { return Mode.PedPhysics.health; }
    bool Blood() override { return true; }            // CLocalisation::Blood: the US build
    bool KickingWhenDown() override { return true; }  // CLocalisation::KickingWhenDown: the US build
    std::int32_t SimplestActiveTaskType() override { return Mode.PedIntelligence->SimplestActiveTaskType(); }
    std::int32_t ActiveTaskType() override { return Mode.PedIntelligence->ActiveTaskType(); }
    // The shooter's active task: CTaskSimpleGangDriveBy (TASK_SIMPLE_GANG_DRIVEBY, 0x3FE).
    std::int32_t SourceActiveTaskType() override { return Shot.Owner.activeTaskType; }
    bool HasFirstAssociation(std::uint32_t Flags) override
    {
        for (const sa::AnimBlendAssociation& A : Mode.PedClump.associations)
        {
            if ((A.flags & Flags) != 0)
            {
                return true;
            }
        }
        return false;
    }
    bool IsAlive() override { return Mode.PedPhysics.pedState != 0x36 && Mode.PedPhysics.pedState != 0x37; }
    void KickBody(std::int32_t AnimId) override
    {
        if (sa::AnimBlendAssociation* A = Mode.PedAnims.BlendAnimation(Mode.PedClump, 0, AnimId, 8.f))
        {
            A->SetCurrentTime(0.f);
            A->flags = static_cast<std::uint16_t>((A->flags & 0xFFF7u) | 1u);
        }
    }
    bool AffectsPed(const sa::PedDamageEvent& Event) override
    {
        return sa::DamageAffectsPed(Mode.PedPhysics, Event, Mode.PedDamage);
    }
    void ReportCrime() override {} // CCrime::ReportCrime(2, the player, the script ped): no crime of the player
    void ComputeDamageResponse(sa::PedDamageEvent& Event, float Damage) override
    {
        sa::ComputeDamageResponse(Mode.PedPhysics, Event, Damage, false, true, Mode.PedDamage);
    }
    void ComputeAnim(sa::PedDamageEvent& Event, bool Death) override
    {
        sa::DamageAnimEvent Anim;
        Anim.weapon = Event.weapon;
        Anim.piece = Event.piece;
        Anim.direction = Event.direction;
        Anim.damageHealth = Event.response.damageHealth;
        Anim.damageArmour = Event.response.damageArmour;
        Anim.forceDeath = Event.response.forceDeath;
        sa::DamageAnimPed Target;
        Target.position = Mode.PedPhysics.matrix.position;
        Target.headZ = Mode.PedPhysics.matrix.position.z + 0.7f;
        Target.health = Mode.PedPhysics.health;
        Target.isStanding = Mode.PedPhysics.IsStanding();
        Target.moveState = Mode.PedPhysics.moveState;
        Target.pedState = Mode.PedPhysics.pedState;
        Target.isDucking = (Mode.PedPhysics.pedFlags[0] & 0x4000000) != 0;
        Target.hasActiveTask = Mode.PedIntelligence->HasActiveTask();
        Target.simplestTaskType = Mode.PedIntelligence->SimplestActiveTaskType();
        sa::DamageAnimSource Source;
        Source.present = Source.isPed = true;
        Source.hasPlayerData = false;
        Source.position = Shot.Firer.position;
        sa::DamageAnimWorld AnimWorld;
        AnimWorld.timeInMilliseconds = Event.startTime;
        AnimWorld.firstComboAnimGroup = Mode.MeleeTable.combos[0].animGroup;
        AnimWorld.fatAndMuscleModifier = Mode.PlayerStats.GetFatAndMuscleModifier(4);
        AnimWorld.weaponFire = 0;
        const sa::WeaponInfo* Info = Mode.WeaponTable.Get(Event.weapon);
        AnimWorld.weaponDamage = Info ? Info->damage : 0;
        AnimWorld.rand = Mode.PedDamage.rand;
        const auto Reaction = Death ? sa::ComputeDeathAnim(Anim, Target, Source, false, AnimWorld)
                                    : sa::ComputeDamageAnim(Anim, Target, Source, false, AnimWorld);
        if (Reaction.forceApplied)
        {
            Mode.PedPhysics.moveSpeed.x += Reaction.force.x / Mode.PedPhysics.mass;
            Mode.PedPhysics.moveSpeed.y += Reaction.force.y / Mode.PedPhysics.mass;
            Mode.PedPhysics.moveSpeed.z += Reaction.force.z / Mode.PedPhysics.mass;
        }
        Event.fallDown = Anim.fallDown;
        Event.animGroup = Anim.animGroup;
        Event.animId = Anim.animId;
        Event.animBlend = Anim.animBlend;
        Event.animSpeed = Anim.animSpeed;
    }
    void StartPartialAnim(std::int32_t Group, std::int32_t AnimId, float BlendDelta, float Speed) override
    {
        if (!Mode.EnsurePedAnimGroup(Group))
        {
            return;
        }
        sa::AnimBlendAssociation* A = sa::RpAnimBlendClumpGetAssociation(Mode.PedClump, AnimId);
        if (!A)
        {
            A = Mode.PedAnims.AddAnimation(Mode.PedClump, Group, AnimId);
        }
        if (A)
        {
            A->blendAmount = 0.f;
            A->blendDelta = BlendDelta;
            A->speed = Speed;
            A->SetCurrentTime(0.f);
        }
    }
    void BlendAnim(std::int32_t Group, std::int32_t AnimId, float BlendDelta, float Speed) override
    {
        if (!Mode.EnsurePedAnimGroup(Group))
        {
            return;
        }
        if (sa::AnimBlendAssociation* A = Mode.PedAnims.BlendAnimation(Mode.PedClump, Group, AnimId, BlendDelta))
        {
            A->speed = Speed;
        }
    }
    void AddEvent(const sa::PedDamageEvent& Event) override
    {
        // The player's own CEventGroup::Add: the player's decision maker is not asked.
        Mode.PedIntelligence->AddDamageEvent(Event, Mode.PedDamage);
    }
};

bool ASaBootstrapGameMode::DamagePlayerFromShot(const FNpcShot& Shot, std::int32_t Weapon, std::int32_t Damage,
    std::int32_t Piece, std::int32_t Direction)
{
    if (!PedIntelligence || !PedActor || PedIntelligence->Dying())
    {
        return false;
    }
    // What AffectsPed and ComputeDamageResponse read of the script ped as the attacker.
    sa::PedDamageWorld& Rules = PedDamage;
    Rules.playerPed = sa::PedDamageWorld::PlayerPed::Self;
    Rules.sourceInSameGroup = false; // a Ballas script ped is in no group of the player
    Rules.timeInMilliseconds = Timer.State().timeInMilliseconds;
    Rules.rand = [this] { return static_cast<std::int32_t>(Random.Next()); };
    Rules.attacker = {};
    Rules.attacker.pedType = Shot.Firer.pedType;
    const sa::WeaponInfo* Std = WeaponTable.Get(Weapon);
    Rules.instantHitWeapon = Std && Std->fire == sa::WeaponFire::InstantHit;
    Rules.inVehicle = PlayerInVehicle;
    sa::GenerateDamageEventInputs In;
    In.source = Shot.Firer.id;
    In.sourceType = sa::DamageSource::Ped;
    In.sourceIsFocusPlayer = false;
    In.weapon = Weapon;
    In.damage = Damage;
    In.piece = Piece;
    In.direction = static_cast<std::uint8_t>(Direction);
    In.timeInMilliseconds = Rules.timeInMilliseconds;
    In.victimInVehicle = PlayerInVehicle;
    const sa::WeaponInfo* Poor = WeaponTable.Get(Weapon, 1);
    In.weaponFireMelee = Poor && Poor->fire == sa::WeaponFire::Melee;
    const float Before = PedPhysics.health;
    FSaPlayerShotDamageHost Host(*this, Shot);
    sa::PedDamageEvent Event;
    const sa::GenerateDamageEventResult Result = sa::GenerateDamageEvent(In, Event, Host);
    UE_LOG(LogSaShotDamage, Display,
        TEXT("Shot damage: script ped %d shoots the player, %hs, damage %d, piece %d, direction %d, health %.1f -> %.1f%s%s."),
        Shot.Name, sa::WeaponInfoTable::WeaponName(Weapon), Damage, Piece, Direction, Before, PedPhysics.health,
        Event.response.healthZero ? TEXT(", killed") : TEXT(""), Result.eventAdded ? TEXT("") : TEXT(" (no event)"));
    return Result.returned;
}
