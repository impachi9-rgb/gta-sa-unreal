#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "DamageAnim.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include <vector>

DEFINE_LOG_CATEGORY_STATIC(LogSaPedCombat, Log, All);

// The ambient peds' answer to damage and their melee fight (docs/notes/ped-combat.ru.md): the
// core decides in CEventHandler::ComputeDamageResponse whether a ped the player hit flees or
// fights (PedCombat.h); a ped that fights runs CTaskComplexKillPedOnFoot, whose
// CTaskSimpleFightingControl steers the ped's CTaskSimpleFight. This file gives each ped its
// TASK_SECONDARY_ATTACK and runs that fight after the ped's tasks, against the player's ped,
// through the existing damage code.

namespace
{
constexpr std::int32_t kThreatPlayer = 1; // the reactions' handle of the player's ped

const TCHAR* TaskName(std::int32_t Task)
{
    switch (Task)
    {
    case sa::ped_task::KillPedOnFoot: return TEXT("CTaskComplexKillPedOnFoot");
    case sa::ped_task::SmartFleeEntity: return TEXT("CTaskComplexSmartFleeEntity");
    case sa::ped_task::FleeEntity: return TEXT("CTaskComplexFleeEntity");
    case sa::ped_task::FleeAnyMeans: return TEXT("CTaskComplexFleeAnyMeans");
    case sa::ped_task::ComplexKillPedOnFootArmed: return TEXT("CTaskComplexKillPedOnFootArmed");
    case sa::ped_task::KillCriminal: return TEXT("CTaskComplexKillCriminal");
    case sa::ped_task::InformGroup: return TEXT("inform the group");
    case sa::ped_task::NoneQuiet: case sa::ped_task::None: return TEXT("nothing");
    case sa::ped_task::Duck: case sa::ped_task::DuckForever: return TEXT("CTaskSimpleDuck");
    case sa::ped_task::CarFleeScene: return TEXT("a flee in the vehicle");
    case 1003: return TEXT("CTaskComplexDestroyCar");
    default: return TEXT("a task");
    }
}

// A bone's world matrix (RpHAnimHierarchyGetMatrixArray's) from a clump and its frame parents.
sa::Matrix BoneMatrix(const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent, const sa::Matrix& M, int32 Bone)
{
    int32 Frame = INDEX_NONE;
    for (int32 I = 0; I < static_cast<int32>(Clump.frames.size()); ++I)
    {
        if (Clump.frames[I].boneId == Bone)
        {
            Frame = I;
        }
    }
    FTransform Global = FTransform::Identity;
    for (int32 I = Frame; I != INDEX_NONE && FrameParent.IsValidIndex(I); I = FrameParent[I])
    {
        const auto& B = Clump.frames[I];
        Global = Global * FTransform(FQuat(B.rotation.x, B.rotation.y, B.rotation.z, B.rotation.w),
                                     FVector(B.translation.x, B.translation.y, B.translation.z));
    }
    const auto Row = [&](const FVector& V) {
        return sa::Vector3{M.right.x * float(V.X) + M.forward.x * float(V.Y) + M.up.x * float(V.Z),
                           M.right.y * float(V.X) + M.forward.y * float(V.Y) + M.up.y * float(V.Z),
                           M.right.z * float(V.X) + M.forward.z * float(V.Y) + M.up.z * float(V.Z)};
    };
    sa::Matrix Result;
    Result.right = Row(Global.TransformVectorNoScale(FVector::XAxisVector));
    Result.forward = Row(Global.TransformVectorNoScale(FVector::YAxisVector));
    Result.up = Row(Global.TransformVectorNoScale(FVector::ZAxisVector));
    const FVector T = Global.GetTranslation();
    Result.position = sa::TransformPoint(M, {float(T.X), float(T.Y), float(T.Z)});
    return Result;
}

// The twelve bone spheres of a skinned ped (CPedModelInfo::AnimatePedColModelSkinnedWorld) from
// a clump and its frame parents, in world space.
sa::ColModel HitModel(const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent, const sa::Matrix& M)
{
    return sa::MakeFightPedHitModel([&](int32 Bone) { return BoneMatrix(Clump, FrameParent, M, Bone); });
}
}

