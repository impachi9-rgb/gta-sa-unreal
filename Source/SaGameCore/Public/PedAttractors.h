#pragma once

// Ambient peds at ped attractors (2dfx type 3: benches, cash machines, bus stops, bars), ported
// from the gta_sa.exe 1.0 US disassembly: CPopulation::GeneratePedsAtAttractors (0x615970),
// CEntity::GetRandom2dEffect (0x533410), CPopulation::AddPedAtAttractor (0x614210),
// CPedAttractorPedPlacer::PlacePedAtEffect (0x5EA390),
// CPopulation::PedMICanBeCreatedAtThisAttractor (0x6110E0) and the slot bookkeeping of
// CPedAttractorManager (HasEmptySlot 0x5EBB00, HasQueueTailArrivedAtSlot 0x5EBBA0,
// RegisterPedWithAttractor 0x5EFCA0). docs/notes/ped-attractors.ru.md.

#include "Collision.h"
#include "SaCoreExport.h"
#include "Weather.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace sa {

namespace ped_attractor {
struct Parameters {
    bool hasEffect{};
    Vector3 position{}, queueDirection{}, useDirection{};
    float spacing{}, queueTime{}, shuffleTime{}, deltaPosition{}, deltaHeading{};
};
struct TaskPair {
    std::uint32_t ped{}, task{}; // host handles; zero is null
    std::int32_t slot{-1}, matchId{};
    bool usedTask{};
};
SA_CORE_API float ComputeAttractTime(const Parameters& parameters, bool arrived);
SA_CORE_API float ComputeDeltaPos(const Parameters& parameters, CrtRandom& random);
SA_CORE_API float ComputeDeltaHeading(const Parameters& parameters, CrtRandom& random);
SA_CORE_API void ComputeAttractPos(const Parameters& parameters, std::int32_t slot, Vector3& output, CrtRandom& random);
SA_CORE_API void ComputeAttractHeading(const Parameters& parameters, std::int32_t slot, float& output, CrtRandom& random);
SA_CORE_API bool IsRegisteredWithPed(std::span<const std::int32_t> attracted, std::span<const std::int32_t> arrived,
    std::int32_t ped);
// As in the original, IsAtHeadOfQueue requires a nonempty arrived list.
SA_CORE_API bool IsAtHeadOfQueue(std::span<const std::int32_t> arrived, std::int32_t ped);
SA_CORE_API std::int32_t GetQueueSlot(std::span<const std::int32_t> arrived, std::int32_t ped);
SA_CORE_API std::int32_t GetHeadOfQueue(std::span<const std::int32_t> arrived); // zero on an empty list
// Deleting callback may mutate entries; their storage and span size must stay stable.
SA_CORE_API void AbortPedTasks(std::span<TaskPair> pairs,
    const std::function<void(std::uint32_t task, TaskPair& pair)>& deleteTask);
}

// C2dEffect (0x40 bytes) as the attractor code reads it: the position in model space (+0), the
// effect type (+0xC, 3 for a ped attractor) and tEffectPedAttractor (+0x10): the queue, use and
// forward directions, the attractor type (+0x34, ePedAttractorType), the probability (+0x35),
// +0x36, the flags (+0x37; bit 1: only on an object whose script enabled it) and the script
// name (+0x38, 8 characters, not always terminated).
struct PedAttractorEffect {
    Vector3 position{};
    std::uint8_t effectType{3};
    Vector3 queueDir{}, useDir{}, forwardDir{};
    std::int8_t attractorType{};
    std::uint8_t probability{};
    std::uint8_t field36{};
    std::uint8_t flags{};
    std::array<char, 8> script{};
    std::string_view Script() const;
};

// ePedAttractorType.
namespace attractor_type {
inline constexpr std::int8_t kAtm = 0, kSeat = 1, kStop = 2, kPizza = 3, kShelter = 4, kTriggerScript = 5,
                             kLookAt = 6, kScripted = 7, kPark = 8, kStep = 9;
}

