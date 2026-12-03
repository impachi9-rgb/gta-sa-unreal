#pragma once

#include "Weather.h"
#include <functional>
#include <optional>
#include <vector>

namespace sa {
// One pool shared by the host's shelters, replacing the original static vector.
struct ShelterDisplacements { std::vector<Vector3> points; };
struct ShelterTaskPair {
    std::uint32_t ped{}, task{};
    std::int32_t slot{}, matchId{};
    std::uint32_t status{};
};
struct ShelterAttractor {
    bool hasEffect{true};
    Vector3 position{};
    float achieveQueueTime{};
    std::vector<std::uint32_t> attracted, arrived;
    std::vector<ShelterTaskPair> pairs;
};
struct ShelterTaskRequest {
    Vector3 position;
    float heading{}, time{};
    std::int32_t slot{}, moveState{4};
};
struct ShelterDepartureServices {
    std::function<std::optional<std::uint32_t>()> allocateTask;
    std::function<void(std::uint32_t, const ShelterTaskRequest&)> initializeTask;
    // Implements the base SetTaskForPed, including ownership and pair updates.
    // It may change pairs, but must not invalidate attracted or arrived.
    std::function<void(std::uint32_t ped, std::optional<std::uint32_t> task)> assignTask;
};
// An empty pool is initialized to five separated points. A nonempty pool is
// reused unchanged; slot must index it. RNG is the original 15-bit CRT stream.
SA_CORE_API const Vector3& ShelterDisplacement(ShelterDisplacements&, std::int32_t slot, CrtRandom&);
SA_CORE_API float ShelterAttractHeading(CrtRandom&);
// Without an effect, output and the displacement pool/RNG are left untouched.
SA_CORE_API void ShelterAttractPosition(const ShelterAttractor&, ShelterDisplacements&, std::int32_t slot,
    Vector3& output, CrtRandom&);
// A successful departure with attracted peds requires an effect and an in-range
// arrived count after removal. Services must be set and must not throw.
SA_CORE_API bool ShelterBroadcastDeparture(ShelterAttractor&, ShelterDisplacements&, std::uint32_t leaving,
    CrtRandom&, const ShelterDepartureServices&);
}
