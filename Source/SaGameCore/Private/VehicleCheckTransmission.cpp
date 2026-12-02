#include "VehicleCheckTransmission.h"
#include <algorithm>
#include <cassert>

// Adapted with executable corrections from gta-reversed/gta-reversed:
// source/game_sa/UpsideDownCarCheck.cpp and cTransmission.cpp.
// The pinned revision and differences are recorded in docs/notes/vehicle-check-transmission.ru.md.
namespace sa {
// CUpsideDownCarCheck::AddCarToCheck, 0x4638D0 -> 0x156BBB0: first free slot only.
void AddUpsideDownCar(UpsideDownCarTimers& timers, std::int32_t handle) {
    for (auto& car : timers) {
        if (car.handle < 0) {
            car = {handle, 0};
            return;
        }
    }
}
// CUpsideDownCarCheck::RemoveCarFromCheck, 0x463910 -> 0x156FA20: all matches.
void RemoveUpsideDownCar(UpsideDownCarTimers& timers, std::int32_t handle) {
    for (auto& car : timers) if (car.handle == handle) car = {-1, 0};
}
// CUpsideDownCarCheck::HasCarBeenUpsideDownForAWhile, 0x463940 -> 0x1562870.
bool HasCarBeenUpsideDown(const UpsideDownCarTimers& timers, std::int32_t handle) {
    for (const auto& car : timers) if (car.handle == handle) return car.elapsed > 2000u;
    return false;
}
// CUpsideDownCarCheck::UpdateTimers, 0x4655E0. No special-case skip for handle zero.
void UpdateUpsideDownCarTimers(UpsideDownCarTimers& timers, float timeStep, const ResolveUpsideDownCar& resolve) {
    const float seconds = timeStep * .02f;
    const float milliseconds = seconds * 1000.f;
    const auto delta = static_cast<std::uint32_t>(static_cast<std::int64_t>(milliseconds));
    for (auto& car : timers) {
        const auto upsideDown = resolve(car.handle);
        if (!upsideDown) car = {-1, 0};
        else if (*upsideDown) car.elapsed += delta;
        else car.elapsed = 0;
    }
}
// cTransmission::CalculateGearForSimpleCar, 0x6D0530.
void CalculateSimpleCarGear(Transmission& transmission, float speed, std::uint8_t& currentGear) {
    assert(currentGear < transmission.gears.size());
    transmission.velocity = speed;
    const auto& gear = transmission.gears[currentGear];
    if (speed > gear.changeUpVelocity) {
        currentGear = static_cast<std::uint8_t>(std::min<std::int32_t>(currentGear + 1, transmission.numberOfGears));
    } else if (speed < gear.changeDownVelocity && currentGear != 0) {
        --currentGear;
    }
}
// cTransmission::DisplayGearRatios, 0x6D0590: printf is replaced by a typed host logger.
void DisplayTransmissionGearRatios(const Transmission& transmission, float conversion, const TransmissionGearLogger& log) {
    const float reciprocal = 1.f / conversion;
    for (std::int32_t index = 0; index < 6; ++index) {
        const auto& gear = transmission.gears[index];
        log(index, reciprocal * gear.maxVelocity, reciprocal * gear.changeUpVelocity,
            reciprocal * gear.changeDownVelocity);
    }
}
}
