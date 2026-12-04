// The peds' look-at IK: CTaskSimpleIKLookAt (core IkLookAtTask, proven by
// tests/ik_look_at_comparison.cpp; its scheduler CTaskSimpleIKChain::ProcessPed 0x633C80 and
// IKChainManager_c::LookAt 0x618970 by tests/ik_look_at_behavior.cpp) with the core's IkChain
// (IKChain_c, the arm chain's) on the clump each ped is drawn from, and the chains' bone nodes
// taken from BoneNodeManager_c (core BoneNodeManager). The chain turns the head (effector, bone
// 5) under the neck (pivot, bone 4) towards the target and blends the turn into the frames the
// pose is taken from, as IKChainManager_c::Update (0x6186D0) does after the peds' processing.
//
// Who asks (docs/notes/core-host-usage.ru.md):
// - the player: CCam::Process_FollowPed_SA (0x523DD4, "FollowPedSA") when the camera stick turns
//   the view while CJ stands, and CTaskSimpleUseGun's look at the aim (0x61ED10, "TaskUseGun");
// - an ambient ped: CTaskComplexAvoidOtherPedWhileWandering::SetUpIK (0x66A850,
//   "TaskAvoidOthPed") when it steps round another ped towards a point off its way.
//
// -SaNoIkLookAt turns every request down (the port before this file); -SaIkLookAtLog logs the
// first 40 requests and chains. The run's end logs the counts (LogSaIkLookAt).
#include "SaIkLookAt.h"

#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaIkLookAt, Log, All);

namespace
{
bool LookAtsOff()
{
    static TSaPerRunOnce<bool> Off;
    return Off.Get([] { return SaRunParam(TEXT("SaNoIkLookAt")); });
}

bool LookAtLogOn()
{
    static TSaPerRunOnce<bool> On;
    return On.Get([] { return SaRunParam(TEXT("SaIkLookAtLog")); });
}

bool LookAtLog()
{
    static TSaPerRun<int32> Lines(0);
    if (!LookAtLogOn() || Lines.Get() >= 40)
    {
        return false;
    }
    ++Lines.Get();
    return true;
}

// The angle between two rotations in degrees.
float TurnDegrees(const sa::Quaternion& A, const sa::Quaternion& B)
{
    const double Dot = std::fabs(static_cast<double>(A.x) * B.x + static_cast<double>(A.y) * B.y +
        static_cast<double>(A.z) * B.z + static_cast<double>(A.w) * B.w);
    return static_cast<float>(FMath::RadiansToDegrees(2.0 * std::acos(FMath::Min(Dot, 1.0))));
}
} // namespace

namespace
{
// The nodes carry no host payload: the chain keeps its bones itself. The lifecycle callbacks are
// called unconditionally, so they must exist.
sa::BoneNodeLifecycle NoBoneNodePayload()
{
    return {[](std::int32_t) {}, [](std::int32_t) {}};
}
} // namespace

FSaIkLookAtWorld::FSaIkLookAtWorld()
{
    // BoneNodeManager_c's constructor (0x617330) and Init (0x6173F0), then IKChainManager_c::Init
    // (0x6180A0), from CGame::InitialiseCoreDataAfterRW (0x5BFA90).
    sa::ConstructBoneNodeManager(BoneNodes, NoBoneNodePayload());
    sa::InitializeBoneNodeManager(BoneNodes);
    sa::InitializeIkChainManager(Chains);
}

FSaIkLookAtWorld::~FSaIkLookAtWorld()
{
    UE_LOG(LogSaIkLookAt, Display,
        TEXT("IK look-at: %d requests, %d chains made, %d refused, %d done; the head turned up to %.1f degrees; %d bone nodes free."),
        Requests, ChainsMade, ChainsRefused, ChainsDone, MaxHeadTurnDegrees, sa::CountAvailableBoneNodes(BoneNodes));
    // CGame::Shutdown (0x53C900): IKChainManager_c::Exit (0x6180D0) returns the nodes of any chain
    // still active (none: every ped's look-at holds this world and ends its chain first).
    const int32 StillActive = sa::CountActiveIkChains(Chains);
    sa::ExitIkChainManager(Chains, BoneNodes, [](std::int32_t, std::uint32_t) {});
    if (StillActive > 0)
    {
        UE_LOG(LogSaIkLookAt, Warning, TEXT("IK look-at: %d chain(s) were still active at the end; IKChainManager_c::Exit returned their nodes."),
            StillActive);
    }
    sa::ExitBoneNodeManager(BoneNodes);
    sa::DestroyBoneNodeManager(BoneNodes, NoBoneNodePayload());
}