// One entity CWorld::FindObjectsInRange (0x564A20) found: a building or a CObject.
struct AttractorEntity {
    std::int32_t key{};          // the host's handle; with the effect index it names an attractor
    Matrix matrix{};             // CPlaceable::GetMatrix
    bool hasRwObject{};          // CEntity::m_pRwObject (+0x18)
    std::uint8_t areaCode{};     // CEntity::m_nAreaCode (+0x2F)
    bool isObject{};             // (CEntity::m_nType (+0x36) & 7) == ENTITY_TYPE_OBJECT
    bool enableDisabledAttractors{}; // CObject flags +0x143 bit 1 (script command)
    // The model's 2dfx effects in CBaseModelInfo::Get2dEffect order (m_nNum2dEffects, +0xD).
    std::span<const PedAttractorEffect> effects;
};

// CPedAttractorManager's attractors as far as the population reads them: per (entity, effect)
// the peds registered with it (CPedAttractor's attracted and arrived lists, +0x10 and +0x20)
// and its capacity (m_MaxNumPeds +0x3C, from the subclass constructors 0x5EE470..0x5EEBD0:
// ATM, stop, pizza and shelter 5, every other type 1). CTaskComplexUseAttractor and queue task execution
// are not ported: a registered ped counts as arrived at its slot until it is deregistered.
class SA_CORE_API PedAttractorRegistry {
public:
    static std::int32_t MaxPeds(std::int8_t attractorType);
    // HasEmptySlot (0x5EBB00): no attractor of the effect yet, or fewer peds than its capacity.
    // An effect of another type or an attractor type outside 0..9 answers as the exe does.
    bool HasEmptySlot(std::int32_t entity, std::int32_t effect, const PedAttractorEffect& fx) const;
    // HasQueueTailArrivedAtSlot (0x5EBBA0): no attractor, or its tail ped has arrived (see above).
    bool HasQueueTailArrivedAtSlot(std::int32_t entity, std::int32_t effect, const PedAttractorEffect& fx) const;
    // RegisterPedWithAttractor (0x5EFCA0) for the ped AddPedAtAttractor made.
    void RegisterPed(std::int32_t entity, std::int32_t effect, const PedAttractorEffect& fx, std::int32_t ped);
    // The ped leaves every attractor (CPedAttractorManager::DeRegisterPed when it is deleted).
    void DeregisterPed(std::int32_t ped);
    // The host's entity is gone (CPedAttractorManager::RemoveEffect).
    void RemoveEntity(std::int32_t entity);
    std::size_t Count() const { return attractors_.size(); }
    std::int32_t PedsAt(std::int32_t entity, std::int32_t effect) const;
    // The attractor's peds in registration order (the arrived list), empty without one.
    std::span<const std::int32_t> Peds(std::int32_t entity, std::int32_t effect) const;

private:
    struct Attractor {
        std::int32_t entity{}, effect{};
        std::int32_t maxPeds{1};
        std::vector<std::int32_t> peds;
    };
    const Attractor* Find(std::int32_t entity, std::int32_t effect) const;
    std::vector<Attractor> attractors_;
};

// CPedAttractorManager::HasEmptySlot (0x5EBB00) for an entity's effect.
using AttractorSlotQuery = std::function<bool(const AttractorEntity& entity, std::int32_t effect)>;

// CEntity::GetRandom2dEffect(3, true) (0x533410): the model's effects of type 3 with an empty
// slot (at most 32), one picked by rand() & 0xFFFF x 1/32768 x count (one rand() only when
// there is one); -1 when none.
SA_CORE_API std::int32_t GetRandomAttractorEffect(const AttractorEntity& entity, const AttractorSlotQuery& hasEmptySlot,
                                                  CrtRandom& random);

// CPopulation::PedMICanBeCreatedAtThisAttractor (0x6110E0): cops (ped type 6) only at COPSIT,
// COPLOOK and BROWSE; dancers, bar, roulette, card and slot attractors and strippers by model.
SA_CORE_API bool PedMICanBeCreatedAtThisAttractor(std::int32_t model, std::int32_t pedType, std::string_view script);

