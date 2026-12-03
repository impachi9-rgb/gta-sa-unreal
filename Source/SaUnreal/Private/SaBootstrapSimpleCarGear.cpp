// cTransmission::CalculateGearForSimpleCar (0x6D0530) over the core's CalculateSimpleCarGear
// (VehicleCheckTransmission.h, proven by tests/vehicle_check_transmission_comparison.cpp) for a
// traffic car on rails: CAutomobile::ProcessAI's STATUS_SIMPLE branch (0x6B521F, after
// CCarCtrl::UpdateCarOnRails) passes CAutoPilot::m_fActualSpeed / 50. The gear is what the car's
// engine sound reads (CAEVehicleAudioEntity, sa::AudioVehicle), so traffic on rails changes gear
// as it speeds up and slows down instead of holding its first gear.
// docs/notes/core-host-usage.ru.md, docs/notes/vehicle-check-transmission.ru.md.
//
// -SaNoSimpleCarGear keeps the gear as it was (the port before this file); -SaSimpleCarGearLog
// logs the first 40 gear changes.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaVehicle.h"

#include "VehicleCheckTransmission.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaSimpleCarGear, Log, All);

void ASaBootstrapGameMode::StepSimpleCarGear(FTrafficCar& Entry, ASaVehicle& Car)
{
    if (SaRunParam(TEXT("SaNoSimpleCarGear")))
    {
        return;
    }
    sa::VehiclePhysicsState& State = Car.Physics();
    sa::Transmission& Gears = State.handling.transmission;
    // The record index the exe reads (m_aGears[m_nCurrentGear]); a gear outside the six records
    // never comes from the handling (numberOfGears <= 5), so it would be a host error.
    if (State.currentGear >= Gears.gears.size())
    {
        return;
    }
    const std::uint8_t Before = State.currentGear;
    sa::CalculateSimpleCarGear(Gears, Entry.Pilot.speed / 50.0f, State.currentGear);
    static TSaPerRun<int32> Logged(0);
    if (State.currentGear != Before && Logged.Get() < 40 && SaRunParam(TEXT("SaSimpleCarGearLog")))
    {
        ++Logged.Get();
        UE_LOG(LogSaSimpleCarGear, Display, TEXT("Simple car gear: car %d (model %d) gear %d -> %d at actual speed %.2f."),
            Entry.Id, Entry.Model, static_cast<int32>(Before), static_cast<int32>(State.currentGear), Entry.Pilot.speed);
    }
}
