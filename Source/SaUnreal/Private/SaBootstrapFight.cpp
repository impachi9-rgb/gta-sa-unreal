#include "SaBootstrapGameMode.h"
#include "FightAudio.h"
#include "SaScenarioSequence.h"
#include "DamageAnim.h"
#include "VehicleDamage.h"
#include <algorithm>
#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaFight, Log, All);

class FSaPedFightHost final : public sa::FightHost
{
public:
    explicit FSaPedFightHost(ASaBootstrapGameMode& In) : Game(In) {}
    ASaBootstrapGameMode& Game;
    bool AnimGroupLoaded(int32 Group) override { return Game.EnsurePedAnimGroup(Group); }
    void AnimBlockReference(int32, bool) override {} // host keeps loaded blocks until level teardown
    void RequestAnimGroup(int32 Group) override { Game.EnsurePedAnimGroup(Group); }
    void Audio(int32 Event, float Volume, float Speed, int32 Entity, int32 Surface, int32 Delay) override
    {
        UE_LOG(LogSaFight, Verbose, TEXT("Fight: audio 0x%X, entity %d, surface/swing %d, delay %d."), Event, Entity,
               Surface, Delay);
        const bool bVictimPed = Game.Streamed && Game.Streamed->AmbientPedWorldIds.Contains(Entity);
        if (Event >= 61 && Event <= 68)
        {
            // CAEPedAudioEntity::HandlePedHit (0x4E1CC0): the hit sound of a strike that touched.
            UE_LOG(LogSaFight, Display, TEXT("Fight: hit sound 0x%X on %s %d, %d sounds."), Event,
                   bVictimPed ? TEXT("ped") : TEXT("entity"), Entity,
                   static_cast<int32>(sa::FightSounds(Game.PedWeaponSlots.Active().type, Event, bVictimPed, Surface, 0.f, 0.f,
                                                      [](std::int32_t A, std::int32_t) { return A; }).size()));
        }
        if (Game.Audio)
        {
            Game.Audio->PlayerMeleeAudio(Game.PedWeaponSlots.Active().type, Event, Volume, Speed,
                                         Game.Streamed && Game.Streamed->AmbientPedWorldIds.Contains(Entity), Surface,
                                         Delay);
        }
    }
    void Say(int32 Context) override
    {
        if (Game.Audio)
            Game.Audio->PlayerTaskAudio(0, Context, -1);
    }
    std::uint32_t Random() override { return Game.Random.Next(); }
    void Rumble(int32, int32) override {}
    void ExternalEvent(int32 Function, int32 Entity, const sa::Vector3& Point) override
    {
        if (Function == 0x542800 && Game.PedPhysicsWorld)
        {
            auto& Object = Game.PedPhysicsWorld->Object(Entity);
            Object.entityFlags &= ~(sa::PedEntityFlag::kIsStatic | 0x40000u);
            Game.PedPhysicsWorld->AddToMovingList(Entity);
        }
        if (Function == 0x49EB00)
        {
            MeleeBlood(Entity, Point);
            return;
        }
        UE_LOG(LogSaFight, Verbose, TEXT("Fight: external event 0x%X on %d (AI/particles/glass boundary)."), Function,
               Entity);
    }
    // CTaskSimpleFight::FightHitPed's blood (0x61CF90..0x61D068): toward the attacker, 8 particles;
    // a sharp weapon (combo sets 8..12) on a living ped 16, half as fast again; on a dead one
    // straight up (0, 0, 2).
    void MeleeBlood(int32 Entity, const sa::Vector3& Point)
    {
        const int32* Id = Game.Streamed ? Game.Streamed->AmbientPedWorldIds.Find(Entity) : nullptr;
        auto* Found = Id ? Game.Streamed->AmbientPeds.Find(*Id) : nullptr;
        if (!Found || !*Found || !(*Found)->Physics || !Game.PedFightTask)
        {
            return;
        }
        const sa::PedPhysicsState& Victim = (*Found)->Physics->State;
        const sa::Vector3& From = Game.PedPhysics.matrix.position;
        sa::Vector3 Direction{From.x - Victim.matrix.position.x, From.y - Victim.matrix.position.y,
                              From.z - Victim.matrix.position.z};
        const float Length = std::sqrt(Direction.x * Direction.x + Direction.y * Direction.y + Direction.z * Direction.z);
        if (Length > 0.f)
        {
            // CVector::Normalise (0x59C910).
            const float Inverse = 1.f / Length;
            Direction = {Direction.x * Inverse, Direction.y * Inverse, Direction.z * Inverse};
        }
        else
        {
            Direction = {1.f, 0.f, 0.f};
        }
        const bool bAlive = Victim.pedState != 0x36 && Victim.pedState != 0x37; // CPed::IsAlive
        if (!bAlive)
        {
            Direction = {0.f, 0.f, 2.f};
        }
        int32 Count = 8;
        const int32 Set = Game.PedFightTask->comboSet;
        if (Set >= 8 && Set <= 12 && bAlive)
        {
            Count = 16;
            Direction = {Direction.x * 1.5f, Direction.y * 1.5f, Direction.z * 1.5f};
        }
        else if (Set >= 8 && Set <= 12)
        {
            Count = 16;
        }
        Game.AddBlood(Point, Direction, Count, Victim.contactSurfaceBrightness, TEXT("melee"));
    }
    bool DamagePed(sa::FightEntity& Victim, int32 Weapon, int32 Amount, std::int16_t Piece,
                   std::uint8_t Direction) override
    {
        if (!Game.Streamed)
            return false;
        const int32* Id = Game.Streamed->AmbientPedWorldIds.Find(Victim.id);
        auto* Found = Id ? Game.Streamed->AmbientPeds.Find(*Id) : nullptr;
        if (!Found || !(*Found)->Physics)
            return false;
        auto& Ambient = **Found;
        auto& Physics = *Ambient.Physics;
        auto& Ped = Physics.State;
        if (Ped.pedState == 0x36 || Ped.pedState == 0x37)
            return false;
        sa::PedDamageEvent Event;
        Event.source = Game.PedPhysics.worldId;
        Event.sourceType = sa::DamageSource::Ped;
        Event.weapon = Weapon;
        Event.piece = Piece;
        Event.direction = Direction;
        Event.startTime = Game.Timer.State().timeInMilliseconds;
        auto& World = Physics.Damage;
        World.playerPed = sa::PedDamageWorld::PlayerPed::Other;
        World.sourceInSameGroup = false;
        World.timeInMilliseconds = Event.startTime;
        World.rand = [this] { return static_cast<std::int32_t>(Random()); };
        World.attacker.isPlayer = World.attacker.isFocusPlayer = true;
        World.attacker.pedType = 0;
        World.attacker.fighting = true;
        World.attacker.fightMove = static_cast<std::uint8_t>(Game.PedFightTask->comboSet);
        World.attacker.fightHit = static_cast<std::uint8_t>(Game.PedFightTask->currentMove);
        if (!sa::DamageAffectsPed(Ped, Event, World))
            return false;
        const float Before = Ped.health;
        sa::ComputeDamageResponse(Ped, Event, static_cast<float>(Amount), false, true, World);
        sa::DamageAnimEvent Anim;
        Anim.weapon = Weapon;
        Anim.piece = Piece;
        Anim.direction = Direction;
        Anim.damageHealth = Event.response.damageHealth;
        Anim.damageArmour = Event.response.damageArmour;
        Anim.forceDeath = Event.response.forceDeath;
        sa::DamageAnimPed Target;
        Target.position = Ped.matrix.position;
        Target.headZ = Physics.Context->headZ;
        Target.health = Ped.health;
        Target.isStanding = Ped.IsStanding();
        Target.moveState = Ped.moveState;
        Target.pedState = Ped.pedState;
        Target.isDucking = (Ped.pedFlags[0] & 0x4000000) != 0;
        Target.hasActiveTask = Physics.Intelligence.HasActiveTask();
        Target.simplestTaskType = Physics.Intelligence.SimplestActiveTaskType();
        sa::DamageAnimSource Source;
        Source.present = Source.isPed = Source.hasPlayerData = Source.fighting = true;
        Source.position = Game.PedPhysics.matrix.position;
        Source.comboSet = Game.PedFightTask->comboSet;
        Source.currentMove = Game.PedFightTask->currentMove;
        Source.comboSetFlag = Game.PedFightTask->IsComboSet(Game.MeleeTable);
        Source.hitComboSetFlag = Game.PedFightTask->IsHitComboSet(Game.MeleeTable);
        Source.comboAnimGroup = Game.PedFightTask->GetComboAnimGroupID(Game.MeleeTable);
        sa::DamageAnimWorld AnimWorld;
        AnimWorld.timeInMilliseconds = Event.startTime;
        AnimWorld.firstComboAnimGroup = Game.MeleeTable.combos[0].animGroup;
        AnimWorld.fatAndMuscleModifier = Game.PlayerStats.GetFatAndMuscleModifier(4);
        AnimWorld.weaponFire = 0;
        AnimWorld.weaponDamage = Game.WeaponTable.Get(Weapon)->damage;
        AnimWorld.rand = World.rand;
        const auto Reaction = Ped.health < 1.f ? sa::ComputeDeathAnim(Anim, Target, Source, false, AnimWorld)
                                               : sa::ComputeDamageAnim(Anim, Target, Source, false, AnimWorld);
        if (Reaction.forceApplied)
        {
            Ped.moveSpeed.x += Reaction.force.x / Ped.mass;
            Ped.moveSpeed.y += Reaction.force.y / Ped.mass;
            Ped.moveSpeed.z += Reaction.force.z / Ped.mass;
            Ped.pedFlags[0] &= ~3u;
        }
        Event.fallDown = Anim.fallDown;
        Event.animGroup = Anim.animGroup;
        Event.animId = Anim.animId;
        Event.animBlend = Anim.animBlend;
        Event.animSpeed = Anim.animSpeed;
        if (Ped.health >= 1.f && !Anim.fallDown && Anim.animId >= 0 && Anim.animId != 191 && Anim.animId != 192 &&
            Game.EnsurePedAnimGroup(Anim.animGroup))
        {
            auto* Association =
                Game.PedAnims.BlendAnimation(Ambient.Clump, Anim.animGroup, Anim.animId, Anim.animBlend);
            if (Association)
            {
                Association->speed = Anim.animSpeed;
                Association->SetCurrentTime(0.f);
                Association->flags |= sa::kAnimFinishAutoRemove;
            }
        }
        // The source is the player's ped, the reactions' threat 1 (the decision of the
        // CEventDamage and ComputePersonalityResponseToDamage, PedCombat.h).
        Physics.Intelligence.AddDamageEvent(*Physics.Context, Event, World, {sa::PedThreat::Kind::Ped, 1});
        Victim.health = Ped.health;
        Victim.hasHitReaction = sa::RpAnimBlendClumpGetAssociation(Ambient.Clump, 0xDC) != nullptr;
        UE_LOG(LogSaFight, Display,
               TEXT("Fight: hit ped %d, weapon %d, combo %d move %d, damage %.1f, health %.1f -> %.1f%s."),
               Physics.PopulationId, Weapon, Source.comboSet, Source.currentMove, Event.response.TotalDamage(), Before,
               Ped.health, Event.response.healthZero ? TEXT(", death") : TEXT(""));
        return true;
    }
    void DamageVehicle(sa::FightEntity& Victim, int32 Weapon, float Amount, std::int16_t Piece,
                       const sa::Vector3& Point, const sa::Vector3& Direction) override
    {
        auto* Found = Game.PedVehicleEntities.Find(Victim.id);
        ASaVehicle* Car = Found ? Found->Get() : nullptr;
        if (!Car)
            return;
        Car->FightDamage(Amount, Piece, Game.PedPhysics.worldId, Point, Direction, Weapon);
        Victim.health = Car->Physics().health;
        UE_LOG(LogSaFight, Display, TEXT("Fight: hit car %d, weapon %d, force %.3f, health %.1f."), Victim.id, Weapon,
               Amount, Victim.health);
    }
    void DamageObject(sa::FightEntity& Victim, int32 Weapon, float Amount, const sa::Vector3&,
                      const sa::Vector3&) override
    {
        UE_LOG(LogSaFight, Display, TEXT("Fight: ObjectDamage event, object %d, weapon %d, damage %.1f."), Victim.id,
               Weapon, Amount);
    }
    void ApplyForce(sa::FightEntity& Victim, const sa::Vector3& Force, const sa::Vector3& Point, bool Turn) override
    {
        sa::ApplyFightObjectForce(*Game.PedPhysicsWorld, Victim.id, Force, Point, Turn);
    }
};

