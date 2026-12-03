#include "MemoryManager.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace sa::memory;
struct Boundary final : Backend {
    alignas(4096) std::array<std::byte,65536> arena;
    State* state{};
    std::uint32_t success{}, offset{}, allocations{};
    std::vector<std::int64_t> trace;
    void* Pointer(std::uint32_t token) { return token ? arena.data()+token-1 : nullptr; }
    std::uint32_t Token(const void* ptr) const {
        return ptr ? static_cast<std::uint32_t>(static_cast<const std::byte*>(ptr)-arena.data()+1) : 0;
    }
    std::int32_t* Ints(std::size_t offsetBytes) { return reinterpret_cast<std::int32_t*>(arena.data()+offsetBytes); }
    void Emit(std::int32_t code, std::uint32_t a, std::uint32_t b) {
        trace.insert(trace.end(),{code,a,b,state->memoryUsed,state->blocksUsed,state->currentId,state->top,
                                 state->mainHeapId,state->smallHeapId,Token(state->usedById.data()),Token(state->blocksById.data())});
    }
    void* Allocate() { const auto slot = allocations++; return success ? arena.data()+slot*4096+offset : nullptr; }
    void* Malloc(std::uint32_t bytes) override { Emit(1,bytes,0); return Allocate(); }
    void Free(void* ptr) override { Emit(2,Token(ptr),0); }
    void* Realloc(void* ptr, std::uint32_t bytes) override { Emit(3,Token(ptr),bytes); return Allocate(); }
    void* Calloc(std::uint32_t count, std::uint32_t bytes) override { Emit(4,count,bytes); return Allocate(); }
    void InitScratchHeap(std::span<std::byte> storage, bool owns) override {
        if (storage.data() != state->scratch.data()) { throw std::runtime_error("Wrong scratch buffer"); }
        Emit(5,static_cast<std::uint32_t>(storage.size()),owns);
    }
};
void ReadHeader(std::istream& in, State& s) {
    in >> s.memoryUsed >> s.blocksUsed >> s.currentId >> s.top >> s.mainHeapId >> s.smallHeapId;
    for (auto& id : s.idStack) { in >> id; }
}
std::vector<std::int64_t> Header(const State& s, const Boundary& b) {
    std::vector<std::int64_t> result{s.memoryUsed,s.blocksUsed,s.currentId,s.top,s.mainHeapId,s.smallHeapId};
    result.insert(result.end(),s.idStack.begin(),s.idStack.end());
    result.insert(result.end(),{b.Token(s.usedById.data()),b.Token(s.blocksById.data()),
                               static_cast<std::int64_t>(s.usedById.size()),static_cast<std::int64_t>(s.blocksById.size())});
    return result;
}
}
int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        std::ifstream input(argv[1]);
        if (!input) { throw std::runtime_error("Missing memory-manager fixture"); }
        unsigned cases{};
        std::int32_t op{},id{};
        std::uint32_t a{},b{},hint{},pointer{};
        unsigned nonnull{};
        while (input >> op >> a >> b >> hint >> pointer >> id >> nonnull) {
            ++cases;
            State s;
            Boundary backend;
            backend.state = &s;
            backend.arena.fill(std::byte{0xcd});
            input >> backend.success >> backend.offset;
            ReadHeader(input,s);
            s.usedById = {backend.Ints(14*4096),32};
            s.blocksById = {backend.Ints(15*4096),32};
            for (auto& value : s.usedById) { input >> value; }
            for (auto& value : s.blocksById) { input >> value; }
            std::int64_t result = -2,backing = -2;
            BlockMetadata metadata{a,static_cast<std::int16_t>(id)};
            switch (op) {
            case 0: s.Init(); break;
            case 1: result = backend.Token(Malloc(backend,a,hint)); break;
            case 2: Free(backend,backend.Pointer(pointer)); break;
            case 3: result = backend.Token(Realloc(backend,backend.Pointer(pointer),a,hint)); break;
            case 4: result = backend.Token(Calloc(backend,a,b,hint)); break;
            case 5: s.InitScratchPad(backend); break;
            case 6: {
                const auto block = MallocAlign(backend,a,b,hint);
                result = backend.Token(block.data); backing = backend.Token(block.backing); break;
            }
            case 7: FreeAlign(backend,{backend.Pointer(pointer+16),backend.Pointer(pointer)}); break;
            case 8: s.RegisterMalloc(metadata); break;
            case 9: s.RegisterFree(nonnull ? &metadata : nullptr); break;
            case 10: s.InitMemoryTracking(static_cast<std::int32_t>(a),backend); break;
            default: throw std::runtime_error("Unknown memory operation");
            }
            std::int64_t expected{};
            input >> expected;
            bool matches = result == expected;
            input >> expected; matches &= backing == expected;
            for (const auto value : Header(s,backend)) { input >> expected; matches &= value == expected; }
            for (const auto offset : {14*4096,15*4096}) {
                for (std::size_t i = 0; i < 32; ++i) { input >> expected; matches &= backend.Ints(offset)[i] == expected; }
            }
            std::size_t windows{};
            input >> windows;
            std::size_t compared{};
            for (const auto span : {s.usedById,s.blocksById}) {
                if (!span.data()) { continue; }
                for (std::size_t i = 0; i < span.size()+4; ++i) {
                    std::uint32_t value{};
                    std::memcpy(&value,reinterpret_cast<const std::byte*>(span.data())+i*4,4);
                    input >> expected; matches &= value == expected; ++compared;
                }
            }
            matches &= windows == compared;
            std::size_t traceSize{};
            input >> traceSize;
            std::vector<std::int64_t> expectedTrace(traceSize);
            for (auto& value : expectedTrace) { input >> value; }
            matches &= backend.trace == expectedTrace;
            if (!input || !matches) {
                std::cerr << "Memory mismatch case " << cases << " op " << op << " result " << result
                          << " trace " << backend.trace.size() << '/' << traceSize << '\n';
                return 1;
            }
        }
        if (!input.eof() || cases < 1000) { throw std::runtime_error("Incomplete memory fixture"); }
        std::cout << cases << " cases, tracking/stack/guards/alignment and backend traces, 0 mismatches\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
