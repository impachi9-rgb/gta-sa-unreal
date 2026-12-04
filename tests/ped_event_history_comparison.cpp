// Original executable fixture; see tools/prepare_ped_event_history_oracle.py and the Russian note.
#include "PedEventHistory.h"
#include "OracleFixture.h"
#include <array>
#include <bit>
#include <cstdio>
#include <exception>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        sa::oracle::Mismatches report("ped_event_history");
        for (const auto& r : sa::oracle::ReadFixture(argv[1])) {
            report.Case();
            const auto check = [&](const char* name, std::size_t index, auto actual) {
                report.Check(r, name, r.At(index), actual);
            };
            if (r.tag == "H") {
                sa::PedEventHistory history;
                std::array<std::optional<sa::PedHistoryEvent>*, 3> slots{
                    &history.temporary, &history.nonTemporary, &history.stored};
                for (std::size_t i = 0; i < slots.size(); ++i) {
                    const auto kind = r.I32(i);
                    if (kind >= 0) {
                        sa::PedHistoryEvent event;
                        event.type = r.I32(11 + 2 * kind);
                        event.priority = r.I32(12 + 2 * kind);
                        *slots[i] = event;
                    }
                }
                check("responding", 5, sa::IsRespondingToEvent(history, r.I32(3)));
                check("priority", 6, sa::CurrentEventPriority(history));
                const auto* current = sa::CurrentEvent(history);
                const std::int32_t selected = !current ? -1 : history.temporary && current == &*history.temporary ? 0 : 1;
                check("current", 7, selected);
                switch (r.I32(4)) {
                case 0: sa::ClearTemporaryEvent(history); break;
                case 1: sa::ClearNonTemporaryEvent(history); break;
                case 2: sa::ClearCurrentEvents(history); break;
                default: throw std::runtime_error("unknown clear operation");
                }
                for (std::size_t i = 0; i < slots.size(); ++i) check("remaining", 8 + i, slots[i]->has_value());
            } else if (r.tag == "A") {
                const std::optional<std::int32_t> task = r.I32(2) < 0 ? std::nullopt : std::optional{r.I32(3)};
                check("water affects", 4, sa::HitByWaterCannonAffectsPed(r.I32(1) != 0, task));
                check("health affects", 5, sa::HealthReallyLowAffectsPed(r.I32(1) != 0));
            } else if (r.tag == "C") {
                const sa::Vector3 position{r.F32(0), r.F32(1), r.F32(2)}, velocity{r.F32(3), r.F32(4), r.F32(5)};
                const auto air = sa::MakeInAirEvent();
                const auto water = sa::MakeHitByWaterCannonEvent(position, velocity);
                check("air time", 6, air.timeActive); check("air valid", 7, air.valid);
                check("water time", 8, water.base.timeActive); check("water valid", 9, water.base.valid);
                const std::array<float, 6> values{water.position.x, water.position.y, water.position.z,
                    water.velocity.x, water.velocity.y, water.velocity.z};
                for (std::size_t i = 0; i < values.size(); ++i) check("vector bits", 10 + i, std::bit_cast<std::uint32_t>(values[i]));
            } else if (r.tag == "L") {
                sa::HealthReallyLowEvent source;
                source.base = {r.I32(0), r.I32(1) != 0};
                source.witnessedFirstHand = r.I32(2) != 0;
                source.task = static_cast<std::int16_t>(r.I32(3));
                source.facialTask = static_cast<std::int16_t>(r.I32(4));
                const auto clone = sa::CloneHealthReallyLowEvent(source, r.I32(5) != 0);
                check("allocation", 6, clone.has_value());
                if (clone) {
                    check("clone time", 7, clone->base.timeActive); check("clone valid", 8, clone->base.valid);
                    check("clone witnessed", 9, clone->witnessedFirstHand);
                    check("clone task", 10, clone->task); check("clone facial", 11, clone->facialTask);
                }
                check("health type", 12, sa::HealthReallyLowEventType());
                check("health priority", 13, sa::HealthReallyLowEventPriority());
                check("health lifetime", 14, sa::HealthReallyLowEventLifeTime());
            } else {
                report.Unknown(r);
            }
        }
        return report.Finish();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "ped_event_history: %s\n", error.what());
        return 1;
    }
}
