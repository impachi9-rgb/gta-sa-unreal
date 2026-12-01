#pragma once

#include "AnimBlendHierarchy.h"

#include <array>
#include <cstdint>
#include <functional>
#include <list>
#include <span>
#include <vector>

// Ped animation playback as gta_sa.exe 1.0 US runs it, in GTA axes: CAnimBlendNode,
// CAnimBlendAssociation, CAnimBlendClumpData and the skinned frame callbacks of
// RpAnimBlendClumpUpdateAnimations. Addresses and the host interface are in
// docs/notes/anim-blend.ru.md.
namespace sa {

// eAnimationFlags (CAnimBlendAssociation::m_Flags, +0x2E).
enum AnimFlags : std::uint16_t {
    kAnimPlaying = 0x1,
    kAnimLooped = 0x2,
    kAnimBlendAutoRemove = 0x4,
    kAnimFinishAutoRemove = 0x8,
    kAnimPartial = 0x10,
    kAnimSynchronised = 0x20,
    kAnimExtractVelocity = 0x40,
    kAnimExtractXVelocity = 0x80,
    kAnimDontAddToPartialBlend = 0x400,
    kAnimIgnoreRootTranslation = 0x2000,
};

// AnimBlendFrameData::Flags.
enum AnimFrameFlags : std::uint8_t {
    kFrameIgnoreRotation = 0x2,
    kFrameIgnoreTranslation = 0x4,
    kFrameHasVelocity = 0x8,
    kFrameHasZVelocity = 0x10,
    kFrameNeedsKeyFrameUpdate = 0x20,
    kFrameCompressed = 0x40,
    kFrameUpdating = 0x80,
};

class AnimBlendAssociation;

// CAnimBlendNode (0x18 bytes): the playback state of one sequence.
struct SA_CORE_API AnimBlendNode {
    float theta{};
    float invSinTheta{};
    std::int16_t current{-1};  // key A
    std::int16_t previous{-1}; // key B
    float remainingTime{};
    const AnimBlendSequence* sequence{};
    AnimBlendAssociation* association{};

    bool FindKeyFrame(float time);                                     // 0x4D0240
    void CalcDeltas();                                                 // 0x4D0190
    bool NextKeyFrame();                                               // 0x4D04A0
    bool Update(Vector3& translation, Quaternion& rotation, float weight); // 0x4D06C0
    void GetCurrentTranslation(Vector3& translation, float weight) const; // 0x4CFC50
    void GetEndTranslation(Vector3& translation, float weight) const;     // 0x4CFD90
};

// CQuaternion::Slerp (0x59C300) with the node's precomputed angle.
SA_CORE_API Quaternion SlerpKeys(const Quaternion& from, const Quaternion& to, float theta, float invSinTheta, float t);
// CAnimBlendNode::CalcTheta (0x4D00E0): the angle between keys and 1 / sin of it.
SA_CORE_API void CalcTheta(float cosine, float& theta, float& invSinTheta);
// CQuaternion::Normalise as inlined in the callbacks (0x4D1610).
SA_CORE_API void NormaliseQuaternion(Quaternion& q);

enum class AnimCallbackType { None = 0, Finish = 1, Delete = 2 };

// CAnimBlendAssociation (0x3C bytes): one clip playing on a clump.
class SA_CORE_API AnimBlendAssociation {
public:
    // frameBoneIds: the clump frames' bone tags in frame order.
    AnimBlendAssociation(std::span<const int> frameBoneIds, const AnimBlendHierarchy& hierarchy); // 0x4CEFC0
    // The same for a clump without a skin: frameNameKeys are the CKeyGen keys of the frames'
    // node names. A sequence with a bone tag binds no frame (RpAnimBlendClumpFindBone compares
    // the frames' BONE_UNKNOWN tags); one without binds by name (RpAnimBlendClumpFindFrameFromHashKey).
    struct NotSkinned {};
    AnimBlendAssociation(std::span<const std::uint32_t> frameNameKeys, const AnimBlendHierarchy& hierarchy, NotSkinned);
    AnimBlendAssociation(const AnimBlendAssociation&) = delete;
    AnimBlendAssociation& operator=(const AnimBlendAssociation&) = delete;

    float BlendAmount(float weight = 1.0f) const;
    bool HasFlag(std::uint16_t flag) const { return (flags & flag) != 0; }

    void Start(float time = 0.0f);                       // 0x4CEB70
    void SetCurrentTime(float time);                     // 0x4CEA80
    void SetBlend(float amount, float delta);            // 0x4CEBA0
    void SetBlendTo(float amount, float delta);          // 0x4CEB80
    void SyncAnimation(const AnimBlendAssociation& with); // 0x4CEB40
    // CAnimBlendAssociation::UpdateBlend (0x4D1490); false when the association is to be
    // removed (BLEND_AUTO_REMOVE after fading out).
    bool UpdateBlend(float timeStep);
    void UpdateTime();                                   // 0x4D13D0
    void SetFinishCallback(std::function<void(AnimBlendAssociation&)> callback);
    void SetDeleteCallback(std::function<void(AnimBlendAssociation&)> callback);

