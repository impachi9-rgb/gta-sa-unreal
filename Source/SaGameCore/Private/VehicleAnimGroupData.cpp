#include "VehicleAnimGroupData.h"
#include "CarJack.h"
#include <cassert>

namespace sa {
namespace {
template<class T> T& At(std::span<T> groups, std::int32_t index) {
    assert(index >= 0 && static_cast<std::size_t>(index) < groups.size());
    return groups[static_cast<std::size_t>(index)];
}
}
// CVehicleAnimGroup::CVehicleAnimGroup, 0x5BD420: only five cached offsets are cleared.
void ConstructVehicleAnimationGroup(VehicleAnimationGroup& group) {
    group.firstGroup = group.secondGroup = 0;
    group.animationFlags = group.specialFlags = 0;
    group.generalTiming.fill(0.f);
    group.startTiming.fill(0.f);
    group.endTiming.fill(0.f);
    for (std::size_t index = 0; index < 5; ++index) group.doorOffsets[index] = {};
}
// CVehicleAnimGroup::CopyAnimGroup, 0x5B9E40: padding and cached offsets stay intact.
void CopyVehicleAnimationGroup(VehicleAnimationGroup& destination, const VehicleAnimationGroup& source) {
    destination.firstGroup = source.firstGroup;
    destination.secondGroup = source.secondGroup;
    destination.animationFlags = source.animationFlags;
    destination.specialFlags = source.specialFlags;
    destination.generalTiming = source.generalTiming;
    destination.startTiming = source.startTiming;
    destination.endTiming = source.endTiming;
}
// CVehicleAnimGroup::InitAnimGroup, 0x5B9EB0.
void InitializeVehicleAnimationGroup(VehicleAnimationGroup& group, std::uint32_t first, std::uint32_t second,
    std::uint32_t animationFlags, std::uint32_t specialFlags, const std::array<float, 5>& generalTiming,
    const std::array<float, 4>& startTiming, const std::array<float, 4>& endTiming) {
    group.firstGroup = static_cast<std::uint8_t>(first);
    group.secondGroup = static_cast<std::uint8_t>(second);
    group.animationFlags = animationFlags;
    group.specialFlags = specialFlags;
    group.generalTiming = generalTiming;
    group.startTiming = startTiming;
    group.endTiming = endTiming;
}
// CVehicleAnimGroupData::GetGroupForAnim, 0x639FC0 -> CVehicleAnimGroup::GetGroup, 0x6E3B00.
std::int32_t VehicleDataGroupForAnim(std::span<const VehicleAnimationGroup> groups, std::int32_t index, std::int32_t anim) {
    return VehicleAnimGroupForAnim(At(groups, index), anim);
}
// CVehicleAnimGroupData::UsesTruckDrivingAnims, 0x639FE0.
bool VehicleDataUsesTruckAnims(std::span<const VehicleAnimationGroup> groups, std::int32_t index) {
    return (At(groups, index).specialFlags & 8u) != 0;
}
// CVehicleAnimGroupData::UsesKartDrivingAnims, 0x6D09E0.
bool VehicleDataUsesKartAnims(std::span<const VehicleAnimationGroup> groups, std::int32_t index) {
    return (At(groups, index).specialFlags & 4u) != 0;
}
// CVehicleAnimGroupData::GetInOutTimings, 0x645630 (including 0x40A238).
VehicleInOutTiming VehicleDataInOutTiming(std::span<const VehicleAnimationGroup> groups, std::int32_t index,
    std::int32_t timing) {
    assert(timing >= 0 && timing < 4);
    const auto& group = At(groups, index);
    return {group.startTiming[timing], group.endTiming[timing]};
}
// CVehicleAnimGroupData::GetAnimDoorOffset, 0x645600, with ComputeAnimDoorOffsets, 0x6E3D10.
Vector3 VehicleDataDoorOffset(std::span<VehicleAnimationGroup> groups, std::int32_t index, std::int32_t kind,
    const VehicleAnimationTranslation& translation) {
    assert(kind >= 0 && kind < 7);
    auto& group = At(groups, index);
    auto& offset = group.doorOffsets[kind];
    // The x87 squared length keeps its extended exponent range until comparison:
    // even the smallest nonzero float has a nonzero square there. NaNs are hits.
    if (offset.x == 0.f && offset.y == 0.f && offset.z == 0.f) {
        constexpr std::array<std::int32_t, 7> animations{0x167, 0x169, 0x16B, 0x175, 0x177, 0x17A, 0x17B};
        const auto anim = animations[kind];
        if (const auto last = translation(VehicleAnimGroupForAnim(group, anim), anim)) offset = *last;
    }
    return offset;
}
}
