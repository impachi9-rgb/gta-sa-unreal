#pragma once

#include "AnimBlendClump.h"
#include "SaCoreExport.h"
#include "StepRate.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

// The arm's inverse kinematics of gta_sa.exe 1.0 US: BoneNode_c, IKChain_c and the task that
// owns a chain, CTaskSimpleIKChain as CTaskSimpleIKPointArm sets it up (IKChainManager_c::PointArm).
// Ported from the disassembly; gta-reversed is the map of names (its EulerToQuat, IsFacingTarget,
// the task's effector offset and end-time test differ from the exe). The look-at task's
// request and lifetime logic is in IkLookAt.h; its skeletal host is separate.
// Addresses are in docs/notes/weapons.ru.md and docs/notes/ik-look-at.ru.md.
namespace sa {

// BoneInfo_t (0x28 bytes) of BoneNodeManager_c::ms_boneInfos (0x8D26D0, 32 rows): the bone, its
// parent, the pose's Euler angles in degrees and how far each angle may leave them.
struct IkBoneInfo {
    std::int16_t tag, parent;
    Vector3 pose;
    float minX, maxX, minY, maxY, minZ, maxZ;
};
SA_CORE_API std::span<const IkBoneInfo> IkBoneInfos();

// BoneNode_c::QuatToEuler (0x617080) and EulerToQuat (0x6171F0): degrees.
SA_CORE_API void IkQuatToEuler(const Quaternion& q, Vector3& angles);
SA_CORE_API void IkEulerToQuat(const Vector3& angles, Quaternion& q);
// RtQuatConvertFromMatrix (0x7EB5C0), RtQuatTransformVectors (0x7EBBB0) for one vector and the
// generic RwMatrixMultiply (0x7F12F0: the first matrix, then the second).
SA_CORE_API Quaternion RtQuatConvertFromMatrix(const AnimRwMatrix& m);
SA_CORE_API Vector3 RtQuatTransformVector(const Vector3& v, const Quaternion& q);
SA_CORE_API AnimRwMatrix RwMatrixMultiply(const AnimRwMatrix& a, const AnimRwMatrix& b);
// RtQuatSetupSlerpCache (0x7EC220): the ends taken the shorter way round and, unless the angle is
// nearly zero, divided by its sine (CTaskUtilityLineUpPedWithCar::ProcessPed uses it too).
struct RtQuatSlerpCache {
    Quaternion from, to;
    float omega{};
    bool nearlyZero{};
};
SA_CORE_API RtQuatSlerpCache RtQuatSetupSlerpCache(const Quaternion& from, const Quaternion& to);
// RtQuatSlerp as BoneNode_c::BlendKeyframe and CTaskUtilityLineUpPedWithCar::ProcessPed inline it
// (the sines by the polynomial at 0x86D2B0, from weighted by 1 - t, to by t).
SA_CORE_API Quaternion RtQuatSlerp(const RtQuatSlerpCache& cache, float t);
// RtQuatSetupSlerpCache (0x7EC220) + RtQuatSlerp as BoneNode_c::BlendKeyframe (0x616E30) inlines it.
SA_CORE_API Quaternion IkBlendKeyframe(const Quaternion& key, const Quaternion& orientation, float blend);

// Portable BoneNode_c state (the native object is 0x98 bytes; this is not its layout).
struct IkBoneNode {
    std::int32_t tag{-1};        // +0x08
    std::int32_t frame{-1};      // the clump frame whose key frame is m_InterpFrame (+0x0C)
    Quaternion orientation;      // +0x10
    Vector3 position;            // +0x20
    std::int32_t parent{-1};     // +0x2C: index in the chain, -1 for the bone under the pivot
    AnimRwMatrix world;          // +0x3C
    Vector3 limitMin, limitMax;  // +0x7C, +0x88
    float speed{1.0f};           // +0x94

    // Intrusive child-list identities within a caller-owned node span; -1 is null.
    std::int32_t previous{-1}, next{-1};
    std::int32_t childHead{-1}, childTail{-1}, childCount{};

    SA_CORE_API void Construct(); // 0x616B30; only initializes list links, leaves payload intact
    SA_CORE_API void Destroy(); // 0x616B80; original list destructors are no-ops
    SA_CORE_API void GetLimits(std::int32_t axis, float& minimum, float& maximum) const; // 0x616BF0
    SA_CORE_API void SetLimits(std::int32_t axis, float minimum, float maximum); // 0x616C50
    SA_CORE_API float GetSpeed() const; // 0x616CB0
    SA_CORE_API void SetSpeed(float value); // 0x616CC0
    SA_CORE_API void ClampLimitsDefault(std::span<const IkBoneInfo> infos, bool x, bool y, bool z,
                                       bool skip = true); // 0x617530; native debug switch defaults true
    SA_CORE_API void ClampLimitsCurrent(bool x, bool y, bool z, bool skip = true); // 0x6175D0
    SA_CORE_API bool Init(std::int32_t boneTag, std::int32_t frameIdentity, const Quaternion& rotation,
                          const Vector3& translation, std::span<const IkBoneInfo> infos); // 0x6177B0