    const AnimBlendHierarchy* hierarchy{};
    std::vector<AnimBlendNode> nodes; // one per clump frame, in frame order
    float blendAmount{1.0f};
    float blendDelta{};
    float currentTime{};
    float speed{1.0f};
    float timeStep{};
    int animId{-1};
    int groupId{-1}; // m_AnimGroupId (+0xE); CAnimManager::BlendAnimation matches it
    std::uint16_t flags{};
    AnimCallbackType callbackType{AnimCallbackType::None};
    std::function<void(AnimBlendAssociation&)> callback;
};

// AnimBlendFrameData (0x18 bytes) of a skinned clump, plus its RpHAnim key frame (q, t):
// the local transform of the bone relative to its parent bone, the root's relative to the
// clump frame.
struct AnimBlendFrame {
    std::uint8_t flags{};
    Vector3 bonePosition; // BonePos, from the skin's inverse bind matrices
    int boneId{-1};
    Quaternion rotation{0, 0, 0, 1};
    Vector3 translation;
    std::uint32_t nameKey{}; // a clump without a skin: CKeyGen key of GetFrameNodeName
};

// A frame of a clump without a skin, below the clump's own frame, in RwFrameForAllChildren
// order: its node name, its parent (index in the list, -1 for the clump frame) and the
// translation of its modelling matrix.
struct AnimFrameNode {
    std::string name;
    int parent{-1};
    Vector3 position;
};

// RwMatrix in GTA axes: rows right, up, at, pos (row vectors), with the flag word.
struct AnimRwMatrix {
    Vector3 right{1, 0, 0}, up{0, 1, 0}, at{0, 0, 1}, pos;
    std::uint32_t flags{};
};
// A glTF inverse bind matrix (16 floats, column-major, glTF axes) as the game's RwMatrix.
SA_CORE_API AnimRwMatrix RwMatrixFromGltf(const float matrix[16], std::uint32_t flags);
// RwMatrixInvert (0x7F2070; the general case 0x7F2160).
SA_CORE_API AnimRwMatrix RwMatrixInvert(const AnimRwMatrix& m);

struct AnimSkinBone {
    int boneId{-1};
    int parent{-1}; // index of the parent bone in the list, -1 for the root
    AnimRwMatrix inverseBind;
};
// SkinGetBonePositionsToTable (0x735360): each bone's position in its parent's bind space.
SA_CORE_API std::vector<Vector3> SkinBonePositions(std::span<const AnimSkinBone> bones);

struct PedBone {
    int boneId;
    int parentBoneId; // -1: the clump frame
};
// The 32 stock ped bones in HAnim order (format 8.1).
SA_CORE_API std::span<const PedBone> PedBones();
// ConvertBoneTag2BoneName (0x4D56F0): the name a skinned clump's frame binds by; nullptr for
// other tags.
SA_CORE_API const char* BoneTagName(int boneId);

// CPed::ShoulderBoneRotation (0x5DF560), run by CPed::PreRenderAfterTest for the player model
// only, after the hierarchy's matrices are updated: the breast bone (301, 302) takes the upper
// arm's matrix, relative to the clavicle with its X angle halved (CMatrix Euler angles,
// ORDER_ZYX | SWAP_XZ). Returns the breast's new matrix, in the space of the two given ones.
SA_CORE_API AnimRwMatrix ShoulderBoneMatrix(const AnimRwMatrix& upperArm, const AnimRwMatrix& clavicle);

// CAnimBlendClumpData of a skinned clump and its update (RpAnimBlendClumpUpdateAnimations).
class SA_CORE_API AnimBlendClump {
public:
    // dllexport instantiates every special member of an exported class; the copy ones would copy
    // move-only members (editor targets build SaGameCore as a DLL). Not copyable, movable.
    AnimBlendClump() = default;
    AnimBlendClump(const AnimBlendClump&) = delete;
    AnimBlendClump& operator=(const AnimBlendClump&) = delete;
    AnimBlendClump(AnimBlendClump&&) = default;
    AnimBlendClump& operator=(AnimBlendClump&&) = default;
    // RpAnimBlendClumpInitSkinned (0x4D6510) + RpAnimBlendClumpInit (0x4D6720): frames in
    // the skin's bone order, flags cleared, the root frame extracting velocity.
    void InitSkinned(std::span<const AnimSkinBone> bones);
    // RpAnimBlendClumpInitNonSkinned (with RpAnimBlendClumpInit, 0x4D6720): one frame per node,
    // FramePos the node's translation (the frame update's rest translation, as BonePos is for
    // a skinned clump), BONE_UNKNOWN tags. With one clip per frame, which is how cutscene
    // objects play, the non-skinned frame callbacks give the skinned ones' pose; they differ
    // only in how several blended rotations are summed.
    void InitNonSkinned(std::span<const AnimFrameNode> nodes);
    void InitFrames(std::vector<AnimBlendFrame> frames);
    bool skinned{true};

    // new CAnimBlendAssociation(clump, hierarchy) + RpAnimBlendClumpAddAssociation (0x4D6790):
    // first in the list, Start(startTime), then flags |= playFlags, blend = blendAmount.
    AnimBlendAssociation& AddAssociation(const AnimBlendHierarchy& hierarchy, std::uint16_t playFlags, float startTime,
        float blendAmount);
    void RemoveAssociation(AnimBlendAssociation& association);

    // RpAnimBlendClumpUpdateAnimations (0x4D34F0). timeStep in seconds (CEntity::UpdateAnim
    // passes CTimer::ms_fTimeStep * 0.02).
    void Update(float timeStep, bool onScreen = true);

    std::vector<AnimBlendFrame> frames;
    std::list<AnimBlendAssociation> associations; // newest first, as m_AnimList
    // m_PedPosition: CPed points it at m_vecAnimMovingShiftLocal (CPed::SetModelIndex).
    // The root's velocity extraction writes the frame's movement there: x and y, and z too
    // when the root frame has kFrameHasZVelocity.
    bool extractMovement{true};
    Vector3 movement;

private:
    std::vector<int> BoneIds() const;
};

}
