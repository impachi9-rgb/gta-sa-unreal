#pragma once

// The vehicle odd jobs in the game (docs/notes/odd-jobs.ru.md): the host side of the core's
// ScriptOddJobs over the script entities (FScriptEntities), the player's car, the streamed
// world's zones and the game's CFireManager (SaBootstrapExplosions.cpp). FSaScriptWorld owns it.
#include "CoreMinimal.h"

#include "ScriptWorldOddJobs.h"

#include <cstdint>

class ASaBootstrapGameMode;
class ASaVehicle;
struct FScriptEntities;

class FSaOddJobs final : public sa::scm::ScriptOddJobs
{
public:
    FSaOddJobs(ASaBootstrapGameMode& InMode, FScriptEntities& InEntities);

    // Once a simulation step (FSaScriptWorld::Step, after the scripts): the zones and the fire
    // manager of the streamed world once they exist, then the timer's ProcessForDisplay
    // (Game::Render2dStuff's, here once a step: the HUD does not draw the clock yet, it is logged).
    // COnscreenTimer::Process itself runs in FSaScriptHost::Process right after the scripts.
    void Step(sa::scm::ScriptVm* Vm);

    std::int32_t FireEntity(std::int32_t Handle, bool bVehicle) override;

    float GetGroundZForCoord(float X, float Y) override;
    int GetCharModel(std::int32_t Ped) override;
    int GetCarModel(std::int32_t Car) override;
    bool IsCarStopped(std::int32_t Car) override;
    int GetNumberOfPassengers(std::int32_t Car) override;
    bool IsPassengerSeatFree(std::int32_t Car, int Seat) override;
    std::int32_t GetCharInPassengerSeat(std::int32_t Car, int Seat) override;
    bool GetCarAxes(std::int32_t Car, sa::scm::Vec3& Right, sa::scm::Vec3& Forward, sa::scm::Vec3& Up) override;
    bool IsCharSittingInAnyCar(std::int32_t Ped) override;
    bool IsCharInWater(std::int32_t Ped) override;
    bool IsCarOnFire(std::int32_t Car) override;
    void CarWanderRandomly(std::int32_t Car) override;
    void SetCruiseSpeed(std::int32_t Car, float Speed) override;
    void SetDrivingStyle(std::int32_t Car, std::uint8_t Style) override;
    void SetCarMission(std::int32_t Car, std::uint8_t Mission) override;
    void SetTempAction(std::int32_t Car, std::uint8_t Action, std::uint32_t UntilMs) override;
    void SetTaxiLight(std::int32_t Car, bool bOn) override;

private:
    ASaVehicle* Actor(std::int32_t Car) const;
    std::int32_t PlayerCar() const;

    ASaBootstrapGameMode& Mode;
    FScriptEntities& Entities;
    std::int32_t LastClockSeconds{-1};
    sa::scm::ScriptVm* Vm{}; // the scripts' VM, from Step
};
