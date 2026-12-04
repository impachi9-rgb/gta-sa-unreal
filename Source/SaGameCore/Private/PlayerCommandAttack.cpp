#include "PlayerCommandAttack.h"

namespace sa {
// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Task/TaskAllocator/taskallocator.cpp/.h (GPL-3.0).
PlayerCommandAttackAllocator::PlayerCommandAttackAllocator(std::uint32_t target, std::int32_t groupId,
    std::int32_t pedType, std::uint32_t player, PlayerAttackReferences& references) // 0x69C480 -> 0x69C240
    : target_(target), groupId_(groupId), originator_(player), timer_{}, references_(references) {
    if (target_) { references_.Register(target_); }
    if (originator_) { references_.Register(originator_); }
    pedType_=pedType;
}
PlayerCommandAttackAllocator::~PlayerCommandAttackAllocator() { // 0x69C2D0
    if (target_) { references_.CleanUp(target_); }
    if (originator_) { references_.CleanUp(originator_); }
}
std::int32_t PlayerCommandAttackAllocator::GetType() const { return 6; } // 0x69C4C0
}