    void Limit();                                     // 0x617650
    void CalcWorldMatrix(const AnimRwMatrix& parent); // 0x616CD0, without the children
};

SA_CORE_API std::int32_t IkBoneIdFromTag(std::span<const IkBoneInfo> infos, std::int32_t tag); // 0x617050
SA_CORE_API void IkBoneAddChild(std::span<IkBoneNode> nodes, std::int32_t parent, std::int32_t child); // 0x616BD0

// What the chain reads from the entity it points at (m_TargetEntity, +0x30).
struct IkChainTarget {
    bool entity{};          // the entity exists
    bool hasMatrix{};       // its RwObject's frame (the modelling matrix)
    AnimRwMatrix matrix;
    Vector3 bonePosition;   // CPed::GetBonePosition(m_OffsetBone) when the chain has an offset bone
};

// IKChain_c (0x58 bytes).
class SA_CORE_API IkChain {
public:
    // Init (0x618370) with SetupBones (0x617CA0): false when the clump's frames are not
    // updating, the ped was not rendered or the effector's key frame has no translation.
    bool Init(const AnimBlendClump& clump, bool pedRendered, std::int32_t effectorBone, const Vector3& effectorPosition,
              std::int32_t pivotBone, std::int32_t offsetBone, const Vector3& offsetPosition, float chainSpeed);
    // Update (0x6184B0): the pivot bone's matrix (the hierarchy's, after UpdateRpHAnim), the
    // bones moved towards the target (MoveBonesToTarget 0x6178B0) and blended into the key frames.
    void Update(AnimBlendClump& clump, const AnimRwMatrix& pivotMatrix, const IkChainTarget& target);
    bool IsFacingTarget() const; // 0x617E60

    // Return borrowed host bone resources in chain order, then release owned vector storage.
    // Callback must not throw or resize/reorder bones. After Exit only reinitialization is valid;
    // the native stale node count has no meaning once its array pointer is null.
    void Exit(const std::function<void(std::int32_t index, IkBoneNode&)>& returnBone); // 0x617870
    void SetBlend(float value); // 0x617C10
    void SetOffsetBoneTag(std::int32_t tag); // 0x617C20
    void SetOffsetPos(Vector3 position); // 0x617C30
    std::int32_t GetPriority() const; // 0x617C50, signed byte
    IkBoneNode* GetBoneNodeFromTag(std::int32_t tag); // 0x617C60, first match or null
    const IkBoneNode* GetBoneNodeFromTag(std::int32_t tag) const;
    // Requires an effector node. Distance is RenderWare's approximate table-based length.
    bool IsAtTarget(float range, float* distance = nullptr) const; // 0x617F30
    // Limit/speed wrappers require an existing tag. Invalid axes preserve outputs/state.
    void GetLimits(std::int32_t tag, std::int32_t axis, float& minimum, float& maximum) const; // 0x618590
    void SetLimits(std::int32_t tag, std::int32_t axis, float minimum, float maximum); // 0x6185E0
    float GetBoneSpeed(std::int32_t tag) const; // 0x618630
    void SetBoneSpeed(std::int32_t tag, float value); // 0x618680

    std::vector<IkBoneNode> bones;   // +0x10: effector first
    float blend{};                   // +0x18
    std::int32_t effectorBone{-1};   // +0x1C
    Vector3 effectorPosition;        // +0x20
    std::int32_t pivotBone{-1};      // +0x2C
    std::int32_t offsetBone{-1};     // +0x34
    Vector3 offsetPosition;          // +0x38
    float speed{};                   // +0x44
    Vector3 offsetWorld;             // +0x48 m_OffsetPosWS
    bool updateTarget{true};         // +0x54
    std::int8_t priority{};          // +0x56; supplied by the caller's chain request

private:
    void MoveBonesToTarget(const AnimRwMatrix& pivotMatrix, const IkChainTarget& target);
};

// CTaskSimpleIKChain (0x58 bytes) as CTaskSimpleIKPointArm (0x634150) builds it: the hand at
// (0.05, 0, 0), the neck as the pivot, 999999 ms, the arm's slot.
class SA_CORE_API IkPointArmTask {
public:
    IkPointArmTask(std::int32_t arm, bool targetEntity, std::int32_t offsetBone, const Vector3& offsetPosition, float speed,
                   std::int32_t blendTime);
    // ProcessPed (0x633C80): true when the task is over. targetEntityAlive is whether the
    // entity reference still holds.
    // rate: not in the exe, docs/notes/sim-rate.ru.md (the frame's truncated milliseconds).
    bool ProcessPed(const AnimBlendClump& clump, bool pedRendered, bool targetEntityAlive, std::uint32_t timeInMilliseconds,
                    float timeStep, const StepRate& rate = {});
    // CTaskSimpleIKPointArm::UpdatePointArmInfo (0x634370).
    void UpdatePointArmInfo(bool targetEntity, std::int32_t offsetBone, const Vector3& offsetPosition, float speed,
                            std::int32_t blendTime, std::uint32_t timeInMilliseconds);
    void BlendOut(std::int32_t blendOutTime, std::uint32_t timeInMilliseconds); // 0x633C40

    std::int32_t arm{};              // +0x58: 0 right, 1 left
    std::int32_t duration{999999};   // +0x08
    std::int32_t blendDuration{};    // +0x0C
    std::optional<IkChain> chain;    // +0x10
    std::int32_t effectorBone{};     // +0x18
    Vector3 effectorOffset{};        // +0x1C
    bool targetEntity{};             // +0x28 != nullptr
    std::int32_t offsetBone{-1};     // +0x2C
    Vector3 offsetPosition{};        // +0x30
    float speed{};                   // +0x3C
    bool targetEntityExisted{};      // +0x40
    float blend{};                   // +0x44
    std::int32_t endTime{};          // +0x48
    float targetBlend{};             // +0x4C
    std::int32_t targetTime{};       // +0x50
    bool blendingOut{};              // +0x54
};

}
