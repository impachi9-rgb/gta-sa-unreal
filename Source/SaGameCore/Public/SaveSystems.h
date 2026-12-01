// Small systems of gta_sa.exe 1.0 US whose state the saved game keeps and that the port did not
// have yet: C3dMarkers' user markers (block 27) and CStuntJumpManager's jumps (block 24).
// gta-reversed's 3dMarkers.cpp and StuntJumpManager.cpp are the map of names.
// docs/notes/savegame.ru.md.
#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h" // Vector3

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace sa {

// tUser3dMarker (0x1C bytes, ms_user3dMarkers 0xC80258): the bool's three padding bytes are
// kept because Save and Load copy the records whole.
struct User3dMarker {
    std::uint8_t isUsed{};
    std::array<std::uint8_t, 3> padding{};
    Vector3 position{};
    std::uint32_t red{}, green{}, blue{};
};

class SA_CORE_API User3dMarkers {
public:
    static constexpr std::size_t kCount = 5;
    static constexpr std::size_t kSaveSize = kCount * 0x1C;

    // C3dMarkers::User3dMarkerSet (0x720FD0): the first unused marker, or -1. The exe takes a
    // HUD colour index and stores its CHudColours::GetRGB red, green and blue; the caller
    // resolves the colour here.
    std::int32_t Set(const Vector3& position, std::uint8_t red, std::uint8_t green, std::uint8_t blue);
    void Delete(std::int32_t index) { // 0x721090
        if (index > -1 && index < static_cast<std::int32_t>(kCount)) markers[static_cast<std::size_t>(index)].isUsed = 0;
    }

    // C3dMarkers::SaveUser3dMarkers (0x5D4300) / LoadUser3dMarkers (0x5D42E0), block 27. Load
    // returns the bytes used, or 0 for a short block.
    std::vector<std::uint8_t> Save() const;
    std::size_t Load(const std::uint8_t* data, std::size_t size);

    std::array<User3dMarker, kCount> markers{};
};

// CIplStore's pool (ms_pPool 0x8E3FB0, 256 IplDef of 0x34) as the saved game reads it: whether
// the slot is used, and the IplDef bytes loaded (+0x2D), disableDynamicStreaming (+0x2F) and
// ignoreWhenDeleted (+0x30).
struct IplSaveSlot {
    bool used{};
    bool loaded{};
    bool disableDynamicStreaming{};
    bool ignoreWhenDeleted{};
};
enum class IplLoadAction : std::uint8_t { None, RequestAndIgnore, RemoveAndIgnore };

// CIplStore::Save (0x5D5420), block 21: u32 256, then a byte for each slot 1..255: used, loaded
// and disableDynamicStreaming. slots is indexed by slot; missing ones are free.
SA_CORE_API std::vector<std::uint8_t> SaveIpls(std::span<const IplSaveSlot> slots);
// CIplStore::Load (0x5D54A0): for each used slot, a non-zero byte is RequestIplAndIgnore
// (0x405850: CStreaming::RequestModel(25255 + slot, 8), disableDynamicStreaming on,
// ignoreWhenDeleted off); a zero byte on a loaded slot with disableDynamicStreaming is
// RemoveIplAndIgnore (0x405890: CStreaming::RemoveModel(25255 + slot), the same two flags). Both
// bodies are obfuscated in the exe; what they do is the oracle's (Unicorn) reading. Returns
// the action of each of the 256 slots, or nothing for a short block.
SA_CORE_API std::vector<IplLoadAction> LoadIpls(std::span<const std::uint8_t> block, std::span<const IplSaveSlot> slots);

// CStuntJump (0x44 bytes): two CBoundingBox (min, max), the camera, the reward, done and found;
// the two bytes after found are kept (Save and Load copy the record whole).
struct StuntJump {
    Vector3 startMin{}, startMax{};
    Vector3 endMin{}, endMax{};
    Vector3 camera{};
    std::int32_t reward{};
    std::uint8_t done{}, found{};
    std::array<std::uint8_t, 2> padding{};
};

// CStuntJumpManager's pool (mp_poolStuntJumps 0xA9A888, 256 slots) and m_iNumJumps (0xA9A89C).
class SA_CORE_API StuntJumps {
public:
    static constexpr std::size_t kPoolSize = 256;
    static constexpr std::size_t kJumpSize = 0x44;

    // CStuntJumpManager::Save (0x5D5570): m_iNumJumps, then every used slot of the pool.
    std::vector<std::uint8_t> Save() const;
    // Load (0x5D5920): each record goes into a new slot of the pool (CPool::New, which takes the
    // first free slot of an emptied pool; here always the first free slot), and m_iNumJumps
    // becomes the file's count. The pool is not cleared first. A count larger than the free
    // slots is a failed load (the exe would write through a null slot). Returns the bytes used,
    // or 0.
    std::size_t Load(const std::uint8_t* data, std::size_t size);

    std::array<StuntJump, kPoolSize> slots{};
    std::array<bool, kPoolSize> used{};
    std::int32_t numJumps{};
};

}
