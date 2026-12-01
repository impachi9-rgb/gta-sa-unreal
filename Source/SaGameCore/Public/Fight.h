#pragma once

#include "UseGun.h"
#include "Collision.h"
#include <functional>
#include <span>

// Player melee from the reviewed 1.0 US instructions. Addresses and host boundaries:
// docs/notes/melee.ru.md. MeleeData owns the existing 0x88-byte combo records.
namespace sa {

// CStats::GetFatAndMuscleModifier cases 3 (0x559C25) and 4 (0x559C61).
SA_CORE_API float FightSpeedModifier(float fat, float muscle);
SA_CORE_API float FightDamageModifier(float fat, float muscle);

namespace fight_command {
inline constexpr std::int8_t None = 0, End = 1, Block = 2, Forward = 3, Left = 4, Back = 5, Right = 6, HitLeft = 7,
                             HitRight = 8, HitBack = 9, HitFront = 10, Attack = 11, AttackStyle = 12,
                             AttackAlternate = 13, AttackSpecial = 14, EndLeisure = 15, WalkAway = 16, RunAway = 17,
                             EndDuck = 18;
}

struct FightEntity {
    std::int32_t id{-1};
    std::uint8_t type{3}; // CEntity type: ped 3, vehicle 2, object 4
    Matrix matrix;
    ColModel* collision{};
    bool isPlayer{}, alive{true}, standing{true}, ducking{}, collisionEnabled{true};
    bool collisionSpheresInWorldSpace{}, gettingUp{}, fallAnimationPlaying{};
    float health{100.f}, mass{80.f};
    float currentRotation{};
    std::int32_t lastWeaponDamage{-1}, lastDamageEntity{-1};
    std::uint8_t vehicleOccupants{};
    bool hasHitReaction{};
    std::int32_t wantedLevel{}; // CPlayerPed::GetWantedLevel of a player (ChooseAttackAI)
    std::uint8_t colDamageEffect{};
    bool staticObject{}, disableCollisionForce{}, movingComponent{}, disableZ{};
    float objectUprootLimit{}, objectCollisionDamageMultiplier{1.f};
    Vector3 moveSpeed{};
};

struct FightPed {
    PedPhysicsState& physics;
    PedWeapons& weapons;
    AnimBlendClump& clump;
    std::int32_t animGroup{};
    std::int32_t swimmingMoveState{1};
    std::uint8_t fightingStyle{4}, allowedMoves{255};
    float moveX{}, moveY{}, moveBlendRatio{};
    bool hasPlayerData{true}, adrenaline{};
    float attackSpeedModifier{1.f}, damageModifier{1.f}, npcUnarmedDamage{1.f};
    bool IsPlayer() const { return physics.pedType == 0 || physics.pedType == 1; }
};

struct FightInputs {
    float timeStep{1.f};
    std::uint32_t timeInMilliseconds{};
    const AnimManager* anims{};
    const WeaponInfoTable* weapons{};
    const MeleeData* melee{};
    std::span<FightEntity> nearbyPeds, nearbyVehicles, nearbyObjects;
    bool mouse3rdPerson{true}, padTarget{};
    bool kickingWhenDown{true}; // CLocalisation::KickingWhenDown, true in the US settings
    Vector3 cameraFront{0, 1, 0};
};

// CTaskSimpleFight::ChooseAttackAI (0x624A40) on its inputs: the combo's flags byte (+0x84),
// masked by the ped's allowed moves for combo sets 5..7, one rand(), whether the target spares
// the heavy hit (a ped with player data, a wanted level above 0 and more than 20 health, read
// only under the flag 0x40) and FindTargetOnGround, asked only when the heavy hit is not taken.
SA_CORE_API std::int16_t ChooseAttackAIMove(std::uint8_t comboFlags, std::int8_t comboSet, std::uint8_t allowedMoves,
                                            bool targetSparesHeavy, std::int32_t rand,
                                            const std::function<bool()>& onGround);

// CPedModelInfo::AnimatePedColModelSkinnedWorld (0x4C7170): the twelve stock bone spheres.
SA_CORE_API ColModel MakeFightPedHitModel(const std::function<Matrix(std::int32_t)>& boneMatrix);

SA_CORE_API void ApplyFightObjectForce(PedPhysicsWorld& world, std::int32_t entity, const Vector3& force,
                                       const Vector3& point, bool turn);

class SA_CORE_API FightHost {
public:
    virtual ~FightHost() = default;
    virtual bool AnimGroupLoaded(std::int32_t group) = 0;
    virtual void AnimBlockReference(std::int32_t group, bool add) = 0;
    virtual void RequestAnimGroup(std::int32_t group) = 0;
    // CAEPedAudioEntity::AddAudioEvent. For event 0x3C surface carries a7 (the swing type);
    // for hit events it carries the forced surface. extra is the native delay in ms.
    virtual void Audio(std::int32_t event, float volume, float speed, std::int32_t entity, std::int32_t surface = 0,
                       std::int32_t extra = 0) = 0;
    virtual void Say(std::int32_t context) = 0;
    // CWeapon::GenerateDamageEvent: AffectsPed, existing damage calculator and event response.
    virtual bool DamagePed(FightEntity& victim, std::int32_t weapon, std::int32_t damage, std::int16_t piece,
                           std::uint8_t direction) = 0;
    virtual void DamageVehicle(FightEntity& victim, std::int32_t weapon, float damage, std::int16_t piece,
                               const Vector3& point, const Vector3& direction) = 0;
    virtual void DamageObject(FightEntity& victim, std::int32_t weapon, float damage, const Vector3& point,
                              const Vector3& direction) = 0;
    virtual void ApplyForce(FightEntity& victim, const Vector3& force, const Vector3& point, bool turn) = 0;
    virtual void Rumble(std::int32_t time, std::int32_t intensity) = 0;
    virtual std::uint32_t Random() = 0;
    // Existing external systems, kept observable rather than silently discarded by the host.
    virtual void ExternalEvent(std::int32_t nativeFunction, std::int32_t entity, const Vector3& point) = 0;
};

// ProcessPed runs the player's and the AI's branches; the AI's commands come from
// CTaskSimpleFightingControl (PedCombat.h). AI-vs-AI fights are not ported.
class SA_CORE_API FightTask {
public:
    FightTask(const FightEntity* target, std::int32_t command, std::uint32_t idlePeriod = 10000); // 0x61C470
    ~FightTask();
    FightTask(const FightTask&) = delete;
    FightTask& operator=(const FightTask&) = delete;
    bool ControlFight(const FightEntity* target, std::uint8_t command);                               // 0x61C5E0
    bool ProcessPed(FightPed& ped, const FightInputs& in, FightHost& host);                           // 0x629920
    bool MakeAbortable(FightPed& ped, const FightInputs& in, FightHost& host, std::int32_t priority); // 0x6239F0
    float GetRange(const MeleeData& data) const;                                                      // 0x61C630
    float GetStrikeDamage(const FightPed& ped, const MeleeData& data) const;                          // 0x61C740
    std::uint8_t GetAvailableComboSet(FightPed& ped, const FightInputs& in, FightHost& host,
                                      std::int8_t command);                                   // 0x61C7F0
    std::int16_t ChooseAttackPlayer(FightPed& ped, const FightInputs& in);                    // 0x624710
    std::int16_t ChooseAttackAI(FightPed& ped, const FightInputs& in, FightHost& host);        // 0x624A40
    void SetPlayerMoveAnim(FightPed& ped, const FightInputs& in);                             // 0x61C9B0
    void StartAnim(FightPed& ped, const FightInputs& in, FightHost& host, std::int32_t move); // 0x623B10
    void FinishMeleeAnim(AnimBlendAssociation& association);                                  // 0x61DAE0
    static ColModel FightSetUpCol(float radius); // 0x61D5F0, one origin-centred sphere
    void FightStrike(FightPed& ped, const FightInputs& in, FightHost& host, const Vector3& position); // 0x6240B0
    bool FightHitPed(FightPed& ped, const FightInputs& in, FightHost& host, FightEntity& victim, const Vector3& point,
                     const Vector3& direction, std::int16_t piece); // 0x61CBA0
    void FightHitCar(FightPed& ped, const FightInputs& in, FightHost& host, FightEntity& victim, const Vector3& point,
                     const Vector3& direction, std::int16_t piece, std::int8_t surface); // 0x61D0B0
    void FightHitObj(FightPed& ped, const FightInputs& in, FightHost& host, FightEntity& victim, const Vector3& point,
                     const Vector3& direction, std::int16_t piece, std::int8_t surface); // 0x61D400
    bool IsComboSet(const MeleeData& data) const;                                        // 0x4ABDC0
    bool IsHitComboSet(const MeleeData& data) const;                                     // 0x4ABDF0
    std::int32_t GetComboAnimGroupID(const MeleeData& data) const;                       // 0x4ABDA0

