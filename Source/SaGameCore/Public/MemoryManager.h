#pragma once
#include "SaCoreExport.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace sa::memory {
struct SA_CORE_API Backend {
    virtual ~Backend() = default;
    virtual void* Malloc(std::uint32_t bytes) = 0;
    virtual void Free(void* block) = 0;
    virtual void* Realloc(void* block, std::uint32_t bytes) = 0;
    virtual void* Calloc(std::uint32_t count, std::uint32_t bytes) = 0;
    virtual void InitScratchHeap(std::span<std::byte> storage, bool ownsStorage) = 0;
};
// Metadata is explicit; the portable core never reads a native descriptor before a pointer.
struct BlockMetadata { std::uint32_t payloadBytes{}; std::int16_t id{-1}; };
// Keep backing separately rather than storing a 32-bit pointer immediately before data.
struct AlignedBlock { void* data{}; void* backing{}; };
SA_CORE_API void* Malloc(Backend& backend, std::uint32_t bytes, std::uint32_t hint = 0); // 0x72F420
SA_CORE_API void Free(Backend& backend, void* block); // 0x72F430
SA_CORE_API void* Realloc(Backend& backend, void* block, std::uint32_t bytes, std::uint32_t hint = 0); // 0x72F440
SA_CORE_API void* Calloc(Backend& backend, std::uint32_t count, std::uint32_t bytes, std::uint32_t hint = 0); // 0x72F460
SA_CORE_API AlignedBlock MallocAlign(Backend& backend, std::uint32_t bytes, std::uint32_t alignment,
                                    std::uint32_t hint = 0); // 0x72F4C0; power of two >=4, size sum must fit
SA_CORE_API void FreeAlign(Backend& backend, const AlignedBlock& block); // 0x72F4F0

struct SA_CORE_API State {
    std::int32_t memoryUsed{}, blocksUsed{}, currentId{};
    std::array<std::int32_t,16> idStack{};
    std::int32_t top{};
    std::int32_t mainHeapId{}, smallHeapId{};
    std::span<std::int32_t> usedById, blocksById; // caller/backend owns storage, including prior arrays
    std::array<std::byte,16384> scratch{};

    void Init(); // 0x72F3B0; the PC function is empty
    void InitScratchPad(Backend& backend); // 0x72F480; external heap initialization
    void RegisterMalloc(BlockMetadata block); // 0x72F770; historical 16-byte accounting charge
    void RegisterFree(const BlockMetadata* block); // 0x72F7C0; null is a no-op
    void InitMemoryTracking(std::int32_t ids, Backend& backend); // 0x72F8F0
};
}
