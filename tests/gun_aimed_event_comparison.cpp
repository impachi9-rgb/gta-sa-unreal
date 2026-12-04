#include "GunAimedEvent.h"
#include "OracleFixture.h"
#include <algorithm>
#include <unordered_map>

namespace {
using Words = std::vector<std::int64_t>;
class References final : public sa::GunAimedAtReferences {
public:
    Words trace;
    std::vector<std::uint32_t*> live;
    std::unordered_map<std::uint32_t*, std::int64_t> identities;
    void Register(std::uint32_t& entity) override {
        const auto id = static_cast<std::int64_t>(identities.size());
        if (!identities.emplace(&entity, id).second) throw std::runtime_error("duplicate reference");
        trace.insert(trace.end(), {1, id, entity});
        live.push_back(&entity);
    }
    void CleanUp(std::uint32_t& entity) override {
        trace.insert(trace.end(), {2, identities.at(&entity), entity});
        const auto found = std::find(live.begin(), live.end(), &entity);
        if (found == live.end()) throw std::runtime_error("missing reference");
        live.erase(found);
    }
    void Resolve() {
        for (auto* entity : live) *entity = 0;
        live.clear();
    }
};
Words Snapshot(const sa::GunAimedAtEvent* event) {
    if (!event) return Words(6, -999);
    const auto& r = event->response();
    return {r.timeActive, r.valid, r.witnessedFirstHand, r.taskId, r.facialTaskId, event->GetSourceEntity()};
}
Words Queries(const sa::GunAimedAtEvent* event, std::int32_t sourceType, std::int32_t victimType) {
    if (!event) return Words(4, -999);
    const auto before = Snapshot(event);
    Words out{event->GetEventType(), event->GetLifeTime(), event->GetSourceEntity(), event->IsCriminalEvent(sourceType)};
    event->ReportCriminalEvent(sourceType, victimType);
    if (Snapshot(event) != before) throw std::runtime_error("report changed event state");
    return out;
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        sa::oracle::Mismatches report("gun_aimed_event");
        for (const auto& record : sa::oracle::ReadFixture(argv[1])) {
            if (record.tag != "E") { report.Unknown(record); continue; }
            report.Case();
            References references;
            auto event = std::make_unique<sa::GunAimedAtEvent>(references, record.At(1) ? record.U32(0) : 0);
            std::size_t cursor = 12;
            auto check = [&](const Words& values, const char* name) {
                for (auto actual : values) report.Check(record, name, record.At(cursor++), actual);
            };
            auto count = [&] { check({static_cast<std::int64_t>(references.live.size())}, "live references"); };
            check(Snapshot(event.get()), "constructed"); count();
            event->response() = {record.I32(7), static_cast<std::uint8_t>(record.U32(8)),
                static_cast<std::uint8_t>(record.U32(9)), static_cast<std::int16_t>(record.I32(10)),
                static_cast<std::int16_t>(record.I32(11))};
            const int phase = record.I32(5);
            if (phase == 1) references.Resolve();
            check(Snapshot(event.get()), "before clone"); count();
            auto clone = event->CloneEditable([&](sa::GunAimedAtReferences& registry, std::uint32_t source) {
                references.trace.push_back(3);
                return record.At(4) ? std::unique_ptr<sa::GunAimedAtEvent>{} :
                    std::make_unique<sa::GunAimedAtEvent>(registry, source);
            });
            check({clone != nullptr}, "clone allocated");
            check(Snapshot(event.get()), "original after clone"); check(Snapshot(clone.get()), "clone"); count();
            check(Queries(event.get(), record.I32(2), record.I32(3)), "queries");
            check(Queries(clone.get(), record.I32(2), record.I32(3)), "clone queries");
            if (phase == 2) references.Resolve();
            check(Snapshot(event.get()), "resolved original"); check(Snapshot(clone.get()), "resolved clone"); count();
            if (record.At(6)) { event.reset(); count(); clone.reset(); count(); }
            else { clone.reset(); count(); event.reset(); count(); }
            check({8 - static_cast<std::int64_t>(references.live.size())}, "free reference slots");
            const auto expectedTraceSize = record.At(cursor++);
            if (expectedTraceSize < 0) throw std::runtime_error("negative trace length");
            report.Check(record, "trace length", expectedTraceSize, references.trace.size());
            for (std::size_t i = 0; i < static_cast<std::size_t>(expectedTraceSize); ++i)
                report.Check(record, "reference trace", record.At(cursor++),
                    i < references.trace.size() ? references.trace[i] : -999);
            if (cursor != record.values.size()) throw std::runtime_error("unexpected fixture length");
        }
        return report.Finish();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "gun_aimed_event: %s\n", error.what()); return 1;
    }
}
