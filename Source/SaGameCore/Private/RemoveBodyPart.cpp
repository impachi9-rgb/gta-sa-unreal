#include "RemoveBodyPart.h"

// CEventDamage::ProcessDamage (0x4B3A20), ComputeBodyPartToRemove (0x4ADC10 .. 0x4ADCF7),
// CPed::RemoveBodyPart (0x5F0140) and the bRemoveHead parts of CPed::PreRenderAfterTest
// (0x5E6D5F, 0x5E6F68) from the gta_sa.exe 1.0 US disassembly; gta-reversed served as the map
// of names (its bit names around bRemoveHead are off by one: the exe tests bit 15).
namespace sa {

namespace {

constexpr float kRandScale = 3.05175781e-05f; // 0x858B14, 1/32768

// CGeneral::GetRandomNumberInRange(int, int) (0x407180).
std::int32_t RandomInRange(std::int32_t min, std::int32_t max, const std::function<std::int32_t()>& rand) {
    const float scaled = static_cast<float>(rand() & 0xFFFF) * kRandScale;
    return static_cast<std::int32_t>(scaled * static_cast<float>(max - min)) + min;
}

} // namespace

std::int32_t ComputeBodyPartToRemove(std::int32_t weapon, std::int32_t piece, bool forceDeath,
                                     const std::function<std::int32_t()>& rand) {
    // The switch takes the weapon as unsigned: anything above 0x33 leaves the node at 0.
    const auto w = static_cast<std::uint32_t>(weapon);
    if (w > 0x33 || !forceDeath) {
        return 0;
    }
    if (w <= 0xF || w == 0x2E) {
        return ped_node::Head;
    }
    switch (w) {
    case 0x10: case 0x23: case 0x24: case 0x33: {
        static constexpr std::int32_t kNodes[] = {3, 8, 2, 4, 7}; // filled on the stack at 0x4ADCBD
        return kNodes[RandomInRange(0, 5, rand)];
    }
    case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1E: case 0x1F: case 0x21: case 0x22: case 0x26:
        switch (piece) {
        case 5: return 3;
        case 6: return 4;
        case 7: return 7;
        case 8: return 8;
        case 9: return ped_node::Head;
        default: return 0;
        }
    default:
        return 0;
    }
}

std::int32_t ProcessDamageBodyPart(PedPhysicsState& ped, std::int32_t weapon, std::int32_t piece, bool forceDeath,
                                   bool shootLimbs, bool boneHasFrame, const std::function<std::int32_t()>& rand) {
    const std::int32_t node = ComputeBodyPartToRemove(weapon, piece, forceDeath, rand);
    if (node == 0) {
        return 0;
    }
    if (boneHasFrame && shootLimbs) {
        ped.pedFlags[0] |= PedFlag::kRemoveHead;
        ped.bodyPartToRemove = static_cast<std::int8_t>(node);
    }
    return node;
}

bool HeadRemoved(const PedPhysicsState& ped) {
    return (ped.pedFlags[0] & PedFlag::kRemoveHead) != 0 && ped.bodyPartToRemove == ped_node::Head;
}

bool HeadBleeds(const PedPhysicsState& ped, bool dyingStuck, std::uint32_t frameCounter) {
    return HeadRemoved(ped) && ped.pedState != 0x37 && !dyingStuck && (frameCounter & 7u) > 3u;
}

void KeepRemovedBodyPart(const PedPhysicsState& from, PedPhysicsState& to) {
    to.pedFlags[0] = (to.pedFlags[0] & ~PedFlag::kRemoveHead) | (from.pedFlags[0] & PedFlag::kRemoveHead);
    to.bodyPartToRemove = from.bodyPartToRemove;
}

} // namespace sa
