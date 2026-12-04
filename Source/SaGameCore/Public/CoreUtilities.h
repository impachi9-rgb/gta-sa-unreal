#pragma once
#include "AnimClip.h"
#include "Collision.h"
#include <functional>
#include <span>

namespace sa {
constexpr std::uint32_t KeyByte(std::uint32_t key, std::uint8_t byte) {
    key ^= byte;
    for (int bit=0;bit<8;++bit) { key=(key>>1)^(0xEDB88320u&(0u-(key&1u))); }
    return key;
}
SA_CORE_API std::uint32_t GetKey(const std::uint8_t* bytes, std::int32_t length);
SA_CORE_API std::uint32_t AppendStringToKey(std::uint32_t key, const std::uint8_t* text);
struct EntryInfoLinks { std::int32_t previous{-1}, next{-1}; };
// Valid acyclic list, -1 null. release owns pool deallocation and does not change live links.
SA_CORE_API void FlushEntryInfoList(std::int32_t& head, std::span<EntryInfoLinks> nodes,
    const std::function<void(std::int32_t)>& release);
// Updates rotation only; the matrix position is preserved.
SA_CORE_API void QuaternionGetMatrix(const Quaternion& quaternion, Matrix& matrix);
}
