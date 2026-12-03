#include "MemoryManager.h"
#include <bit>
#include <limits>
#include <new>
#include <stdexcept>

// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/RwStuff/MemoryMgr.cpp. Native descriptor layout is confined to the oracle.
namespace sa::memory {
namespace {
void Add(std::int32_t& value, std::uint32_t delta) {
    value = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(value)+delta);
}
void Validate(const State& state, std::int16_t id) {
    if (id != -1 && (id < 0 || static_cast<std::size_t>(id) >= state.usedById.size() ||
                    static_cast<std::size_t>(id) >= state.blocksById.size())) { throw std::out_of_range("Memory tracking ID"); }
}
}
void* Malloc(Backend& b, std::uint32_t bytes, std::uint32_t) { return b.Malloc(bytes); } // 0x72F420
void Free(Backend& b, void* block) { b.Free(block); } // 0x72F430
void* Realloc(Backend& b, void* block, std::uint32_t bytes, std::uint32_t) { return b.Realloc(block,bytes); } // 0x72F440
void* Calloc(Backend& b, std::uint32_t count, std::uint32_t bytes, std::uint32_t) { return b.Calloc(count,bytes); } // 0x72F460
AlignedBlock MallocAlign(Backend& b, std::uint32_t bytes, std::uint32_t alignment, std::uint32_t) { // 0x72F4C0
    if (alignment < 4 || (alignment&(alignment-1)) || bytes > std::numeric_limits<std::uint32_t>::max()-alignment) {
        throw std::invalid_argument("Unsupported aligned allocation size/alignment");
    }
    void* const backing = b.Malloc(bytes+alignment);
    if (!backing) { return {}; } // native would access an invalid prefix on allocation failure
    const auto address = reinterpret_cast<std::uintptr_t>(backing);
    const auto aligned = (address+alignment)&~(static_cast<std::uintptr_t>(alignment)-1);
    return {reinterpret_cast<void*>(aligned),backing};
}
void FreeAlign(Backend& b, const AlignedBlock& block) { b.Free(block.backing); } // 0x72F4F0
void State::Init() {} // 0x72F3B0: measured PC no-op, not an unimplemented allocator
void State::InitScratchPad(Backend& b) { b.InitScratchHeap(scratch,false); } // 0x72F480
void State::RegisterMalloc(BlockMetadata block) { // 0x72F770
    Validate(*this,block.id);
    const auto charged = block.payloadBytes+16u;
    Add(memoryUsed,charged); Add(blocksUsed,1u);
    if (block.id != -1) { Add(usedById[block.id],charged); Add(blocksById[block.id],1u); }
}
void State::RegisterFree(const BlockMetadata* block) { // 0x72F7C0
    if (!block) { return; }
    Validate(*this,block->id);
    const auto charged = block->payloadBytes+16u;
    Add(memoryUsed,0u-charged); Add(blocksUsed,0xffffffffu);
    if (block->id != -1) { Add(usedById[block->id],0u-charged); Add(blocksById[block->id],0xffffffffu); }
}
void State::InitMemoryTracking(std::int32_t ids, Backend& b) { // 0x72F8F0
    if (ids < 0 || ids > std::numeric_limits<std::int32_t>::max()/4 || top < 0 || top > 14) {
        throw std::invalid_argument("Unsupported memory tracking capacity/stack");
    }
    idStack[top++] = currentId; // PushMemId(1), then PushMemId(-1)
    idStack[top++] = 1;
    memoryUsed = 0;
    currentId = mainHeapId = smallHeapId = -1;
    const auto bytes = static_cast<std::uint32_t>(ids)*4u;
    auto* used = static_cast<std::int32_t*>(b.Malloc(bytes));
    if (!used && ids) { throw std::bad_alloc(); }
    usedById = {used,static_cast<std::size_t>(ids)};
    auto* blocks = static_cast<std::int32_t*>(b.Malloc(bytes));
    if (!blocks && ids) { throw std::bad_alloc(); }
    blocksById = {blocks,static_cast<std::size_t>(ids)};
    currentId = idStack[--top]; // PopMemId once: leave ID 1 and the prior ID on the stack
    mainHeapId = smallHeapId = currentId;
    for (std::int32_t i = 0; i < ids; ++i) { usedById[i] = 0; blocksById[i] = 0; }
}
}
