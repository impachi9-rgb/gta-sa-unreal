// Adapted from Almamu/gtasa-pc-matching, src/Game/Ragdoll/IKChain.cpp/.h,
// ac29aa596db878bc989dfff109052c0ed3f5845b (GPL-3.0).
// Also consulted gta-reversed, source/game_sa/Ragdoll/IKChain.cpp,
// 7beed6d04dc4a113dcce06e096c1d432882896de. docs/notes/ik_chain_operations.ru.md.
#include "IkChain.h"
#include "ClothesBuilder.h"
#include "PedPhysicsInternal.h"
#include <bit>
#include <cassert>
#include <utility>

namespace sa {
void IkChain::Exit(const std::function<void(std::int32_t, IkBoneNode&)>& returnBone) {
    for (std::int32_t index = 0; index < static_cast<std::int32_t>(bones.size()); ++index)
        returnBone(index, bones[static_cast<std::size_t>(index)]);
    std::vector<IkBoneNode>().swap(bones);
}
void IkChain::SetBlend(float value) { blend = value; }
void IkChain::SetOffsetBoneTag(std::int32_t tag) { offsetBone = tag; }
void IkChain::SetOffsetPos(Vector3 position) { offsetPosition = position; }
std::int32_t IkChain::GetPriority() const { return priority; }
const IkBoneNode* IkChain::GetBoneNodeFromTag(std::int32_t tag) const {
    for (const auto& bone : bones) if (bone.tag == tag) return &bone;
    return nullptr;
}
IkBoneNode* IkChain::GetBoneNodeFromTag(std::int32_t tag) {
    return const_cast<IkBoneNode*>(std::as_const(*this).GetBoneNodeFromTag(tag));
}
bool IkChain::IsAtTarget(float range, float* distance) const {
    assert(!bones.empty());
    const auto& position = bones.front().world.pos;
    const float x = offsetWorld.x - position.x;
    const float y = offsetWorld.y - position.y;
    const float z = offsetWorld.z - position.z;
    using pedphys::Round24;
    // 0x7EDAC0 stores the squared sum before looking it up in RenderWare's sqrt table.
    const double xx = Round24(static_cast<double>(x) * x);
    const double yy = Round24(static_cast<double>(y) * y);
    const double zz = Round24(static_cast<double>(z) * z);
    const float length = RwSqrt(static_cast<float>(Round24(Round24(xx + yy) + zz)));
    if (distance) *distance = length;
    return length <= range && blend > std::bit_cast<float>(0x3F7AE148u);
}
void IkChain::GetLimits(std::int32_t tag, std::int32_t axis, float& minimum, float& maximum) const {
    const auto* bone = GetBoneNodeFromTag(tag);
    assert(bone);
    bone->GetLimits(axis, minimum, maximum);
}
void IkChain::SetLimits(std::int32_t tag, std::int32_t axis, float minimum, float maximum) {
    auto* bone = GetBoneNodeFromTag(tag);
    assert(bone);
    bone->SetLimits(axis, minimum, maximum);
}
float IkChain::GetBoneSpeed(std::int32_t tag) const {
    const auto* bone = GetBoneNodeFromTag(tag);
    assert(bone);
    return bone->GetSpeed();
}
void IkChain::SetBoneSpeed(std::int32_t tag, float value) {
    auto* bone = GetBoneNodeFromTag(tag);
    assert(bone);
    bone->SetSpeed(value);
}
}
