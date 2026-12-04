#pragma once

// The look-at IK of the peds (CTaskSimpleIKLookAt in the LOOK_AT slot of CTaskSimpleIKManager)
// over the core's IkLookAtTask, IkChain and BoneNodeManager: SaBootstrapIkLookAt.cpp,
// docs/notes/core-host-usage.ru.md.
#include "CoreMinimal.h"

#include "BoneNodeManager.h"
#include "IkChain.h"
#include "IkChainManager.h"
#include "IkLookAt.h"
#include "StepRate.h"

#include <memory>
#include <optional>
#include <vector>

// IKChainManager_c (g_ikChainMan, 0xC15448: 32 chains, core IkChainManagerState) and
// BoneNodeManager_c (g_boneNodeMan, 128 bone nodes) as far as the look-at chains use them: Init
// (0x6180A0) with the world, Exit (0x6180D0, CGame::Shutdown) at its end; Reset (0x618140,
// CGame::ShutDownForRestart) is the world's end and a new one, the level reopening. The arms'
// chains (IkPointArmTask) keep their own nodes and are not counted here.
class FSaIkLookAtWorld
{
public:
    FSaIkLookAtWorld();
    ~FSaIkLookAtWorld();
    FSaIkLookAtWorld(const FSaIkLookAtWorld&) = delete;
    FSaIkLookAtWorld& operator=(const FSaIkLookAtWorld&) = delete;

    sa::BoneNodeManager BoneNodes;
    sa::IkChainManagerState Chains;
    // The run's counts for the log.
    int32 Requests{};
    int32 ChainsMade{};
    int32 ChainsRefused{};
    int32 ChainsDone{};
    float MaxHeadTurnDegrees{};
};

// One ped's LOOK_AT slot and its chain: the services IkLookAtTask calls.
class FSaPedLookAt final : public sa::IkLookAtServices
{
public:
    FSaPedLookAt(std::shared_ptr<FSaIkLookAtWorld> InWorld, int32 InPedId, const TCHAR* InWho);
    ~FSaPedLookAt() override;
    FSaPedLookAt(const FSaPedLookAt&) = delete;
    FSaPedLookAt& operator=(const FSaPedLookAt&) = delete;

    // IKChainManager_c::LookAt (0x618970) once the ped passed CanAcceptLookAt (the caller's).
    // idString names the caller in the log only.
    void LookAt(const TCHAR* IdString, const sa::IkLookAtInfo& Info, int32 Priority, uint32 Now);
    // IKChainManager_c::AbortLookAt (0x618280).
    void Abort(int32 BlendMs, uint32 Now);
    // CTaskSimpleIKManager::MakeAbortable(ABORT_PRIORITY_IMMEDIATE) deletes the task (its chain).
    void Clear() { Task.reset(); }
    bool IsLooking() const { return Task != nullptr; }          // IKChainManager_c::IsLooking (0x6181A0)
    sa::IkLookAtEntity LookAtEntity() const;                    // IKChainManager_c::GetLookAtEntity (0x6181D0)
    // CTaskSimpleIKManager::ProcessPed (0x6338E0) for the LOOK_AT slot: the task's step, deleted
    // when it is over.
    void Process(const sa::AnimBlendClump& Clump, bool bRendered, uint32 Now, float TimeStep, const sa::StepRate& Rate);
    // IKChainManager_c::Update (0x6186D0) for the chain: the bones turned towards the target and
    // blended into the clump's key frames. False without a chain.
    bool UpdateChain(sa::AnimBlendClump& Clump, const sa::AnimRwMatrix& PivotMatrix, const sa::IkChainTarget& Target);
    const sa::IkChain* Chain() const { return Task ? Task->chain() : nullptr; }

    // sa::IkLookAtServices.
    void RegisterReference(sa::IkLookAtEntity& Reference) override;
    void CleanUpReference(sa::IkLookAtEntity& Reference) override;
    sa::IkChain* AddChain(const sa::IkLookAtChainRequest& Request) override;
    void RemoveChain(sa::IkChain& Chain) override;
    void ClampLimits(sa::IkChain& Chain, std::int32_t Bone, bool AxisX, bool AxisY, bool AxisZ, bool bCurrent) override;
    void UpdateEntity(sa::IkChain& Chain, sa::IkLookAtEntity Entity) override;
    void UpdateOffset(sa::IkChain& Chain, std::int32_t Bone, const sa::Vector3& Offset) override;
    void UpdateTarget(sa::IkChain& Chain, bool bUpdate) override;

    // The chain's target entity (IKChain_c m_pTargetEntity): 0 is a point in the world.
    sa::IkLookAtEntity TargetEntity{};

private:
    std::shared_ptr<FSaIkLookAtWorld> World;
    int32 PedId{};
    FString Who;
    const sa::AnimBlendClump* ProcessClump{};
    bool bProcessRendered{};
    // The IKChain_c of the pool entry ChainIndex (the entry's borrowed nodes are its payload).
    std::optional<sa::IkChain> ChainStorage;
    int32 ChainIndex{INDEX_NONE};
    float ChainMaxTurn{};
    // Last: destroyed first, while the services above still exist.
    std::unique_ptr<sa::IkLookAtTask> Task;
};

// The world matrix of a bone of a skinned clump (CPed::UpdateRpHAnim's hierarchy matrix): the
// frames' local rotations and translations up the parents, then the ped's matrix (rows right,
// up, at, pos as RwMatrix keeps them).
sa::AnimRwMatrix SaClumpBoneWorldMatrix(const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent, int32 BoneId,
    const sa::Vector3& Right, const sa::Vector3& Forward, const sa::Vector3& Up, const sa::Vector3& Position);
