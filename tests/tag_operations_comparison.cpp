#include "TagManager.h"

#include <bit>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using Bits = std::array<std::uint32_t,3>;
Bits VectorBits(const sa::Vector3& vector) { return {std::bit_cast<std::uint32_t>(vector.x),
    std::bit_cast<std::uint32_t>(vector.y),std::bit_cast<std::uint32_t>(vector.z)}; }
}

int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        std::ifstream input(argv[1]);
        if (!input) { throw std::runtime_error("Missing tag operations fixture"); }
        unsigned records{},percentCases{},modelCases{},atomicCases{},descriptorCases{};
        char tag{};
        while (input >> tag) {
            ++records;
            bool matches = true;
            if (tag == 'P') {
                ++percentCases;
                unsigned total{};
                std::int32_t cached{},expected{};
                input >> total >> cached >> expected;
                sa::TagManager manager;
                manager.tags.resize(total);
                manager.numTagged = cached;
                matches = manager.GetPercentageTagged() == expected;
            } else if (tag == 'M') {
                ++modelCases;
                std::int32_t type{};
                std::uint16_t flags{};
                unsigned disabled{},expected{};
                input >> type >> flags >> disabled >> expected;
                matches = sa::TagManager::IsTagModel(type,flags,disabled != 0) == (expected != 0);
            } else if (tag == 'A') {
                ++atomicCases;
                unsigned mode{};
                sa::TagAtomicState atomic,expected;
                std::uint32_t pipeline{},alpha{};
                unsigned result{};
                input >> mode >> atomic.userValue >> atomic.geometryFlags >> atomic.materialPipelineIds[0]
                      >> atomic.materialPipelineIds[1] >> pipeline >> alpha >> expected.userValue
                      >> expected.geometryFlags >> expected.materialPipelineIds[0] >> expected.materialPipelineIds[1] >> result;
                if (mode == 0) { sa::TagManager::SetAlpha(atomic,static_cast<std::uint8_t>(alpha)); }
                else if (mode == 1) { sa::TagManager::SetupAtomic(atomic,pipeline); }
                else if (mode != 2) { throw std::runtime_error("Unknown atomic operation"); }
                matches = atomic.userValue == expected.userValue && atomic.geometryFlags == expected.geometryFlags &&
                    atomic.materialPipelineIds == expected.materialPipelineIds && sa::TagManager::GetAlpha(atomic) == result;
            } else if (tag == 'D') {
                ++descriptorCases;
                unsigned restart{},total{},hasAtomic{};
                std::int32_t cached{},query{},selected{};
                std::uint16_t user{};
                input >> restart >> total >> cached >> query >> hasAtomic >> user >> selected;
                std::array<sa::Vector3,17> positions;
                for (auto& position : positions) {
                    unsigned matrix{};
                    Bits bits{};
                    input >> matrix >> bits[0] >> bits[1] >> bits[2];
                    position = {std::bit_cast<float>(bits[0]),std::bit_cast<float>(bits[1]),std::bit_cast<float>(bits[2])};
                }
                sa::TagManager manager;
                for (unsigned i = 0; i < total; ++i) {
                    std::int32_t host{};
                    unsigned alpha{};
                    input >> host >> alpha;
                    manager.AddTag({111.f,-222.f,333.f},{1.f,2.f,3.f},host);
                    manager.tags.back().alpha = static_cast<std::uint8_t>(alpha);
                }
                manager.numTagged = cached;
                const auto before = manager.tags;
                sa::TagAtomicState atomic;
                atomic.userValue = user;
                if (restart) { manager.ShutdownForRestart(); }
                std::int32_t found{};
                unsigned alpha{},expectedCached{};
                Bits expectedPosition{};
                input >> found >> alpha >> expectedPosition[0] >> expectedPosition[1] >> expectedPosition[2] >> expectedCached;
                matches = manager.FindTagDesc(query) == found &&
                    manager.GetAlpha(query,hasAtomic ? &atomic : nullptr) == alpha &&
                    manager.numTagged == static_cast<std::int32_t>(expectedCached) && manager.tags.size() == total &&
                    atomic.userValue == user;
                for (unsigned i = 0; i < total; ++i) {
                    unsigned expectedAlpha{};
                    input >> expectedAlpha;
                    matches &= manager.tags[i].alpha == expectedAlpha && manager.tags[i].hostId == before[i].hostId &&
                        VectorBits(manager.tags[i].position) == VectorBits(before[i].position) &&
                        VectorBits(manager.tags[i].forward) == VectorBits(before[i].forward);
                }
                if (selected >= 0) {
                    const sa::TagPositionQuery resolve = [&](std::int32_t id) -> const sa::Vector3& { return positions.at(id); };
                    const auto& position = manager.GetTagPos(selected,resolve);
                    matches &= &position == &positions.at(before[selected].hostId) && VectorBits(position) == expectedPosition;
                }
            } else { throw std::runtime_error("Unknown tag fixture record"); }
            if (!input || !matches) {
                std::cerr << "Tag operations mismatch at record " << records << " (" << tag << ")\n";
                return 1;
            }
        }
        if (!input.eof() || percentCases < 12000 || modelCases != 65596 || atomicCases != 3072 || descriptorCases != 1024) {
            throw std::runtime_error("Incomplete tag operations fixture");
        }
        std::cout << percentCases << " percentages; " << modelCases << " model flags; " << atomicCases
                  << " atomics; " << descriptorCases << " descriptor/restart/position cases; 0 mismatches\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