// A bone's position in the world (CPed::GetBonePosition, RwV3dTransformPoints of the origin by
// the bone's matrix) for a ped drawn at matrix M.
sa::Vector3 SaPedBonePosition(const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent, const sa::Matrix& M,
    int32 Bone)
{
    return BoneMatrix(Clump, FrameParent, M, Bone).position;
}

// A bone's world matrix (rows right, up as forward, at as up, pos) for a ped drawn at matrix M:
// the script peds' drive-by (SaScriptPedDriveBy.cpp).
sa::Matrix SaPedBoneMatrix(const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent, const sa::Matrix& M,
    int32 Bone)
{
    return BoneMatrix(Clump, FrameParent, M, Bone);
}

// The bone spheres for the shots' line test (SaBootstrapWeapons.cpp).
sa::ColModel SaPedBoneHitModel(const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent, const sa::Matrix& M)
{
    return HitModel(Clump, FrameParent, M);
}

// The fight services of an ambient ped: an AI CTaskSimpleFight hits only the player's ped.
class FSaAiFightHost final : public sa::FightHost
{
public:
    FSaAiFightHost(ASaBootstrapGameMode& InGame, ASaBootstrapGameMode::FAmbientPedPhysics& InPed) : Game(InGame), Ped(InPed) {}
    ASaBootstrapGameMode& Game;
    ASaBootstrapGameMode::FAmbientPedPhysics& Ped;
    bool AnimGroupLoaded(int32 Group) override { return Game.EnsurePedAnimGroup(Group); }
    void AnimBlockReference(int32, bool) override {}
    void RequestAnimGroup(int32 Group) override { Game.EnsurePedAnimGroup(Group); }
    void Audio(int32 Event, float, float, int32 Entity, int32 Surface, int32 Delay) override
    {
        // The AI's swing and hit sounds (CAEPedAudioEntity of the ped) are not played.
        if (Event == 0x3C && Entity == -1)
        {
            UE_LOG(LogSaPedCombat, Display, TEXT("Ped combat: ambient ped %d strikes (fire time of the move)."), Ped.PopulationId);
        }
        if (Event >= 61 && Event <= 68)
        {
            UE_LOG(LogSaPedCombat, Display, TEXT("Ped combat: ambient ped %d strike touches entity %d (hit sound 0x%X)."),
                   Ped.PopulationId, Entity, Event);
        }
        UE_LOG(LogSaPedCombat, Verbose, TEXT("Ped combat: ped %d audio 0x%X, entity %d, surface/swing %d, delay %d."),
               Ped.PopulationId, Event, Entity, Surface, Delay);
    }
    // CTaskSimpleFight's CPed::Say of the ambient ped (CTX_GLOBAL_FIGHT on each control step).
    void Say(int32 Context) override { Game.AmbientPedSay(Ped.PopulationId, Context); }
    std::uint32_t Random() override { return Game.Random.Next(); }
    void Rumble(int32, int32) override {}
    void ExternalEvent(int32 Function, int32 Entity, const sa::Vector3&) override
    {
        UE_LOG(LogSaPedCombat, Verbose, TEXT("Ped combat: external event 0x%X on %d."), Function, Entity);
    }
    bool DamagePed(sa::FightEntity& Victim, int32 Weapon, int32 Amount, std::int16_t Piece, std::uint8_t Direction) override
    {
        if (Victim.id != Game.PedPhysics.worldId)
        {
            return false;
        }
        const bool Hit = Game.DamagePlayerFromPed(Ped, Weapon, Amount, Piece, Direction);
        Victim.health = Game.PedPhysics.health;
        return Hit;
    }
    void DamageVehicle(sa::FightEntity&, int32, float, std::int16_t, const sa::Vector3&, const sa::Vector3&) override {}
    void DamageObject(sa::FightEntity&, int32, float, const sa::Vector3&, const sa::Vector3&) override {}
    void ApplyForce(sa::FightEntity&, const sa::Vector3&, const sa::Vector3&, bool) override {}
};

