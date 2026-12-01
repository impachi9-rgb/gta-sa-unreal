// The vehicle odd jobs in the game (docs/notes/odd-jobs.ru.md): the host answers of the core's
// ScriptOddJobs. Peds and cars are the scripts' own (FScriptEntities); the player's car is the
// bootstrap vehicle, known to the scripts when a script made it (PlayerCar). Zones are the
// streamed world's CTheZones, the script fires go to the game's CFireManager. What the host has
// no system for stays the core's neutral default, which logs it once.
#include "SaScriptOddJobs.h"

#include "SaBootstrapGameMode.h"
#include "SaScriptEntities.h"
#include "SaScriptWorld.h"
#include "SaVehicle.h"

#include "ScriptVm.h"

#include <algorithm>

DEFINE_LOG_CATEGORY_STATIC(LogSaOddJobs, Log, All);

FSaOddJobs::FSaOddJobs(ASaBootstrapGameMode& InMode, FScriptEntities& InEntities) : Mode(InMode), Entities(InEntities)
{
}

void FSaOddJobs::Step(sa::scm::ScriptVm* InVm)
{
    Vm = InVm;
    if (zones == nullptr && Mode.Streamed)
    {
        zones = &Mode.Streamed->PopZones;
    }
    sa::FireWorld* GameWorld = nullptr;
    if (sa::FireManager* GameFires = Mode.GameFireManager(GameWorld))
    {
        fires = GameFires;
        fireWorld = GameWorld;
    }
    if (Vm == nullptr)
    {
        return;
    }
    sa::scm::ScriptVm* const Scripts = Vm;
    timer.ProcessForDisplay({[Scripts](std::uint32_t Var) { return Scripts->GetGlobal(Var); },
                                [Scripts](std::uint32_t Var, std::int32_t Value) { Scripts->SetGlobal(Var, Value); }},
        true);
    // The HUD does not draw the clock and the counters yet (CHud's timer part is not ported):
    // the clock is logged every ten seconds instead.
    if (timer.clock.enabled)
    {
        const std::int32_t Seconds = Vm->GetGlobal(timer.clock.varId) / 1000;
        if (LastClockSeconds < 0 || Seconds / 10 != LastClockSeconds / 10)
        {
            UE_LOG(LogSaOddJobs, Display, TEXT("Odd jobs: clock %hs %hs (not drawn)."), timer.clock.label.data(),
                timer.clock.text.data());
        }
        LastClockSeconds = Seconds;
    }
    else
    {
        LastClockSeconds = -1;
    }
}

ASaVehicle* FSaOddJobs::Actor(std::int32_t Car) const
{
    const FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
    return Found ? Found->Actor : nullptr;
}

std::int32_t FSaOddJobs::PlayerCar() const
{
    if (!Mode.PlayerInVehicle || !Mode.Vehicle)
    {
        return -1;
    }
    for (const TPair<std::int32_t, FScriptEntities::FCar>& Pair : Entities.Cars)
    {
        if (Pair.Value.Actor == Mode.Vehicle.Get())
        {
            return Pair.Key;
        }
    }
    return -1;
}

// A script car's entity in the game's fire world; script peds have none there yet, so a fire on
// one burns at its position (START_CHAR_FIRE then has no target).
std::int32_t FSaOddJobs::FireEntity(std::int32_t Handle, bool bVehicle)
{
    if (!bVehicle)
    {
        Unimplemented("OddJobs", "START_CHAR_FIRE on a script ped (no fire entity: a fire at its position)");
        return -1;
    }
    return Mode.FireEntityOfVehicle(Actor(Handle));
}

// CWorld::FindGroundZForCoord (0x569660) of the streamed collision.
float FSaOddJobs::GetGroundZForCoord(float X, float Y)
{
    return Mode.Collision.FindGroundZForCoord(X, Y);
}

int FSaOddJobs::GetCharModel(std::int32_t Ped)
{
    if (Ped == FSaScriptWorld::kPlayerPed)
    {
        return 0;
    }
    const FScriptEntities::FPed* Found = Entities.Peds.Find(Ped);
    return Found ? Found->Model : 0;
}

int FSaOddJobs::GetCarModel(std::int32_t Car)
{
    const FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
    return Found ? Found->Model : -1;
}

// CTheScripts::IsVehicleStopped (0x4861F0): m_fMovingSpeed <= 0.01 * min(step, old step).
bool FSaOddJobs::IsCarStopped(std::int32_t Car)
{
    const ASaVehicle* Auto = Actor(Car);
    if (Auto == nullptr)
    {
        return false;
    }
    // The scripts' steps (FSaScriptHost's, scaled with sim-rate like the scripts' own).
    if (Vm == nullptr)
    {
        return false;
    }
    return sa::scm::IsVehicleStopped(Auto->Physics().movingSpeed, Vm->Host().timeStep(), Vm->Host().oldTimeStep());
}

// The script peds in the car's passenger seats (an ambient passenger of a traffic car is not
// counted: the host keeps no passengers for cars the scripts did not fill).
int FSaOddJobs::GetNumberOfPassengers(std::int32_t Car)
{
    int Count = 0;
    for (const TPair<std::int32_t, FScriptEntities::FPed>& Pair : Entities.Peds)
    {
        Count += Pair.Value.Alive && Pair.Value.Car == Car && Pair.Value.Seat >= 0 ? 1 : 0;
    }
    return Count;
}

bool FSaOddJobs::IsPassengerSeatFree(std::int32_t Car, int Seat)
{
    return Seat >= 0 && GetCharInPassengerSeat(Car, Seat) == -1;
}