// What CPopulation::GeneratePedsAtAttractors asks of the rest of the game.
struct GenerateAtAttractorsSteps {
    // CWorld::FindObjectsInRange(centre, radius, 3D, 512, buildings and objects).
    std::function<void(const Vector3& centre, float radius, std::vector<AttractorEntity>& out)> findEntities;
    AttractorSlotQuery hasEmptySlot;
    // TheCamera.IsSphereVisible(point, 2) (0x420D40).
    std::function<bool(const Vector3& point, float radius)> isSphereVisible;
    // CPopulation::ChooseCivilianOccupation(false, false, -1, -1, -1, true, true, true, script)
    // (0x612F90).
    std::function<std::int32_t(std::string_view script)> chooseCivilianOccupation;
    // CStreaming::GetDefaultCopModel (0x407C00) and the ped type of a model (CPedModelInfo +0x28),
    // asked only inside a police station.
    std::function<std::int32_t()> defaultCopModel;
    std::function<std::int32_t(std::int32_t model)> pedType;
    // CPopulation::AddPedAtAttractor (0x614210): true when a ped was made.
    std::function<bool(std::int32_t model, const AttractorEntity& entity, std::int32_t effect,
                       const Vector3& effectPosition, std::int32_t decisionMaker)>
        addPedAtAttractor;
};

struct GenerateAtAttractorsInputs {
    Vector3 centre{};
    float minDist{}, maxDist{};                   // on screen
    float minDistOffscreen{}, maxDistOffscreen{}; // off screen
    std::int32_t decisionMaker{-1};               // -1 outside, 7 in an interior (Update)
    std::int32_t numPeds{1};
    std::uint8_t currArea{};                      // CGame::currArea
    std::uint8_t hour{};                          // CClock::ms_nGameClockHours
    bool inPoliceStation{};                       // CPopulation::bInPoliceStation (0xC0FCB6)
};

// CPopulation::GeneratePedsAtAttractors (0x615970): the buildings and objects within maxDist
// of the centre, at most 12 passes over them; per entity a loaded model in the current area,
// GetRandomAttractorEffect, ATM, seat, stop and park attractors only from 9 to 19 h, flag 1 only
// on an object that enables it; the effect between the on-screen (2 m sphere visible) or the
// off-screen distances, strictly; a civilian for its script (or 70 % a cop in a police station),
// any model above 0 but 7; AddPedAtAttractor. A ped made resets the passes; outside
// (decisionMaker -1) the first ped ends the call. Returns the peds made.
SA_CORE_API std::int32_t GeneratePedsAtAttractors(const GenerateAtAttractorsInputs& inputs,
                                                  const GenerateAtAttractorsSteps& steps, CrtRandom& random);

// Where CPedAttractorPedPlacer::PlacePedAtEffect (0x5EA390) puts the ped: the effect position
// plus 0.02 x the forward direction through the entity matrix, z from
// CPedPlacement::FindZCoorForPed (0x616920), heading of the use direction
// (LimitRadianAngle(GetRadianAngleBetweenPoints(use.x, use.y, 0, 0))).
struct AttractorPlacement {
    Vector3 position{};
    float heading{};
    std::int32_t decisionMakerType{}; // SetPedDecisionMakerType: the caller's, 2 for -1
};
SA_CORE_API AttractorPlacement PlacePedAtEffect(const PedAttractorEffect& fx, const Matrix& entity,
                                                const std::function<void(Vector3&)>& findZCoorForPed);

// The first half of CPopulation::AddPedAtAttractor (0x614210): every ped of the pool (the
// player and peds in vehicles too) farther than 0.35 m in 2D from the effect (the smallest
// squared distance above 0x86D26C, 0.35f x 0.35f), then the queue tail arrived (asked only then).
// Positions in any order.
SA_CORE_API bool CanAddPedAtAttractor(const Vector3& effectPosition, std::span<const Vector3> pedPositions,
                                      const std::function<bool()>& queueTailArrived);

// CPopulation::AddPedAtAttractor (0x614210) as a whole: CanAddPedAtAttractor, then
// CPopulation::AddPed (0x612710) with the model's ped type at the effect position (addPed says
// whether a ped was made), the decision maker (2 for -1), the wander task, PlacePedAtEffect with
// 0.02 and the CEventAttractor that registers the ped (the caller's). nullopt: no ped.
struct AddPedAtAttractorSteps {
    std::function<bool()> queueTailArrived;
    std::function<bool(std::int32_t pedType, std::int32_t model, const Vector3& position)> addPed;
    std::function<void(Vector3& position)> findZCoorForPed;
};
SA_CORE_API std::optional<AttractorPlacement> AddPedAtAttractor(std::int32_t model, std::int32_t pedType,
                                                                const PedAttractorEffect& fx, const Matrix& entity,
                                                                const Vector3& effectPosition,
                                                                std::span<const Vector3> pedPositions,
                                                                std::int32_t decisionMaker,
                                                                const AddPedAtAttractorSteps& steps);

}