void ASaBootstrapGameMode::SetupAmbientPedCombat(FAmbientPedPhysics& Physics)
{
    // A ped of CPopulation holds no weapon: slot 0, unarmed (CPed::CPed).
    Physics.CombatProfile.activeWeapon = Physics.Weapons.Active().type;
    const sa::WeaponInfo* Info = WeaponsLoaded ? WeaponTable.Get(Physics.CombatProfile.activeWeapon) : nullptr;
    Physics.CombatProfile.weaponMelee = !Info || Info->fire == sa::WeaponFire::Melee;
    Physics.Intelligence.reaction.meleeWeapon = Physics.CombatProfile.weaponMelee;
    Physics.Combat.defaultRange = MeleeTable.combos[0].range;
    Physics.Combat.fightRange = [this](const sa::FightTask& Fight) { return Fight.GetRange(MeleeTable); };
    FAmbientPedPhysics* Self = &Physics;
    Physics.Combat.abortFight = [this, Self](sa::FightTask& Fight, std::int32_t Priority) {
        sa::FightPed Ped{Self->State, Self->Weapons, Self->Context->clump};
        Ped.hasPlayerData = false;
        sa::FightInputs In;
        In.anims = &PedAnims;
        In.weapons = &WeaponTable;
        In.melee = &MeleeTable;
        FSaAiFightHost Host(*this, *Self);
        return Fight.MakeAbortable(Ped, In, Host, Priority);
    };
    Physics.Context->combat = &Physics.Combat;
    Physics.Context->combatProfile = &Physics.CombatProfile;
}