void ASaBootstrapGameMode::AbortPedFight()
{
    if (!PedFightTask)
        return;
    sa::FightPed Ped{PedPhysics, PedWeaponSlots, PedClump};
    Ped.animGroup = PedAnimGroup;
    sa::FightInputs In;
    In.anims = &PedAnims;
    In.weapons = &WeaponTable;
    In.melee = &MeleeTable;
    FSaPedFightHost Host(*this);
    PedFightTask->MakeAbortable(Ped, In, Host, 2);
    PedFightTask.reset();
}

void ASaBootstrapGameMode::UpdatePedFight(bool OnFoot)
{
    if (!OnFoot || PedIntelligence->Dying())
    {
        AbortPedFight();
        return;
    }
    // CPad::MeleeAttackJustDown (0x540390): the fire button's edge is 1; with its argument set
    // (CTaskSimplePlayerOnFoot::ProcessPlayerWeapon passes it while the player targets: the
    // target button held, m_pTargetedObject is not ported) the sprint button's edge is 2, the
    // jump button held is 3 (the block, command 2) and the enter button's edge is 4 (the kick,
    // command 12). Without a fight task only 1, 3 and 4 create one (0x685E6E..0x685F0A); the
    // chainsaw's held button (GetMeleeAttack, 0x685F0C) only drives a task that exists.
    const std::int8_t MeleeCommand = PedPad.MeleeAttackJustDown(PedPad.GetTarget());
    if (MeleeCommand != 0 && MeleeCommand != 3)
    {
        UE_LOG(LogSaFight, Display, TEXT("Fight: pad command %d (target button %d), fight task %d."), MeleeCommand,
            PedPad.GetTarget() ? 1 : 0, PedFightTask ? 1 : 0);
    }
    if (!PedFightTask && !PedAutoFight && MeleeCommand != 1 && MeleeCommand != 3 && MeleeCommand != 4)
    {
        return;
    }
    auto& Control = PedPlayer.State();
    PedPhysics.currentRotation = Control.currentRotation;
    PedPhysics.aimingRotation = Control.aimingRotation;
    PedPhysics.moveState = static_cast<int32>(Control.moveState);
    sa::FightPed Ped{PedPhysics, PedWeaponSlots, PedClump};
    Ped.animGroup = PedAnimGroup;
    Ped.moveBlendRatio = Control.moveBlendRatio;
    // CPlayerPedData +0x0C / +0x10: PlayerControlFighter's stance step, the task's move clips.
    Ped.moveX = Control.fightMoveX;
    Ped.moveY = Control.fightMoveY;
    Ped.attackSpeedModifier = PlayerStats.GetFatAndMuscleModifier(3);
    Ped.damageModifier = PlayerStats.GetFatAndMuscleModifier(4);
    std::vector<sa::FightEntity> Peds, Cars, Objects;
    std::vector<sa::ColModel> HitModels;
    if (Streamed)
    {
        HitModels.reserve(Streamed->AmbientPeds.Num());
        Peds.reserve(Streamed->AmbientPeds.Num());
        for (auto& Pair : Streamed->AmbientPeds)
        {
            auto& Ambient = *Pair.Value;
            if (!Ambient.Physics)
                continue;
            const auto& State = Ambient.Physics->State;
            const auto& M = State.matrix;
            const auto* Model = Streamed->AmbientPedModels.Find(Ambient.Model);
            if (!Model || !Model->bValid)
                continue;
            HitModels.push_back(sa::MakeFightPedHitModel(
                [&](int32 Bone)
                {
                    int32 Frame = INDEX_NONE;
                    for (int32 I = 0; I < static_cast<int32>(Ambient.Clump.frames.size()); ++I)
                        if (Ambient.Clump.frames[I].boneId == Bone)
                            Frame = I;
                    FTransform Global = FTransform::Identity;
                    for (int32 I = Frame; I != INDEX_NONE && Model->FrameParent.IsValidIndex(I);
                         I = Model->FrameParent[I])
                    {
                        const auto& B = Ambient.Clump.frames[I];
                        Global = Global * FTransform(FQuat(B.rotation.x, B.rotation.y, B.rotation.z, B.rotation.w),
                                                     FVector(B.translation.x, B.translation.y, B.translation.z));
                    }
                    const auto ToWorld = [&](const FVector& V)
                    { return sa::TransformPoint(M, {float(V.X), float(V.Y), float(V.Z)}); };
                    sa::Matrix Result;
                    const FVector X = Global.TransformVectorNoScale(FVector::XAxisVector),
                                  Y = Global.TransformVectorNoScale(FVector::YAxisVector),
                                  Z = Global.TransformVectorNoScale(FVector::ZAxisVector);
                    const auto Row = [&](const FVector& V)
                    {
                        return sa::Vector3{M.right.x * float(V.X) + M.forward.x * float(V.Y) + M.up.x * float(V.Z),
                                           M.right.y * float(V.X) + M.forward.y * float(V.Y) + M.up.y * float(V.Z),
                                           M.right.z * float(V.X) + M.forward.z * float(V.Y) + M.up.z * float(V.Z)};
                    };
                    Result.right = Row(X);
                    Result.forward = Row(Y);
                    Result.up = Row(Z);
                    Result.position = ToWorld(Global.GetTranslation());
                    return Result;
                }));
            sa::FightEntity E;
            E.id = State.worldId;
            E.matrix = M;
            E.collision = &HitModels.back();
            E.collisionSpheresInWorldSpace = true;
            E.health = State.health;
            E.alive = State.pedState != 0x36 && State.pedState != 0x37;
            E.standing = State.IsStanding();
            E.currentRotation = State.currentRotation;
            E.collisionEnabled = (State.entityFlags & sa::PedEntityFlag::kUsesCollision) != 0;
            Peds.push_back(E);
        }
    }
    for (auto& Pair : PedVehicleEntities)
    {
        ASaVehicle* Car = Pair.Value.Get();
        if (!Car || Car->Physics().kind != sa::VehicleKind::Automobile)
            continue;
        sa::FightEntity E;
        E.id = Pair.Key;
        E.type = 2;
        E.matrix = Car->Physics().matrix;
        E.health = Car->Physics().health;
        E.collision = &Collision.Model(Collision.BuildingAt(Pair.Key).model);
        E.mass = Car->Physics().mass;
        Cars.push_back(E);
    }
    for (auto& Pair : ObjectRenderIndex)
    {
        if (!Collision.InWorld(Pair.Key) || !PedDummies.IsObject(Pair.Key))
            continue;
        const auto& B = Collision.BuildingAt(Pair.Key);
        const auto& O = PedPhysicsWorld->Object(Pair.Key);
        const auto D = B.matrix.position;
        const auto P = PedPhysics.matrix.position;
        if ((D.x - P.x) * (D.x - P.x) + (D.y - P.y) * (D.y - P.y) + (D.z - P.z) * (D.z - P.z) > 25.f)
            continue;
        sa::FightEntity E;
        E.id = Pair.Key;
        E.type = 4;
        E.matrix = B.matrix;
        E.collision = &Collision.Model(B.model);
        E.staticObject = (O.entityFlags & sa::PedEntityFlag::kIsStatic) != 0;
        E.movingComponent = (O.entityFlags & 0x40000) != 0;
        E.disableCollisionForce = (O.physicalFlags & 4) != 0;
        E.disableZ = (O.physicalFlags & 0x80) != 0;
        E.colDamageEffect = O.colDamageEffect;
        E.objectUprootLimit = O.info.uprootLimit;
        E.objectCollisionDamageMultiplier = O.info.colDamageMultiplier;
        Objects.push_back(E);
    }
    const auto Sort = [&](auto& Entries)
    {
        const auto& P = PedPhysics.matrix.position;
        std::stable_sort(Entries.begin(), Entries.end(),
                         [&](const auto& A, const auto& B)
                         {
                             const auto Distance = [&](const auto& E)
                             {
                                 const auto& V = E.matrix.position;
                                 return (V.x - P.x) * (V.x - P.x) + (V.y - P.y) * (V.y - P.y) +
                                        (V.z - P.z) * (V.z - P.z);
                             };
                             return Distance(A) < Distance(B);
                         });
    };
    Sort(Peds);
    Sort(Cars);
    sa::FightInputs In;
    In.anims = &PedAnims;
    In.weapons = &WeaponTable;
    In.melee = &MeleeTable;
    In.timeStep = Timer.State().timeStep;
    In.timeInMilliseconds = Timer.State().timeInMilliseconds;
    In.nearbyPeds = Peds;
    In.nearbyVehicles = Cars;
    In.nearbyObjects = Objects;
    In.cameraFront = PedCameraForward;
    In.padTarget = PedPad.GetTarget();
    FSaPedFightHost Host(*this);
    sa::PlayerFightInputs Buttons;
    Buttons.attack = PedPad.disablePlayerControls == 0 && PedPad.newState.buttonCircle != 0;
    Buttons.attackJustDown = Buttons.attack && !PedPad.oldState.buttonCircle;
    // -SaPedFight queues the fire command on every step.
    Buttons.meleeCommand = PedAutoFight ? 1 : MeleeCommand;
    Buttons.sprint = PedPad.GetSprint();
    const bool Had = PedFightTask != nullptr;
    sa::ProcessPlayerFight(Ped, PedFightTask, Buttons, In, Host);
    if (!Had && PedFightTask)
        UE_LOG(LogSaFight, Display, TEXT("Fight: task starts, weapon %d, pad command %d (target button %d)."),
            PedWeaponSlots.Active().type, Buttons.meleeCommand, PedPad.GetTarget() ? 1 : 0);
    if (PedFightTask && PedFightTask->ProcessPed(Ped, In, Host))
        PedFightTask.reset();
    // A new attack clip (the swing, with or without a target in reach): its combo set and move.
    static const sa::AnimBlendAssociation* LastAttack = nullptr;
    const sa::AnimBlendAssociation* Attack = PedFightTask ? PedFightTask->anim : nullptr;
    if (Attack && Attack != LastAttack)
    {
        UE_LOG(LogSaFight, Display, TEXT("Fight: attack combo %d move %d, clip %d of group %d, %d ped targets in reach list."),
            PedFightTask->comboSet, PedFightTask->currentMove, Attack->animId, Attack->groupId, static_cast<int32>(Peds.size()));
    }
    LastAttack = Attack;
    // -SaFightAnimTrace (checks only): every step with an attack clip, its blend and time and the
    // strongest other whole-body clip, to see whether something else fades the swing out.
    const bool bAnimTrace = Attack && FParse::Param(SaCommandLine(), TEXT("SaFightAnimTrace"));
    if (bAnimTrace && Attack)
    {
        const sa::AnimBlendAssociation* Other = nullptr;
        for (const sa::AnimBlendAssociation& A : PedClump.associations)
        {
            if (&A != Attack && !(A.flags & sa::kAnimPartial) && (!Other || A.blendAmount > Other->blendAmount))
                Other = &A;
        }
        UE_LOG(LogSaFight, Display,
            TEXT("Fight anim: clip %d blend %.3f delta %.2f time %.3f; strongest other clip %d group %d blend %.3f delta %.2f; target button %d."),
            Attack->animId, Attack->blendAmount, Attack->blendDelta, Attack->currentTime, Other ? Other->animId : -1,
            Other ? Other->groupId : -1, Other ? Other->blendAmount : 0.f, Other ? Other->blendDelta : 0.f,
            PedPad.GetTarget() ? 1 : 0);
    }
    Control.aimingRotation = PedPhysics.aimingRotation;
    Control.moveState = static_cast<sa::PedMoveState>(PedPhysics.moveState);
    Control.moveBlendRatio = Ped.moveBlendRatio;
    Control.fightMoveX = Ped.moveX;
    Control.fightMoveY = Ped.moveY;
}

