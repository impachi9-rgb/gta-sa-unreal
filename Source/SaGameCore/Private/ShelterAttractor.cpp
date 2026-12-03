#include "ShelterAttractor.h"
#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>

// Adapted from Almamu/gtasa-pc-matching, src/Game/Peds/PedAttractor.cpp,
// revision 56dc8a66628fdc55817d1a0b57ecf75c76db7af8 (GPL-3.0).
// Original x87 rounding is confirmed by the executable oracle; see the note.
namespace sa {
namespace {
float RandomFraction(CrtRandom& random) {
    return static_cast<float>(random.Next()) * std::bit_cast<float>(0x38000100u);
}
}
// CPedShelterAttractor::ComputeAttractHeading, 0x5E9690.
float ShelterAttractHeading(CrtRandom& random) {
    return RandomFraction(random) * std::bit_cast<float>(0x40C90FDBu);
}
// CPedShelterAttractor::GetDisplacement, 0x5EF420.
const Vector3& ShelterDisplacement(ShelterDisplacements& pool, std::int32_t slot, CrtRandom& random) {
    if (pool.points.empty()) {
        for (std::int32_t index = 0; index < 5; ++index) {
            Vector3 candidate;
            bool degenerate;
            do {
                degenerate = false;
                const float theta = ShelterAttractHeading(random);
                const float radius = RandomFraction(random) * 2.f;
                candidate = {static_cast<float>(std::cos(static_cast<double>(theta)) * static_cast<double>(radius)),
                             static_cast<float>(std::sin(static_cast<double>(theta)) * static_cast<double>(radius)), 0.f};
                for (const auto& previous : pool.points) {
                    const float dx = previous.x - candidate.x;
                    const float dy = previous.y - candidate.y;
                    const float zSquared = previous.z * previous.z;
                    const float yzSquared = zSquared + dy * dy;
                    if (yzSquared + dx * dx < 1.f) { degenerate = true; break; }
                }
            } while (degenerate);
            pool.points.push_back(candidate);
        }
    }
    assert(slot >= 0 && static_cast<std::size_t>(slot) < pool.points.size());
    return pool.points[slot];
}
// CPedShelterAttractor::ComputeAttractPos, 0x5EFC40.
void ShelterAttractPosition(const ShelterAttractor& shelter, ShelterDisplacements& pool, std::int32_t slot,
    Vector3& output, CrtRandom& random) {
    if (shelter.hasEffect) {
        const auto& delta = ShelterDisplacement(pool, slot, random);
        output = {delta.x + shelter.position.x, delta.y + shelter.position.y, delta.z + shelter.position.z};
    }
}
// CPedShelterAttractor::BroadcastDeparture, 0x5EF570.
bool ShelterBroadcastDeparture(ShelterAttractor& shelter, ShelterDisplacements& pool, std::uint32_t leaving,
    CrtRandom& random, const ShelterDepartureServices& services) {
    const auto arrived = std::find(shelter.arrived.begin(), shelter.arrived.end(), leaving);
    if (arrived == shelter.arrived.end()) return false;
    const auto pair = std::find_if(shelter.pairs.begin(), shelter.pairs.end(),
        [leaving](const auto& value) { return value.ped == leaving; });
    if (pair != shelter.pairs.end()) shelter.pairs.erase(pair);
    shelter.arrived.erase(arrived);
    for (auto ped : shelter.attracted) {
        assert(shelter.hasEffect);
        const auto slot = static_cast<std::int32_t>(shelter.arrived.size());
        Vector3 position{};
        ShelterAttractPosition(shelter, pool, slot, position, random);
        const float heading = ShelterAttractHeading(random);
        const auto task = services.allocateTask();
        if (task) services.initializeTask(*task, {position, heading, shelter.achieveQueueTime, slot, 4});
        services.assignTask(ped, task);
    }
    return true;
}
}
