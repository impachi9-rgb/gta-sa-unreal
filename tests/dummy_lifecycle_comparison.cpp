#include "DummyLifecycle.h"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Row {
    std::istringstream input;
    explicit Row(const std::string& line) : input(line) {}
    std::int64_t Read() {
        std::int64_t value{};
        if (!(input >> value)) throw std::runtime_error("incomplete fixture");
        return value;
    }
    void Check(std::int64_t actual) {
        const auto expected = Read();
        if (expected != actual) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(actual));
    }
};
std::optional<std::uint32_t> Handle(std::int64_t value) {
    return value == 0 ? std::nullopt : std::optional<std::uint32_t>(static_cast<std::uint32_t>(value));
}
sa::DummyEntityState ReadEntity(Row& row) {
    sa::DummyEntityState state;
    state.flags = static_cast<std::uint32_t>(row.Read());
    state.typeStatus = static_cast<std::uint8_t>(row.Read());
    state.model = static_cast<std::int16_t>(row.Read());
    state.hasMatrix = row.Read() != 0;
    state.renderObject = Handle(row.Read());
    state.ipl = static_cast<std::uint8_t>(row.Read());
    state.area = static_cast<std::uint8_t>(row.Read());
    state.referenceChain = Handle(row.Read());
    return state;
}
std::vector<std::int64_t> Values(const sa::DummyEntityState& state) {
    return {state.flags, state.typeStatus, state.model, state.hasMatrix, state.renderObject.value_or(0),
            state.ipl, state.area, state.referenceChain.value_or(0)};
}
void CheckEntity(Row& row, const sa::DummyEntityState& state) {
    for (auto value : Values(state)) row.Check(value);
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::string line;
    std::size_t cases = 0;
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            const auto base = ReadEntity(row), initialDummy = ReadEntity(row), initialSource = ReadEntity(row);
            const bool attachSuccess = row.Read() != 0, flipMatrix = row.Read() != 0;
            const auto detachXor = static_cast<std::uint32_t>(row.Read());
            const auto afterIpl = static_cast<std::uint8_t>(row.Read());
            const auto afterArea = static_cast<std::uint8_t>(row.Read());
            const auto afterRef = Handle(row.Read()), afterModelRender = Handle(row.Read());
            const bool copyFlags = row.Read() != 0;
            const auto size = static_cast<std::int32_t>(row.Read());
            const auto slot = static_cast<std::int32_t>(row.Read());
            const bool isNull = row.Read() != 0;
            row.Check(sa::IsDummySlotValid(isNull ? std::nullopt : std::optional<std::int32_t>(slot), size));
            for (int mode = 0; mode < 4; ++mode) {
                auto dummy = initialDummy, source = initialSource;
                std::vector<std::int64_t> events;
                const auto emit = [&](std::int64_t kind, std::initializer_list<std::int64_t> extra) {
                    events.push_back(kind);
                    events.insert(events.end(), extra);
                    for (auto value : Values(dummy)) events.push_back(value);
                    for (auto value : Values(source)) events.push_back(value);
                };
                sa::DummyLifecycleServices services;
                services.initializeEntity = [&](auto& state) {
                    if (&state != &dummy) throw std::runtime_error("wrong base constructor target");
                    emit(1, {});
                    state = base;
                };
                services.setModel = [&](auto& state, std::int32_t model) {
                    emit(2, {model});
                    state.model = static_cast<std::int16_t>(model);
                    state.flags ^= 0x10000u;
                    source.renderObject = afterModelRender;
                };
                services.attachRender = [&](auto& state, auto render, bool attach) {
                    emit(3, {render.value_or(0), attach});
                    state.flags ^= 0x4000u;
                    state.hasMatrix = state.hasMatrix != flipMatrix;
                    state.renderObject = attachSuccess ? render : std::nullopt;
                };
                services.detachRender = [&](auto& state) {
                    if (&state != &source) throw std::runtime_error("wrong detach target");
                    emit(4, {});
                    state.flags ^= detachXor;
                    state.renderObject.reset();
                    state.ipl = afterIpl;
                    state.area = afterArea;
                    state.referenceChain = afterRef;
                };
                const auto copy = [&](std::int64_t kind, auto& state, std::uint32_t render) {
                    if (state.renderObject != render) throw std::runtime_error("wrong frame source");
                    emit(kind, {render});
                    state.flags ^= 0x80000u;
                };
                services.copyMatrix = [&](auto& state, auto render) { copy(5, state, render); };
                services.copySimpleTransform = [&](auto& state, auto render) { copy(6, state, render); };
                services.registerIpl = [&](std::uint8_t index, auto& state) {
                    emit(7, {index});
                    state.flags ^= 0x100000u;
                };
                services.iplCopiesFlags = [&](std::uint8_t index) {
                    if (index != afterIpl) throw std::runtime_error("stale IPL lookup");
                    return copyFlags;
                };
                switch (mode) {
                case 0: sa::InitializeDummy(dummy, services); break;
                case 1: sa::InitializeDummyObject(dummy, services); break;
                case 2: sa::CreateDummyFromObject(dummy, source, services); break;
                case 3: sa::UpdateDummyFromObject(dummy, source, services); break;
                }
                CheckEntity(row, dummy);
                CheckEntity(row, source);
                row.Check(static_cast<std::int64_t>(events.size()));
                for (auto value : events) row.Check(value);
            }
            std::int64_t extra;
            if (row.input >> extra) return 2;
            ++cases;
        }
    } catch (const std::exception& error) {
        std::cerr << "dummy lifecycle mismatch case " << cases << ": " << error.what() << '\n';
        return 1;
    }
    if (cases != 1024) return 2;
    std::cout << "dummy lifecycle comparison: 1024 scenarios, 4096 lifecycle calls, 1024 pool checks, 0 mismatches\n";
}