// CWeapon::GenerateDamageEvent of an ambient ped's punch on the player's ped: AffectsPed, the
// damage calculator, the damage animation and the event to the player's CPedIntelligence.
bool ASaBootstrapGameMode::DamagePlayerFromPed(FAmbientPedPhysics& Attacker, std::int32_t Weapon, std::int32_t Amount,
                                               std::int16_t Piece, std::uint8_t Direction)
{
    if (!PedIntelligence || !PedActor || PedIntelligence->Dying() || !Attacker.Combat.fight)
    {
        UE_LOG(LogSaPedCombat, Display, TEXT("Ped combat: ambient ped %d's hit on the player is dropped (no player ped or fight)."),
               Attacker.PopulationId);
        return false;
    }
    const sa::FightTask& Fight = *Attacker.Combat.fight;
    sa::PedDamageEvent Event;
    Event.source = Attacker.State.worldId;
    Event.sourceType = sa::DamageSource::Ped;
    Event.weapon = Weapon;
    Event.piece = Piece;
    Event.direction = Direction;
    Event.startTime = Timer.State().timeInMilliseconds;
    sa::PedDamageWorld& World = PedDamage;
    World.timeInMilliseconds = Event.startTime;
    World.rand = [this] { return static_cast<std::int32_t>(Random.Next()); };
    World.attacker = {};
    World.attacker.pedType = Attacker.State.pedType;
    World.attacker.fighting = true;
    World.attacker.fightMove = static_cast<std::uint8_t>(Fight.comboSet);
    World.attacker.fightHit = static_cast<std::uint8_t>(Fight.currentMove);
    // CPedGroups::AreInSameGroup(CJ, attacker) (0x5F7F40), read by AffectsPed at 0x4B383D: only a
    // member of CJ's gang shares his group. The world's default (true) made every ambient ped's
    // punch miss CJ (bug 269).
    World.sourceInSameGroup = IsPlayerGroupFollower(Attacker.PopulationId);
    if (!sa::DamageAffectsPed(PedPhysics, Event, World))
    {
        UE_LOG(LogSaPedCombat, Display, TEXT("Ped combat: ambient ped %d's hit does not affect the player (CEventDamage::AffectsPed)."),
               Attacker.PopulationId);
        return false;
    }
    const float Before = PedPhysics.health;
    sa::ComputeDamageResponse(PedPhysics, Event, static_cast<float>(Amount), false, true, World);
    sa::DamageAnimEvent Anim;
    Anim.weapon = Weapon;
    Anim.piece = Piece;
    Anim.direction = Direction;
    Anim.damageHealth = Event.response.damageHealth;
    Anim.damageArmour = Event.response.damageArmour;
    Anim.forceDeath = Event.response.forceDeath;
    sa::DamageAnimPed Target;
    Target.position = PedPhysics.matrix.position;
    Target.headZ = PedPhysics.matrix.position.z + 0.7f;
    Target.health = PedPhysics.health;
    Target.isStanding = PedPhysics.IsStanding();
    Target.moveState = PedPhysics.moveState;
    Target.pedState = PedPhysics.pedState;
    Target.isDucking = (PedPhysics.pedFlags[0] & 0x4000000) != 0;
    Target.hasActiveTask = PedIntelligence->HasActiveTask();
    Target.simplestTaskType = PedIntelligence->SimplestActiveTaskType();
    sa::DamageAnimSource Source;
    Source.present = Source.isPed = Source.fighting = true;
    Source.hasPlayerData = false;
    Source.position = Attacker.State.matrix.position;
    Source.comboSet = Fight.comboSet;
    Source.currentMove = Fight.currentMove;
    Source.comboSetFlag = Fight.IsComboSet(MeleeTable);
    Source.hitComboSetFlag = Fight.IsHitComboSet(MeleeTable);
    Source.comboAnimGroup = Fight.GetComboAnimGroupID(MeleeTable);
    sa::DamageAnimWorld AnimWorld;
    AnimWorld.timeInMilliseconds = Event.startTime;
    AnimWorld.firstComboAnimGroup = MeleeTable.combos[0].animGroup;
    AnimWorld.fatAndMuscleModifier = 1.0f; // a ped without player data
    AnimWorld.weaponFire = 0;
    AnimWorld.weaponDamage = WeaponTable.Get(Weapon)->damage;
    AnimWorld.rand = World.rand;
    const auto Reaction = PedPhysics.health < 1.f ? sa::ComputeDeathAnim(Anim, Target, Source, false, AnimWorld)
                                                  : sa::ComputeDamageAnim(Anim, Target, Source, false, AnimWorld);
    if (Reaction.forceApplied)
    {
        PedPhysics.moveSpeed.x += Reaction.force.x / PedPhysics.mass;
        PedPhysics.moveSpeed.y += Reaction.force.y / PedPhysics.mass;
        PedPhysics.moveSpeed.z += Reaction.force.z / PedPhysics.mass;
        PedPhysics.pedFlags[0] &= ~3u;
    }
    Event.fallDown = Anim.fallDown;
    Event.animGroup = Anim.animGroup;
    Event.animId = Anim.animId;
    Event.animBlend = Anim.animBlend;
    Event.animSpeed = Anim.animSpeed;
    if (PedPhysics.health >= 1.f && !Anim.fallDown && Anim.animId >= 0 && Anim.animId != 191 && Anim.animId != 192 &&
        EnsurePedAnimGroup(Anim.animGroup))
    {
        if (sa::AnimBlendAssociation* Association = PedAnims.BlendAnimation(PedClump, Anim.animGroup, Anim.animId, Anim.animBlend))
        {
            Association->speed = Anim.animSpeed;
            Association->SetCurrentTime(0.f);
            Association->flags |= sa::kAnimFinishAutoRemove;
            UE_LOG(LogSaPedCombat, Display, TEXT("Ped combat: the player plays hit reaction %d of group %d."), Anim.animId,
                   Anim.animGroup);
        }
    }
    // The player's own CEventGroup::Add: the player's decision maker (m_plyr) is not asked.
    PedIntelligence->AddDamageEvent(Event, PedDamage);
    UE_LOG(LogSaPedCombat, Display,
           TEXT("Ped combat: ambient ped %d hits the player, weapon %d, combo %d move %d, damage %.1f, health %.1f -> %.1f%s."),
           Attacker.PopulationId, Weapon, Fight.comboSet, Fight.currentMove, Event.response.TotalDamage(), Before,
           PedPhysics.health, Event.response.healthZero ? TEXT(", death") : TEXT(""));
    return true;
}

