#pragma once

// Script brains: streamed scripts that start for map objects and peds of a model
// (CScriptsForBrains at 0xA90CF0, CTheScripts::EntitiesWaitingForScriptBrain at 0xA476B0),
// ported from the gta_sa.exe 1.0 US disassembly. docs/notes/script-brains.ru.md.
//
// The executable keeps the per-entity part of this state on CPed (+0x794 the brain to load,
// flags +0x474 bit 23 bHasAScriptBrain and bit 24 bWaitingForScriptBrainToLoad) and on CObject
// (+0x168 the brain to load, flags +0x140 bits 20-21 the brain status). The port keeps it in
// PedBrainState / ObjectBrainState, which the host stores per entity and hands out through
// ScriptBrainEntities; entities are named by their pool handles (CPool::GetRef).
#include "SaCoreExport.h"
#include "ScriptWorldBase.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace sa::scm {

class ScriptVm;

// tScriptForBrains (20 bytes).
struct ScriptBrain {
    std::int16_t streamedScript{-1};   // +0x0 the streamed script (CStreamedScripts index)
    std::int8_t attachType{-1};        // +0x2 BrainAttach
    std::int8_t objectGroup{-1};       // +0x3 the id SWITCH_OBJECT_BRAINS switches by
    bool active{true};                 // +0x4
    float radius{5.0f};                // +0x8 the object's activation radius
    // +0xC: the model (int16) and the percentage chance (uint16) of a model brain, or the name
    // (8 bytes) of a brain the code starts by name; the two share the bytes.
    std::array<std::uint8_t, 8> tail{};

    std::int16_t Model() const;
    std::uint16_t Priority() const;
    std::string_view Name() const;
};

// m_TypeOfBrain values as the executable's code passes them.
enum BrainAttach : std::int8_t {
    kBrainRandomPed = 0,      // ALLOCATE_STREAMED_SCRIPT_TO_RANDOM_PED
    kBrainObject = 1,         // ALLOCATE_STREAMED_SCRIPT_TO_OBJECT
    kBrainCodePed = 3,        // REGISTER_SCRIPT_BRAIN_FOR_CODE_USE
    kBrainCodeObject = 4,
    kBrainAttractor = 5,      // REGISTER_ATTRACTOR_SCRIPT_BRAIN_FOR_CODE_USE
};

struct PedBrainState {
    std::int16_t brainToLoad{-1};      // CPed::m_StreamedScriptBrainToLoad (+0x794)
    bool hasScriptBrain{};             // bHasAScriptBrain
    bool waitingForScriptBrain{};      // bWaitingForScriptBrainToLoad
};

struct ObjectBrainState {
    std::int16_t brainToLoad{-1};      // CObject::m_nStreamedScriptBrainToLoad (+0x168)
    // Flags +0x140 bits 20-21: 0 none, 1 waiting for the player to come into range, 2 in range,
    // the script requested, 3 the script runs.
    std::uint8_t status{};
};

// What the brains need from the entities of the game. The neutral default has none.
class SA_CORE_API ScriptBrainEntities : public ScriptWorldBase {
public:
    // CPools::GetPed / GetObject by handle; null when the handle names no live entity.
    virtual PedBrainState* Ped(std::int32_t handle);
    virtual ObjectBrainState* Object(std::int32_t handle);
    virtual std::int32_t ObjectModel(std::int32_t handle);    // CEntity::m_nModelIndex
    virtual std::int32_t PedModel(std::int32_t handle);
    virtual Vec3 ObjectPosition(std::int32_t handle);         // CPlaceable::GetPosition
    // FindPlayerPed() != null and CWorld::FindPlayerCentreOfWorld.
    virtual bool PlayerExists();
    virtual Vec3 PlayerCentreOfWorld();
    // CTaskSimpleFinishBrain for an attractor ped whose script ends (CScriptedBrainTaskStore).
    virtual void FinishAttractorBrain(std::int32_t pedHandle);
};

// CScriptsForBrains and the waiting array of CTheScripts.
class SA_CORE_API ScriptBrains {
public:
    static constexpr int kBrains = 70;
    static constexpr int kWaiting = 150;   // MAX_NUM_ENTITIES_WAITING_FOR_SCRIPT_BRAIN

    struct WaitingEntity {                  // tScriptBrainWaitEntity
        bool used{};                        // m_pEntity != null
        bool object{};                      // the entity is a CObject (else a CPed)
        std::int32_t handle{};
        std::int16_t brain{-1};
    };

    std::array<ScriptBrain, kBrains> brains{};
    std::array<WaitingEntity, kWaiting> waiting{};

    // CScriptsForBrains::Init (0x46A8C0) and the waiting array's part of CTheScripts::Init.
    void Init();
    // 0x46A930: the first entry without a streamed script; a radius <= 0 becomes 5.
    void AddNewScriptBrain(std::int16_t streamedScript, std::int16_t model, std::uint16_t priority,
                           std::int8_t attachType, std::int8_t objectGroup, float radius);
    // 0x46A9C0 (relocated to 0x15628A0): a brain the code starts by name.
    void AddNewStreamedScriptBrainForCodeUse(std::int16_t streamedScript, std::string_view name,
                                             std::int8_t attachType);
    // 0x46A900 (0x156FA50).
    void SwitchAllObjectBrainsWithThisId(std::int8_t id, bool active);
    // 0x46AA30 (0x1569100).
    std::int16_t GetIndexOfScriptBrainWithThisName(std::string_view name, std::int8_t type) const;

    // 0x46FF20: an entity just made (CDummyObject::CreateObject with attachType 1, CPopulation::
    // AddToPopulation and CCarGenerator with 0) gets the first brain of its model whose chance
    // comes up.
    void CheckIfNewEntityNeedsScript(ScriptVm& vm, bool object, std::int32_t handle, std::int8_t attachType);
    // 0x46CD80.
    void StartOrRequestNewStreamedScriptBrain(ScriptVm& vm, std::uint8_t index, bool object, std::int32_t handle,
                                              std::int8_t attachType, bool addToWaitingArray);
    // 0x46B270.
    void StartNewStreamedScriptBrain(ScriptVm& vm, std::uint8_t index, bool object, std::int32_t handle,
                                     bool hasAScriptBrain);
    // 0x46B3D0.
    bool IsObjectWithinBrainActivationRange(ScriptVm& vm, std::int32_t object, Vec3 point) const;
    // CTheScripts::ProcessWaitingForScriptBrainArray (0x46CF00), from CTheScripts::Process.
    void ProcessWaitingForScriptBrainArray(ScriptVm& vm);
    // CTheScripts::AddToWaitingForScriptBrainArray (0x46AB60, 0x1565010) and
    // RemoveFromWaitingForScriptBrainArray (0x46ABC0, 0x1569CD0).
    void AddToWaitingForScriptBrainArray(bool object, std::int32_t handle, std::int16_t brain);
    void RemoveFromWaitingForScriptBrainArray(bool object, std::int32_t handle, std::int16_t brain);

    // CObject::~CObject (0x59F660), the brain part: a deleted object with a brain status lets
    // its streamed script go and leaves the waiting array. The host calls it before the
    // object's state goes.
    void ObjectRemoved(ScriptVm& vm, std::int32_t handle);
    // CRunningScript::ShutdownThisScript (0x465AA0), the brain part: the ped loses its brain,
    // the object waits for the player again.
    void ScriptShutDown(ScriptVm& vm, std::int8_t externalType, std::int32_t entityHandle);
};

}