FSaPedLookAt::FSaPedLookAt(std::shared_ptr<FSaIkLookAtWorld> InWorld, int32 InPedId, const TCHAR* InWho)
    : World(MoveTemp(InWorld)), PedId(InPedId), Who(InWho)
{
}

FSaPedLookAt::~FSaPedLookAt()
{
    // CTaskSimpleIKLookAt's destructor removes its chain through these services.
    Task.reset();
}

void FSaPedLookAt::LookAt(const TCHAR* IdString, const sa::IkLookAtInfo& Info, int32 Priority, uint32 Now)
{
    if (LookAtsOff())
    {
        return;
    }
    ++World->Requests;
    const bool bHad = Task != nullptr;
    sa::IkLookAtRequest(Task, *this, Info, Priority, Now);
    if (LookAtLog())
    {
        UE_LOG(LogSaIkLookAt, Display, TEXT("IK look-at: %s %d (%s) looks at %.2f, %.2f, %.2f for %d ms, priority %d (%s)."),
            *Who, PedId, IdString, Info.offset.x, Info.offset.y, Info.offset.z, Info.duration, Priority,
            bHad ? TEXT("the running look-at") : TEXT("a new look-at"));
    }
}

void FSaPedLookAt::Abort(int32 BlendMs, uint32 Now)
{
    if (Task)
    {
        Task->BlendOut(BlendMs, Now);
    }
}

sa::IkLookAtEntity FSaPedLookAt::LookAtEntity() const
{
    return Task ? Task->GetLookAtEntity() : 0;
}

void FSaPedLookAt::Process(const sa::AnimBlendClump& Clump, bool bRendered, uint32 Now, float TimeStep, const sa::StepRate& Rate)
{
    if (!Task)
    {
        return;
    }
    ProcessClump = &Clump;
    bProcessRendered = bRendered;
    const bool bOver = Task->ProcessPed(static_cast<sa::IkLookAtEntity>(PedId), Now, TimeStep, Rate);
    ProcessClump = nullptr;
    if (bOver)
    {
        Task.reset();
    }
}

bool FSaPedLookAt::UpdateChain(sa::AnimBlendClump& Clump, const sa::AnimRwMatrix& PivotMatrix, const sa::IkChainTarget& Target)
{
    sa::IkChain* Chain = Task ? Task->chain() : nullptr;
    if (!Chain || Chain->bones.empty())
    {
        return false;
    }
    const int32 Head = Chain->bones[0].frame;
    const bool bHead = Head >= 0 && Head < static_cast<int32>(Clump.frames.size());
    const sa::Quaternion Before = bHead ? Clump.frames[Head].rotation : sa::Quaternion{};
    Chain->Update(Clump, PivotMatrix, Target);
    if (bHead)
    {
        const float Turn = TurnDegrees(Before, Clump.frames[Head].rotation);
        ChainMaxTurn = FMath::Max(ChainMaxTurn, Turn);
        World->MaxHeadTurnDegrees = FMath::Max(World->MaxHeadTurnDegrees, Turn);
    }
    return true;
}

void FSaPedLookAt::RegisterReference(sa::IkLookAtEntity&)
{
    // The look-ats wired here aim at points (entity 0) or at the ped itself, which outlives its
    // own task: no reference needs clearing. A look-at at another entity is not asked for yet.
}

void FSaPedLookAt::CleanUpReference(sa::IkLookAtEntity&)
{
}

