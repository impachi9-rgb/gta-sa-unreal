// Original executable fixtures: tools/prepare_ik_chain_manager_oracle.py.
#include "IkChainManager.h"
#include "OracleFixture.h"
#include <array>

namespace {
using Words = std::vector<std::int64_t>;
void Header(Words& out, const sa::IkChainList& list) {
    out.insert(out.end(), {list.first, list.last, list.count});
}
Words Snapshot(const sa::IkChainManagerState& state) {
    Words out;
    Header(out, state.active); Header(out, state.free);
    for (const auto& link : state.links) out.insert(out.end(), {link.previous, link.next});
    for (const auto& entry : state.payload) {
        out.insert(out.end(), {entry.nodeCount, entry.arrayResource, entry.nodes.has_value()});
        for (int j = 0; j < 4; ++j)
            out.push_back(entry.nodes && j < entry.nodeCount ? entry.nodes->at(j) : -1);
    }
    return out;
}
Words Snapshot(const sa::BoneNodeManager& bones) {
    Words out{bones.first, bones.last, bones.available};
    for (const auto& link : bones.links) out.insert(out.end(), {link.previous, link.next});
    return out;
}
class Services final : public sa::IkLookAtServices {
    void RegisterReference(sa::IkLookAtEntity&) override {}
    void CleanUpReference(sa::IkLookAtEntity&) override {}
    sa::IkChain* AddChain(const sa::IkLookAtChainRequest&) override { return nullptr; }
    void RemoveChain(sa::IkChain&) override {}
    void ClampLimits(sa::IkChain&, std::int32_t, bool, bool, bool, bool) override {}
    void UpdateEntity(sa::IkChain&, sa::IkLookAtEntity) override {}
    void UpdateOffset(sa::IkChain&, std::int32_t, const sa::Vector3&) override {}
    void UpdateTarget(sa::IkChain&, bool) override {}
};
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        sa::oracle::Mismatches report("ik_chain_manager");
        std::array<bool, 3> operations{};
        bool acceptance = false, offset = false;
        for (const auto& record : sa::oracle::ReadFixture(argv[1])) {
            report.Case();
            std::size_t cursor = 0;
            auto read = [&] { return record.I32(cursor++); };
            auto check = [&](const Words& actual, const char* field) {
                for (auto value : actual) report.Check(record, field, record.At(cursor++), value);
            };
            if (record.tag == "P") {
                const int op = read();
                if (op < 0 || op > 2) throw std::runtime_error("invalid pool operation");
                operations[op] = true;
                sa::IkChainManagerState state;
                state.active = {read(), read(), read()};
                state.free = {read(), read(), read()};
                for (auto& link : state.links) link = {read(), read()};
                for (auto& entry : state.payload) {
                    entry.nodeCount = read(); entry.arrayResource = read();
                    const bool present = read() != 0;
                    if (present) entry.nodes.emplace();
                    for (int j = 0; j < 4; ++j) {
                        const int node = read();
                        if (present && j < entry.nodeCount) entry.nodes->push_back(node);
                    }
                    if (entry.nodeCount > 4) throw std::runtime_error("fixture node count exceeds snapshot");
                }
                sa::BoneNodeManager bones;
                bones.first = read(); bones.last = read(); bones.available = read();
                for (auto& link : bones.links) link = {read(), read()};
                Words trace;
                auto release = [&](std::int32_t chain, std::uint32_t resource) {
                    trace.insert(trace.end(), {chain, resource});
                    Header(trace, state.active); Header(trace, state.free);
                    trace.insert(trace.end(), {bones.first, bones.last, bones.available,
                        state.payload[chain].nodeCount, state.payload[chain].nodes.has_value()});
                };
                int result = -1;
                if (op == 0) result = sa::InitializeIkChainManager(state);
                else if (op == 1) sa::ExitIkChainManager(state, bones, release);
                else sa::ResetIkChainManager(state, bones, release);
                report.Check(record, "result", record.At(cursor++), result);
                check(Snapshot(state), "pool state"); check(Snapshot(bones), "bone state");
                report.Check(record, "release words", record.At(cursor++), trace.size());
                check(trace, "release observation");
            } else if (record.tag == "A") {
                acceptance = true;
                sa::IkAcceptanceInputs input;
                input.hasRwMatrix = record.At(0) != 0;
                input.alive = record.At(1) != 0; input.onScreen = record.At(2) != 0;
                input.cameraMode = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(record.U32(3)));
                input.pedPosition = {record.F32(7), record.F32(8), record.F32(9)};
                input.cameraPosition = {record.F32(10), record.F32(11), record.F32(12)};
                report.Check(record, "acceptance", record.At(13), sa::CanAcceptIk(input, record.F32(6)));
                cursor = 14;
            } else if (record.tag == "O") {
                offset = true;
                Services services;
                sa::IkLookAtInfo info;
                info.offset = {record.F32(2), record.F32(3), record.F32(4)};
                sa::IkLookAtTask task(services, info, 0);
                sa::Vector3 output{record.F32(5), record.F32(6), record.F32(7)};
                output = sa::GetIkLookAtOffset(record.At(0) && record.At(1) ? &task : nullptr);
                report.CheckFloat(record, "offset x", record.At(8), output.x);
                report.CheckFloat(record, "offset y", record.At(9), output.y);
                report.CheckFloat(record, "offset z", record.At(10), output.z);
                cursor = 11;
            } else { report.Unknown(record); continue; }
            if (cursor != record.values.size()) throw std::runtime_error("unexpected fixture length");
        }
        if (!operations[0] || !operations[1] || !operations[2] || !acceptance || !offset)
            throw std::runtime_error("missing function coverage");
        return report.Finish();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "ik_chain_manager: %s\n", error.what());
        return 1;
    }
}
