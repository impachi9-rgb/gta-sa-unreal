#pragma once

// The world half of the ped attractor population (bug 290): which entities of the streamed world
// CWorld::FindObjectsInRange (0x564A20) hands CPopulation::GeneratePedsAtAttractors, and a
// measure of how the ambient peds spread around the player. docs/notes/ped-attractors.ru.md.

#include "Population.h"
#include "SaCoreExport.h"
#include "WorldStreaming.h"

#include <cstdint>
#include <span>
#include <vector>

namespace sa {

// CWorld::FindObjectsInRange(centre, radius, 3D, maxCount, buildings, -, -, objects, -) over
// WorldStreaming: the 50 m sectors from floor((c - r) x 0.02 + 60) to floor((c + r) x 0.02 + 60),
// y outer, x inner, each index clamped to 0..119; per sector the building list head first, then
// the objects (FUN_00563500 per list: each entity once per call, its matrix position within the
// radius, (dy^2 + dz^2) + dx^2 < r^2), at most maxCount. The port's CObjects are the sector's
// dummies (CPopulation::ManageDummy turns every dummy within 80 m into one, so inside the
// population's radii they are objects); the exe keeps them in the 16 x 16 repeat sector lists in
// the order they became objects, which the port cannot know: they come in their dummy list order.
SA_CORE_API void FindAttractorEntitiesInRange(const WorldStreaming& world, const Vector3& centre, float radius,
                                              std::int32_t maxCount, std::vector<std::int32_t>& out,
                                              std::vector<bool>* isObject = nullptr);

// How the ambient peds stand around a point, for bug 290's measurement: the peds within radius
// in 2D, how many on each side of the line through the centre along `forward` (left: the cross
// product forward x offset is positive), how many 5 x 5 m cells they occupy, the mean distance to
// the nearest other ped and how many stand at an attractor.
struct PopulationSpread {
    std::int32_t peds{}, left{}, right{}, cells{}, atAttractors{};
    float meanNearest{};
};
SA_CORE_API PopulationSpread MeasurePopulationSpread(std::span<const PopulationPed> peds, const Vector3& centre,
                                                     const Vector3& forward, float radius);

}