std::int32_t FSaOddJobs::GetCharInPassengerSeat(std::int32_t Car, int Seat)
{
    for (const TPair<std::int32_t, FScriptEntities::FPed>& Pair : Entities.Peds)
    {
        if (Pair.Value.Alive && Pair.Value.Car == Car && Pair.Value.Seat == Seat)
        {
            return Pair.Key;
        }
    }
    return -1;
}

bool FSaOddJobs::GetCarAxes(std::int32_t Car, sa::scm::Vec3& Right, sa::scm::Vec3& Forward, sa::scm::Vec3& Up)
{
    const ASaVehicle* Auto = Actor(Car);
    if (Auto == nullptr)
    {
        return false;
    }
    const sa::Matrix& M = Auto->Physics().matrix;
    Right = {M.right.x, M.right.y, M.right.z};
    Forward = {M.forward.x, M.forward.y, M.forward.z};
    Up = {M.up.x, M.up.y, M.up.z};
    return true;
}

// IS_CHAR_SITTING_IN_ANY_CAR (0x48A102): bInVehicle and the simplest task drives (709) or does a
// drive-by (1022). A script ped is sitting once the host has put it in a seat.
bool FSaOddJobs::IsCharSittingInAnyCar(std::int32_t Ped)
{
    if (Ped == FSaScriptWorld::kPlayerPed)
    {
        return Mode.PlayerInVehicle;
    }
    const FScriptEntities::FPed* Found = Entities.Peds.Find(Ped);
    return Found && Found->Alive && Found->Car != -1;
}

// IS_CHAR_IN_WATER (0x48B365): CPhysical bIsInWater (+0x40 bit 8) of the player's ped; the
// script peds are not simulated in water here, so they are dry.
bool FSaOddJobs::IsCharInWater(std::int32_t Ped)
{
    if (Ped == FSaScriptWorld::kPlayerPed)
    {
        return (Mode.PedPhysics.physicalFlags & sa::PedPhysicalFlag::kSubmergedInWater) != 0;
    }
    return false;
}

// IS_CAR_ON_FIRE (0x48AF33): its CFire, a burning automobile engine (status 225 and above) or
// m_fHealth below 250. The engine status is the health's here.
bool FSaOddJobs::IsCarOnFire(std::int32_t Car)
{
    const FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
    if (Found == nullptr)
    {
        return false;
    }
    if (Found->Health < 250.0f)
    {
        return true;
    }
    for (const sa::Fire& F : fires->fires)
    {
        if (F.Active() && F.entityOnFire != -1 && F.entityOnFire == FireEntity(Car, true))
        {
            return true;
        }
    }
    return false;
}

// CAR_WANDER_RANDOMLY (0x467C83): mission CRUISE unless the car crashes and burns (57, 58), the
// cruise speed at least 1, m_nTimeToStartMission now. CCarCtrl::JoinCarWithRoadSystem is the
// car-AI host's (SaBootstrapCarMission.cpp) when it next steers the car.
void FSaOddJobs::CarWanderRandomly(std::int32_t Car)
{
    FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
    if (Found == nullptr)
    {
        return;
    }
    if (Found->Pilot.mission != 57 && Found->Pilot.mission != 58)
    {
        Found->Pilot.mission = 1;
    }
    Found->Pilot.cruiseSpeed = std::max<std::uint8_t>(Found->Pilot.cruiseSpeed, 1);
    Found->Pilot.timeToStartMission = Mode.Timer.State().timeInMilliseconds;
    Unimplemented("OddJobs", "CAR_WANDER_RANDOMLY: CCarCtrl::JoinCarWithRoadSystem and the engine switch");
}

// SET_CAR_CRUISE_SPEED (0x467E05): (uint8) _ftol(speed), then at most m_MaxFlatVelocity * 60.
void FSaOddJobs::SetCruiseSpeed(std::int32_t Car, float Speed)
{
    FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
    if (Found == nullptr)
    {
        return;
    }
    const std::uint8_t Cruise = static_cast<std::uint8_t>(static_cast<std::int32_t>(Speed));
    float Limit = 255.0f;
    if (Found->Actor)
    {
        Limit = Found->Actor->Handling().transmission.maxFlatVelocity * 60.0f;
    }
    const float Cruised = static_cast<float>(Cruise);
    Found->Pilot.cruiseSpeed = static_cast<std::uint8_t>(static_cast<std::int32_t>(Cruised < Limit ? Cruised : Limit));
}

void FSaOddJobs::SetDrivingStyle(std::int32_t Car, std::uint8_t Style)
{
    if (FScriptEntities::FCar* Found = Entities.Cars.Find(Car))
    {
        Found->Pilot.drivingStyle = static_cast<sa::DrivingStyle>(Style);
    }
}

// CAutoPilot::SetCarMission: not over crash-and-burn (57, 58); m_nTimeToStartMission now.
void FSaOddJobs::SetCarMission(std::int32_t Car, std::uint8_t Mission)
{
    FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
    if (Found == nullptr)
    {
        return;
    }
    if (Found->Pilot.mission != 57 && Found->Pilot.mission != 58)
    {
        Found->Pilot.mission = Mission;
    }
    Found->Pilot.timeToStartMission = Mode.Timer.State().timeInMilliseconds;
}

void FSaOddJobs::SetTempAction(std::int32_t Car, std::uint8_t Action, std::uint32_t UntilMs)
{
    if (FScriptEntities::FCar* Found = Entities.Cars.Find(Car))
    {
        Found->Pilot.tempAction = Action;
        Found->Pilot.tempActionTime = UntilMs;
    }
}

// CAutomobile::SetTaxiLight (0x6A3740): the taxi light is not drawn yet; the state is ignored.
void FSaOddJobs::SetTaxiLight(std::int32_t, bool)
{
    Unimplemented("OddJobs", "SET_TAXI_LIGHTS (the taxi light is not drawn)");
}