void ASaBootstrapGameMode::StepAmbientPedCombat(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped,
                                                sa::AnimBlendClump& Clump)
{
    sa::PedIntelligence& Intelligence = Physics.Intelligence;
    // -SaTestPedDecisionMaker=n: the test ped (-SaTestPedAt) answers with decision maker slot n
    // (2 R_Norm, 3 R_Tough, 4 R_Weak) instead of its pedstats one, for unattended checks.
    int32 Forced = INDEX_NONE;
    if (Physics.bStanding && !Physics.bDecisionMakerForced &&
        FParse::Value(SaCommandLine(), TEXT("SaTestPedDecisionMaker="), Forced))
    {
        Physics.bDecisionMakerForced = true;
        Intelligence.reaction.decisionMakerType = Forced;
        UE_LOG(LogSaPedCombat, Display, TEXT("Ped combat: test ped %d uses decision maker %d."), Ped.id, Forced);
    }
    // Each decision on damage from the player, once.
    if (Intelligence.lastDamageDecision >= 0 && Physics.LoggedDecisions == 0)
    {
        Physics.LoggedDecisions = 1;
        UE_LOG(LogSaPedCombat, Display,
               TEXT("Ped combat: ambient ped %d (model %d, decision maker %d) decides %d (%s) on CEventDamage from the player."),
               Ped.id, Ped.model, Intelligence.reaction.decisionMakerType, Intelligence.lastDamageDecision,
               TaskName(Intelligence.lastDamageDecision));
    }
    if (Physics.Combat.notPorted != 0 && Physics.Combat.notPorted != Physics.LoggedNotPorted)
    {
        Physics.LoggedNotPorted = Physics.Combat.notPorted;
        UE_LOG(LogSaPedCombat, Warning, TEXT("Ped combat: ambient ped %d wants task %d (%s), which is not ported."), Ped.id,
               Physics.Combat.notPorted, TaskName(Physics.Combat.notPorted));
    }
    if (Physics.Combat.giveWeapon != 0 && Physics.Weapons.Active().type == 0)
    {
        // GiveWeaponAtStartOfFight (gangs, criminals): CPed::GiveDelayedWeapon is not ported.
        UE_LOG(LogSaPedCombat, Warning, TEXT("Ped combat: ambient ped %d would get weapon %d at the start of the fight (not ported)."),
               Ped.id, Physics.Combat.giveWeapon);
        Physics.Combat.giveWeapon = 0;
    }
    sa::PedCombatAttack& Combat = Physics.Combat;
    if (!Combat.fight)
    {
        Physics.bFightLogged = false;
        return;
    }
    const bool Alive = Physics.State.pedState != 0x36 && Physics.State.pedState != 0x37 && !Physics.bDead;
    if (!Alive || Intelligence.ActiveTaskType() != sa::ped_task::KillPedOnFoot)
    {
        // No CTaskSimpleFightingControl any more: CTaskSimpleFight is made to end.
        Combat.abortFight(*Combat.fight, 2);
        Combat.fight.reset();
        UE_LOG(LogSaPedCombat, Display, TEXT("Ped combat: ambient ped %d ends its fight."), Ped.id);
        return;
    }
    if (!Physics.bFightLogged)
    {
        Physics.bFightLogged = true;
        UE_LOG(LogSaPedCombat, Display, TEXT("Ped combat: ambient ped %d starts a CTaskSimpleFight against the player, %.2f m away."),
               Ped.id, FVector::Dist(FVector(Physics.State.matrix.position.x, Physics.State.matrix.position.y, 0),
                                     FVector(PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, 0)));
    }
    // The fight's target this step: the player's ped with its bone spheres.
    std::vector<sa::ColModel> Models;
    Models.reserve(1);
    sa::FightEntity Player;
    Player.id = PedPhysics.worldId;
    Player.type = 3;
    Player.matrix = PedPhysics.matrix;
    Player.isPlayer = true;
    Player.health = PedPhysics.health;
    Player.alive = !PedIntelligence || !PedIntelligence->Dying();
    Player.standing = PedPhysics.IsStanding();
    Player.currentRotation = PedPhysics.currentRotation;
    Player.collisionEnabled = (PedPhysics.entityFlags & sa::PedEntityFlag::kUsesCollision) != 0;
    if (PedActor)
    {
        Models.push_back(HitModel(PedClump, PedFrameParent, PedPhysics.matrix));
        Player.collision = &Models.back();
        Player.collisionSpheresInWorldSpace = true;
    }
    Combat.target = Player;
    Combat.fight->target = Player;
    if (Player.collision && Combat.fight->anim && Combat.fight->currentMove >= 0 && Combat.fight->currentMove < 5)
    {
        // Diagnostic (bug 269, Verbose): where this move would strike against CJ's bone spheres.
        const auto& Combo = MeleeTable.combos[Combat.fight->comboSet];
        const std::int32_t Level = Combo.hitLevel[Combat.fight->currentMove];
        if (Level >= 0 && Level < static_cast<std::int32_t>(MeleeTable.levels.size()) && Physics.LoggedStrikeMove != Combat.fight->currentMove)
        {
            Physics.LoggedStrikeMove = Combat.fight->currentMove;
            const auto& O = MeleeTable.levels[Level];
            const sa::Vector3 At = sa::TransformPoint(Physics.State.matrix, {O.x, O.y, O.z});
            float Nearest = 1e9f;
            for (const auto& S : Player.collision->spheres)
            {
                const float D = FMath::Sqrt(FMath::Square(S.centre.x - At.x) + FMath::Square(S.centre.y - At.y) + FMath::Square(S.centre.z - At.z)) - S.radius;
                Nearest = FMath::Min(Nearest, D);
            }
            UE_LOG(LogSaPedCombat, Verbose,
                   TEXT("Ped combat: ambient ped %d move %d strikes at %.2f, %.2f, %.2f (radius %.2f); CJ's nearest sphere %.2f m off, his centre %.2f, %.2f, %.2f, ped at %.2f, %.2f, %.2f heading %.2f."),
                   Ped.id, Combat.fight->currentMove, At.x, At.y, At.z, Combo.radius[Combat.fight->currentMove], Nearest,
                   Player.collision->sphereCentre.x, Player.collision->sphereCentre.y, Player.collision->sphereCentre.z,
                   Physics.State.matrix.position.x, Physics.State.matrix.position.y, Physics.State.matrix.position.z,
                   Physics.State.currentRotation);
        }
    }
    sa::FightPed Fighter{Physics.State, Physics.Weapons, Clump};
    Fighter.animGroup = Streamed ? Streamed->PedModelAnimGroups.FindRef(Ped.model) : 0;
    Fighter.hasPlayerData = false;
    Fighter.fightingStyle = Physics.CombatProfile.fightingStyle;
    sa::FightInputs In;
    In.anims = &PedAnims;
    In.weapons = &WeaponTable;
    In.melee = &MeleeTable;
    In.timeStep = Timer.State().timeStep;
    In.timeInMilliseconds = Timer.State().timeInMilliseconds;
    In.nearbyPeds = std::span<sa::FightEntity>(&Player, 1);
    In.mouse3rdPerson = false;
    FSaAiFightHost Host(*this, Physics);
    const std::int8_t Before = Combat.fight->currentMove;
    if (Combat.fight->ProcessPed(Fighter, In, Host))
    {
        Combat.fight.reset();
        return;
    }
    if (Combat.fight->anim && Combat.fight->currentMove != Before && Combat.fight->currentMove >= 0)
    {
        ++Physics.LoggedAttacks;
        UE_LOG(LogSaPedCombat, Display, TEXT("Ped combat: ambient ped %d attacks, combo %d move %d (command %d)."), Ped.id,
               Combat.fight->comboSet, Combat.fight->currentMove, Combat.lastCommand);
    }
}