sa::IkChain* FSaPedLookAt::AddChain(const sa::IkLookAtChainRequest& Request)
{
    // IKChainManager_c::AddIKChain (0x618750): a chain from the head of the pool of 32,
    // IKChain_c::Init, then the head of the active list; a refused Init puts it back in the pool.
    FSaIkLookAtWorld& W = *World;
    if (ChainStorage || !ProcessClump)
    {
        ++W.ChainsRefused;
        return nullptr;
    }
    const std::optional<std::int32_t> Entry = sa::TakeIkChain(W.Chains);
    if (!Entry)
    {
        ++W.ChainsRefused;
        return nullptr;
    }
    sa::IkChain Made;
    if (!Made.Init(*ProcessClump, bProcessRendered, Request.effectorBone, Request.effectorOffset, Request.pivotBone,
            Request.offsetBone, Request.offset, Request.speed))
    {
        sa::ReturnIkChainToPool(W.Chains, *Entry);
        ++W.ChainsRefused;
        return nullptr;
    }
    // IKChain_c::SetupBones takes one BoneNode_c per bone from g_boneNodeMan without a test
    // (an empty pool would crash the exe); the port refuses the chain instead and logs it once.
    std::vector<std::int32_t> Nodes;
    for (std::size_t I = 0; I < Made.bones.size(); ++I)
    {
        const std::optional<std::int32_t> Node = sa::TakeBoneNode(W.BoneNodes);
        if (!Node)
        {
            for (const std::int32_t Taken : Nodes)
            {
                sa::ReturnBoneNode(W.BoneNodes, Taken);
            }
            sa::ReturnIkChainToPool(W.Chains, *Entry);
            static TSaPerRun<bool> Warned(false);
            if (!Warned.Get())
            {
                Warned.Get() = true;
                UE_LOG(LogSaIkLookAt, Warning,
                    TEXT("IK look-at: BoneNodeManager_c is out of its 128 nodes; the chain is refused (the exe would crash; logged once)."));
            }
            ++W.ChainsRefused;
            return nullptr;
        }
        Nodes.push_back(*Node);
    }
    sa::IkChainPoolPayload& Payload = W.Chains.payload[*Entry];
    Payload.nodeCount = static_cast<std::int32_t>(Nodes.size());
    Payload.nodes = MoveTemp(Nodes);
    Payload.arrayResource = 0;
    sa::ActivateIkChain(W.Chains, *Entry);
    ChainIndex = *Entry;
    ChainStorage = MoveTemp(Made);
    TargetEntity = Request.entity;
    ChainMaxTurn = 0.f;
    ++W.ChainsMade;
    if (LookAtLog())
    {
        UE_LOG(LogSaIkLookAt, Display, TEXT("IK look-at: %s %d: chain of %d bone(s) from bone %d under bone %d (pool entry %d, %d chains, %d nodes free)."),
            *Who, PedId, static_cast<int32>(ChainStorage->bones.size()), static_cast<int32>(Request.effectorBone),
            static_cast<int32>(Request.pivotBone), ChainIndex, sa::CountActiveIkChains(W.Chains), sa::CountAvailableBoneNodes(W.BoneNodes));
    }
    return &*ChainStorage;
}

void FSaPedLookAt::RemoveChain(sa::IkChain&)
{
    // IKChainManager_c::RemoveIKChain (0x618170): IKChain_c::Exit (0x617870), off the active list,
    // back to the pool's head. The chain's own bone array goes with IkChain::Exit; the borrowed
    // BoneNode_c indices are the pool entry's payload, returned by sa::RemoveIkChain.
    if (!ChainStorage)
    {
        return;
    }
    FSaIkLookAtWorld& W = *World;
    ChainStorage->Exit([](std::int32_t, sa::IkBoneNode&) {});
    sa::RemoveIkChain(W.Chains, W.BoneNodes, ChainIndex, [](std::int32_t, std::uint32_t) {});
    ChainStorage.reset();
    ChainIndex = INDEX_NONE;
    ++W.ChainsDone;
    if (LookAtLog())
    {
        UE_LOG(LogSaIkLookAt, Display, TEXT("IK look-at: %s %d: chain done, the head turned up to %.1f degrees."), *Who, PedId,
            ChainMaxTurn);
    }
}

void FSaPedLookAt::ClampLimits(sa::IkChain& Chain, std::int32_t Bone, bool AxisX, bool AxisY, bool AxisZ, bool bCurrent)
{
    // IKChain_c::ClampLimits (0x618520): GetBoneNodeFromTag (0x617C60), its current or default
    // limits. A missing bone is a null dereference in the exe; the look-at asks only for the head,
    // which its chain always has.
    sa::IkBoneNode* Node = Chain.GetBoneNodeFromTag(Bone);
    if (!Node)
    {
        static TSaPerRun<bool> Warned(false);
        if (!Warned.Get())
        {
            Warned.Get() = true;
            UE_LOG(LogSaIkLookAt, Warning, TEXT("IK look-at: ClampLimits for bone %d, which the chain does not have (the exe would crash; logged once)."),
                static_cast<int32>(Bone));
        }
        return;
    }
    if (bCurrent)
    {
        Node->ClampLimitsCurrent(AxisX, AxisY, AxisZ);
    }
    else
    {
        Node->ClampLimitsDefault(sa::IkBoneInfos(), AxisX, AxisY, AxisZ);
    }
}

void FSaPedLookAt::UpdateEntity(sa::IkChain&, sa::IkLookAtEntity Entity)
{
    TargetEntity = Entity; // IKChain_c::UpdateEntity (0x617E00)
}