bool ASaBootstrapGameMode::PedFighterControl(const sa::PlayerControlInputs& In)
{
    sa::FighterInputs Fighter;
    Fighter.timeStep = In.timeStep;
    Fighter.cameraOrientation = In.cameraOrientation;
    Fighter.mouse3rdPerson = MenuSettings.controlMethod == 0;
    Fighter.canDuck = In.canDuck;
    const sa::WeaponInfo* Info = WeaponTable.Get(PedWeaponSlots.Active().type);
    Fighter.weaponFires = Info && Info->fire != sa::WeaponFire::Melee;
    Fighter.lastCommand = PedFightTask->lastCommand;
    // CPed::m_pTargetedObject (the lock-on of the target button) is not ported: no target, the
    // free stance of the mouse's target button.
    Fighter.hasTarget = false;
    const sa::Matrix& M = PedPhysics.matrix;
    Fighter.rightX = M.right.x;
    Fighter.rightY = M.right.y;
    Fighter.rightZ = M.right.z;
    Fighter.forwardX = M.forward.x;
    Fighter.forwardY = M.forward.y;
    Fighter.forwardZ = M.forward.z;
    Fighter.positionX = M.position.x;
    Fighter.positionY = M.position.y;
    Fighter.positionZ = M.position.z;
    static bool bLoggedTarget = false;
    if (!bLoggedTarget)
    {
        bLoggedTarget = true;
        UE_LOG(LogSaFight, Display,
            TEXT("Fight: PlayerControlFighter runs without CPed::m_pTargetedObject (the lock-on is not ported): no walk-away at 4 m."));
    }
    const sa::FighterOutputs Move = PedPlayer.PlayerControlFighter(PedPad, Fighter);
    if (Move.command >= 0)
    {
        PedFightTask->ControlFight(nullptr, static_cast<std::uint8_t>(Move.command));
    }
    return Move.duckRequested;
}
