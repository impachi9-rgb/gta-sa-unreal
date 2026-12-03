#include "IkChain.h"
#include <bit>
#include <stdexcept>

// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Ragdoll/BoneNode.cpp. Explicit indices replace the native intrusive pointers.
namespace sa {
namespace {
const IkBoneInfo& Info(std::span<const IkBoneInfo> infos, std::int32_t tag) {
    const auto id = IkBoneIdFromTag(infos,tag);
    if (id < 0) { throw std::invalid_argument("Bone tag is absent from the 32-row table"); }
    return infos[id];
}
void Clamp(Vector3& minimum, Vector3& maximum, const Vector3& value, bool x, bool y, bool z) {
    if (x) { minimum.x = maximum.x = value.x; }
    if (y) { minimum.y = maximum.y = value.y; }
    if (z) { minimum.z = maximum.z = value.z; }
}
}
void IkBoneNode::Construct() { // 0x616B30
    previous = next = childHead = childTail = -1;
    childCount = 0;
}
void IkBoneNode::Destroy() {} // 0x616B80: List_c::~List_c and ListItem_c::~ListItem_c return immediately
void IkBoneAddChild(std::span<IkBoneNode> nodes, std::int32_t parent, std::int32_t child) { // 0x616BD0
    if (parent < 0 || child < 0 || static_cast<std::size_t>(parent) >= nodes.size() ||
        static_cast<std::size_t>(child) >= nodes.size()) { throw std::out_of_range("Bone child index"); }
    auto& p = nodes[parent];
    auto& c = nodes[child];
    c.parent = parent;
    const auto oldHead = p.childHead;
    p.childHead = child;
    c.previous = -1;
    c.next = oldHead;
    if (oldHead >= 0) { nodes[oldHead].previous = child; }
    else { p.childTail = child; }
    p.childCount = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(p.childCount)+1u);
}
void IkBoneNode::GetLimits(std::int32_t axis, float& minimum, float& maximum) const { // 0x616BF0
    if (axis == 0) { minimum = limitMin.x; maximum = limitMax.x; }
    else if (axis == 1) { minimum = limitMin.y; maximum = limitMax.y; }
    else if (axis == 2) { minimum = limitMin.z; maximum = limitMax.z; }
}
void IkBoneNode::SetLimits(std::int32_t axis, float minimum, float maximum) { // 0x616C50
    if (axis == 0) { limitMin.x = minimum; limitMax.x = maximum; }
    else if (axis == 1) { limitMin.y = minimum; limitMax.y = maximum; }
    else if (axis == 2) { limitMin.z = minimum; limitMax.z = maximum; }
}
float IkBoneNode::GetSpeed() const { return speed; } // 0x616CB0
void IkBoneNode::SetSpeed(float value) { speed = value; } // 0x616CC0
std::int32_t IkBoneIdFromTag(std::span<const IkBoneInfo> infos, std::int32_t tag) { // 0x617050
    if (infos.size() < 32) { throw std::invalid_argument("Bone table needs 32 rows"); }
    for (std::int32_t i = 0; i < 32; ++i) { if (infos[i].tag == tag) { return i; } }
    return -1;
}
void IkBoneNode::ClampLimitsDefault(std::span<const IkBoneInfo> infos, bool x, bool y, bool z, bool skip) { // 0x617530
    if (skip) { return; }
    Clamp(limitMin,limitMax,Info(infos,tag).pose,x,y,z);
}
void IkBoneNode::ClampLimitsCurrent(bool x, bool y, bool z, bool skip) { // 0x6175D0
    if (skip) { return; }
    Vector3 angles;
    IkQuatToEuler(orientation,angles);
    Clamp(limitMin,limitMax,angles,x,y,z);
}
bool IkBoneNode::Init(std::int32_t boneTag, std::int32_t frameIdentity, const Quaternion& rotation,
                      const Vector3& translation, std::span<const IkBoneInfo> infos) { // 0x6177B0
    tag = boneTag;
    frame = frameIdentity;
    orientation = rotation;
    position = translation;
    parent = -1;
    childHead = childTail = -1; childCount = 0; // RemoveAll does not unlink or destroy child payloads
    const auto& info = Info(infos,tag);
    limitMin = {info.pose.x-info.minX,info.pose.y-info.minY,info.pose.z-info.minZ};
    limitMax = {info.pose.x+info.maxX,info.pose.y+info.maxY,info.pose.z+info.maxZ};
    speed = 1.0f;
    return true;
}
}