void FSaPedLookAt::UpdateOffset(sa::IkChain& Chain, std::int32_t Bone, const sa::Vector3& Offset)
{
    Chain.offsetBone = Bone; // IKChain_c::UpdateOffset (0x617E20)
    Chain.offsetPosition = Offset;
}

void FSaPedLookAt::UpdateTarget(sa::IkChain& Chain, bool bUpdate)
{
    Chain.updateTarget = bUpdate; // IKChain_c::UpdateTarget (0x617E50)
}

sa::AnimRwMatrix SaClumpBoneWorldMatrix(const sa::AnimBlendClump& Clump, const TArray<int32>& FrameParent, int32 BoneId,
    const sa::Vector3& Right, const sa::Vector3& Forward, const sa::Vector3& Up, const sa::Vector3& Position)
{
    int32 Frame = INDEX_NONE;
    for (int32 I = 0; I < static_cast<int32>(Clump.frames.size()); ++I)
    {
        if (Clump.frames[I].boneId == BoneId)
        {
            Frame = I;
        }
    }
    FTransform Global = FTransform::Identity;
    for (int32 I = Frame; I != INDEX_NONE && FrameParent.IsValidIndex(I); I = FrameParent[I])
    {
        const sa::AnimBlendFrame& Bone = Clump.frames[I];
        Global = Global * FTransform(FQuat(Bone.rotation.x, Bone.rotation.y, Bone.rotation.z, Bone.rotation.w),
            FVector(Bone.translation.x, Bone.translation.y, Bone.translation.z));
    }
    const auto Turn = [&](const FVector& V)
    {
        const float X = static_cast<float>(V.X), Y = static_cast<float>(V.Y), Z = static_cast<float>(V.Z);
        return sa::Vector3{Right.x * X + Forward.x * Y + Up.x * Z, Right.y * X + Forward.y * Y + Up.y * Z,
            Right.z * X + Forward.z * Y + Up.z * Z};
    };
    sa::AnimRwMatrix Matrix;
    Matrix.right = Turn(Global.TransformVectorNoScale(FVector::XAxisVector));
    Matrix.up = Turn(Global.TransformVectorNoScale(FVector::YAxisVector));
    Matrix.at = Turn(Global.TransformVectorNoScale(FVector::ZAxisVector));
    const sa::Vector3 P = Turn(Global.GetTranslation());
    Matrix.pos = {Position.x + P.x, Position.y + P.y, Position.z + P.z};
    return Matrix;
}

// --- The player ----------------------------------------------------------------------------------

FSaPedLookAt& ASaBootstrapGameMode::PlayerLookAt()
{
    if (!IkLookAtWorld)
    {
        IkLookAtWorld = std::make_shared<FSaIkLookAtWorld>();
    }
    if (!PedLookAt)
    {
        PedLookAt = std::make_shared<FSaPedLookAt>(IkLookAtWorld, 1, TEXT("the player"));
    }
    return *PedLookAt;
}

bool ASaBootstrapGameMode::CanAcceptLookAt(const sa::Vector3& Position, bool bOnScreen, bool bAlive) const
{
    // IKChainManager_c::CanAcceptLookAt (0x6188B0) through CanAccept(ped, 20): alive, on screen,
    // within 20 m of the camera unless the camera is the sniper's (MODE_SNIPER, 7). Not read: the
    // gang drink and smoke anims (no ambient ped plays them here), CPedIK flag 0x10 and
    // bDontAcceptIKLookAts (set by scripts only; logged below).
    static TSaPerRun<bool> Logged(false);
    if (!Logged.Get())
    {
        Logged.Get() = true;
        UE_LOG(LogSaIkLookAt, Display,
            TEXT("IK look-at: CanAcceptLookAt does not read bDontAcceptIKLookAts, CPedIK flag 0x10 or the gang drink/smoke anims (not kept here; logged once)."));
    }
    // IKChainManager_c::CanAccept (0x618800, core CanAcceptIk with the x87 rounding). The ped
    // always has its frame here (GetRwMatrix). Before the first camera inputs the distance is 0.
    sa::IkAcceptanceInputs In;
    In.hasRwMatrix = true;
    In.alive = bAlive;
    In.onScreen = bOnScreen;
    In.cameraMode = PedCameraMode;
    In.pedPosition = Position;
    In.cameraPosition = Streamed && Streamed->bHasInputs ? Streamed->LastInputs.camera.Position() : Position;
    return sa::CanAcceptIk(In, 20.f);
}

