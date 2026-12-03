#include "AccidentManager.h"

#include "PedPhysicsInternal.h"

#include <limits>

// Adapted from gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Core/accident.cpp. Original 1.0 US instructions define rounding and ordering.
namespace sa {
namespace {
bool IsFree(const Accident& accident, const AccidentPedQueries& peds) {
    return accident.injuredPed != -1 && !accident.beingDealtWith && !accident.healed &&
           !peds.inWater(accident.injuredPed);
}

double SquaredDistance(const Vector3& query, const Vector3& injured) {
    const auto round = pedphys::Round24;
    const double x = round(static_cast<double>(query.x) - injured.x);
    const double y = round(static_cast<double>(query.y) - injured.y);
    const double z = round(static_cast<double>(query.z) - injured.z);
    // 0x56CFFD..0x56D02E: (z*z + x*x) + y*y stays on the PC=24 stack until
    // comparison. Only an accepted candidate is stored as the float minimum.
    return round(round(round(z * z) + round(x * x)) + round(y * y));
}
}

// CAccidentManager::ReportAccident, 0x56CE80.
void AccidentManager::ReportAccident(std::int32_t ped, std::uint8_t createdBy, bool allowMedicsToRevive,
                                     const std::function<void(std::int32_t, std::int32_t)>& registerReference) {
    if (createdBy == 2 || !allowMedicsToRevive) { return; }
    std::int32_t freeSlot = -1;
    for (std::int32_t i = 0; i < kCapacity; ++i) {
        if (accidents[i].injuredPed == ped) { return; }
        if (accidents[i].injuredPed == -1 && freeSlot == -1) { freeSlot = i; }
    }
    if (freeSlot != -1) {
        accidents[freeSlot] = {ped, false, false};
        registerReference(freeSlot, ped);
    }
}

// CAccidentManager::GetNumberOfFreeAccidents, 0x56CEE0.
std::int32_t AccidentManager::GetNumberOfFreeAccidents(const AccidentPedQueries& peds) const {
    std::int32_t count{};
    for (const auto& accident : accidents) { count += IsFree(accident, peds); }
    return count;
}

// CAccidentManager::GetNearestFreeAccidentExceptThisOne, 0x56CF90.
std::int32_t AccidentManager::GetNearestFreeAccidentExceptThisOne(const Vector3& position, std::int32_t excluded,
                                                                bool mustHaveHead, const AccidentPedQueries& peds) const {
    std::int32_t nearest = -1;
    float minimum = std::numeric_limits<float>::max();
    for (std::int32_t i = 0; i < kCapacity; ++i) {
        const auto& accident = accidents[i];
        if (!IsFree(accident, peds)) { continue; }
        if (mustHaveHead && peds.headRemoved(accident.injuredPed)) { continue; }
        if (i == excluded) { continue; }
        const double distance = SquaredDistance(position, peds.position(accident.injuredPed));
        if (distance < minimum) { // Strict and ordered; compare before the float store.
            minimum = static_cast<float>(distance);
            nearest = i;
        }
    }
    return nearest;
}

// CAccidentManager::GetNearestFreeAccident, 0x56D050.
std::int32_t AccidentManager::GetNearestFreeAccident(const Vector3& position, bool mustHaveHead,
                                                   const AccidentPedQueries& peds) const {
    return GetNearestFreeAccidentExceptThisOne(position, -1, mustHaveHead, peds);
}

// CAccidentManager::GetInstance / GetAccidentManager, 0x56CF20.
AccidentManager* GetAccidentManager(AccidentManager*& current, const std::function<AccidentManager*()>& allocate) {
    if (!current) {
        current = allocate();
        if (current) { *current = AccidentManager{}; }
    }
    return current;
}
} // namespace sa