    bool finished{}, inControl{true}, animsReferenced{}; // +08..0A
    std::int32_t requiredAnimGroup{33};                  // +0C
    std::uint16_t idlePeriod{}, idleCounter{};           // +10, +12
    std::int8_t continueStrike{}, chainCounter{};        // +14, +15
    bool hasTarget{};
    FightEntity target;                        // +18
    AnimBlendAssociation* anim{};              // +1C
    AnimBlendAssociation* idleAnim{};          // +20
    std::int8_t comboSet{-1}, currentMove{-1}; // +24, +25
    std::int8_t nextCommand{}, lastCommand{};  // +26, +27, compared signed in exe
private:
    bool FindTargetOnGround(FightPed& ped, const FightInputs& in); // 0x61D6F0
    void DropAnim();
};

struct PlayerFightInputs {
    bool attack{}, attackJustDown{}, block{}, sprint{}, attached{}, otherAttackTask{}; // sprint: CPad::GetSprint, held
    std::int8_t meleeCommand{}; // CPad::GetMeleeAttack: native command, zero when not pressed
};
SA_CORE_API void ProcessPlayerFight(FightPed& ped, std::unique_ptr<FightTask>& task, const PlayerFightInputs& buttons,
                                    const FightInputs& in, FightHost& host);
} // namespace sa