void ASaBootstrapGameMode::PlayerLookAtRequest(const TCHAR* IdString, const sa::IkLookAtInfo& Info, int32 Priority)
{
    // The player is drawn whenever the follow camera looks at him.
    if (!CanAcceptLookAt(PedPhysics.matrix.position, true, !PedIntelligence->Dying()))
    {
        return;
    }
    PlayerLookAt().LookAt(IdString, Info, Priority, Timer.State().timeInMilliseconds);
}

void ASaBootstrapGameMode::ProcessPlayerLookAt()
{
    if (PedLookAt)
    {
        PedLookAt->Process(PedClump, true, Timer.State().timeInMilliseconds, Timer.State().timeStep, Rate);
    }
}

void ASaBootstrapGameMode::UpdatePlayerLookAtChain()
{
    // IKChainManager_c::Update: slot 0 (the look-at) before the arms' slots.
    if (!PedLookAt || !PedLookAt->Chain())
    {
        return;
    }
    sa::IkChainTarget Target;
    if (PedLookAt->TargetEntity == 1)
    {
        // The ped itself (CTaskSimpleUseGun's look at its own bone).
        const sa::Matrix& M = PedPhysics.matrix;
        Target.entity = Target.hasMatrix = true;
        Target.matrix.right = M.right;
        Target.matrix.up = M.forward;
        Target.matrix.at = M.up;
        Target.matrix.pos = M.position;
        Target.bonePosition = PedClumpBoneMatrix(PedLookAt->Chain()->offsetBone).pos;
    }
    PedLookAt->UpdateChain(PedClump, PedClumpBoneMatrix(PedLookAt->Chain()->pivotBone), Target);
}

// --- Ambient peds --------------------------------------------------------------------------------

void ASaBootstrapGameMode::AmbientPedLookAtRequest(const sa::PopulationPed& Ped, const TCHAR* IdString,
    const sa::IkLookAtInfo& Info, int32 Priority)
{
    TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed ? Streamed->AmbientPeds.Find(Ped.id) : nullptr;
    if (!Found)
    {
        return;
    }
    FStreamedState::FAmbientPed& Ambient = **Found;
    const bool bOnScreen = Streamed->bHasInputs && Streamed->LastInputs.camera.IsSphereVisible(Ped.position, 1.0f);
    if (!CanAcceptLookAt(Ped.position, bOnScreen, true))
    {
        return;
    }
    if (!IkLookAtWorld)
    {
        IkLookAtWorld = std::make_shared<FSaIkLookAtWorld>();
    }
    if (!Ambient.LookAt)
    {
        Ambient.LookAt = std::make_shared<FSaPedLookAt>(IkLookAtWorld, Ped.id, TEXT("ambient ped"));
    }
    Ambient.LookAt->LookAt(IdString, Info, Priority, Timer.State().timeInMilliseconds);
}

bool ASaBootstrapGameMode::AmbientPedIkBusy(int32 PedId) const
{
    // IKChainManager_c::GetLookAtEntity or a CTaskSimpleIKManager (GetTaskSecondaryIK): any
    // running look-at counts, the ambient peds have no other IK task here.
    const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed ? Streamed->AmbientPeds.Find(PedId) : nullptr;
    return Found && (*Found)->LookAt && (*Found)->LookAt->IsLooking();
}

void ASaBootstrapGameMode::ProcessAmbientPedLookAt(FStreamedState::FAmbientPed& Ambient)
{
    if (Ambient.LookAt)
    {
        Ambient.LookAt->Process(Ambient.Clump, true, Timer.State().timeInMilliseconds, Timer.State().timeStep, Rate);
    }
}

void ASaBootstrapGameMode::UpdateAmbientPedLookAtChain(FStreamedState::FAmbientPed& Ambient, const sa::PopulationPed& Ped)
{
    if (!Ambient.LookAt || !Ambient.LookAt->Chain())
    {
        return;
    }
    const FStreamedState::FAmbientPedModel* Model = Streamed->AmbientPedModels.Find(Ambient.Model);
    if (!Model || !Model->bValid)
    {
        return;
    }
    // The ped's matrix: heading about z (CPed::m_fCurrentRotation), as the pose is drawn.
    const float S = std::sin(Ped.heading), C = std::cos(Ped.heading);
    const sa::Vector3 Right{C, S, 0.f}, Forward{-S, C, 0.f}, Up{0.f, 0.f, 1.f};
    const sa::AnimRwMatrix Pivot = SaClumpBoneWorldMatrix(Ambient.Clump, Model->FrameParent, Ambient.LookAt->Chain()->pivotBone,
        Right, Forward, Up, Ped.position);
    Ambient.LookAt->UpdateChain(Ambient.Clump, Pivot, sa::IkChainTarget{});
}
