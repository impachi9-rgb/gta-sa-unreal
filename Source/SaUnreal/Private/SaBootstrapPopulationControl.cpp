// What the scripts and the cutscenes do to the ambient population (docs/notes/population-control.ru.md):
// CLEAR_AREA (0x0395, CWorld::ClearExcitingStuffFromArea 0x56A0D0) and CLEAR_AREA_OF_CARS (0x03BA,
// CWorld::ClearCarsFromArea 0x566610) over the ambient peds and the traffic. The densities and
// the road switches are set by the script world (SaScriptWorld.cpp) and read by the population
// and traffic updates.
#include "SaBootstrapGameMode.h"

#include "SaAudio.h"
#include "SaVehicle.h"

#include "CarCtrl.h"
#include "Population.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaPopulationControl, Log, All);

int32 ASaBootstrapGameMode::ClearTrafficCars(TFunctionRef<bool(const sa::Vector3&)> InArea)
{
    if (!Streamed)
    {
        return 0;
    }
    int32 Cleared = 0;
    for (int32 Index = Streamed->TrafficCars.Num() - 1; Index >= 0; --Index)
    {
        FTrafficCar& Entry = Streamed->TrafficCars[Index];
        ASaVehicle* Car = Entry.Actor.Get();
        // CVehicle::CanBeDeleted: not with the player in it. The traffic has no locked cars
        // (bIsLocked) and no mission cars; those are the scripts' and stay.
        if (!Car || Car == Vehicle || !InArea(Car->Physics().matrix.position))
        {
            continue;
        }
        // The driver and the passengers go through CPopulation::RemovePed, then the vehicle.
        if (Audio)
        {
            Audio->RemoveVehicle(Entry.AudioKey);
        }
        RemoveTrafficCrew(Entry);
        if (sa::PopulationModel* Info = Streamed->PopGroups.Model(Entry.Model))
        {
            --Info->references;
        }
        Car->Destroy();
        Streamed->TrafficCars.RemoveAtSwap(Index);
        --Streamed->Cars.numRandomCars;
        ++Cleared;
    }
    return Cleared;
}

void ASaBootstrapGameMode::ScriptClearArea(const sa::Vector3& Centre, float Radius)
{
    if (!Streamed)
    {
        return;
    }
    // ClearExcitingStuffFromArea: the peds first (not the player, not the player's group's
    // followers: the ambient peds join no group in the port), then the vehicles. The ambient
    // peds' actors go with the population's next update (TakeRemoved).
    const int32 Peds = Streamed->PedPopulation.ClearArea(Centre, Radius, Streamed->PopGroups);
    const int32 Cars = ClearTrafficCars([&](const sa::Vector3& P) { return sa::IsInClearAreaRadius(P, Centre, Radius); });
    UE_LOG(LogSaPopulationControl, Display, TEXT("Scripts: CLEAR_AREA %.1f %.1f %.1f radius %.1f: %d peds, %d cars."),
        Centre.x, Centre.y, Centre.z, Radius, Peds, Cars);
    // Temporary objects, fires, explosions, projectiles, shadows and pickups of the area are
    // not cleared yet.
    static bool Logged = false;
    if (!Logged)
    {
        Logged = true;
        UE_LOG(LogSaPopulationControl, Warning,
            TEXT("Scripts: CLEAR_AREA clears peds and cars only; objects, fires, explosions, projectiles and pickups are not ported."));
    }
}

void ASaBootstrapGameMode::ScriptClearAreaOfCars(const sa::Vector3& Min, const sa::Vector3& Max)
{
    const int32 Cars = ClearTrafficCars([&](const sa::Vector3& P) { return sa::IsInClearCarsBox(P, Min, Max); });
    UE_LOG(LogSaPopulationControl, Display, TEXT("Scripts: CLEAR_AREA_OF_CARS %.1f %.1f %.1f - %.1f %.1f %.1f: %d cars."),
        Min.x, Min.y, Min.z, Max.x, Max.y, Max.z, Cars);
}

void ASaBootstrapGameMode::ReleaseScriptCar(ASaVehicle* Car)
{
    if (!Car)
    {
        return;
    }
    // CCarCtrl::RemoveFromInterestingVehicleList (0x423ED0) in CleanUpThisVehicle.
    VehiclesOfInterest.Remove(Car->GetUniqueID());
    RandomParkedCars.FindOrAdd(Car);
    UE_LOG(LogSaPopulationControl, Display, TEXT("Scripts: car %s is random now (CTheScripts::CleanUpThisVehicle); CCarCtrl may remove it."),
        *Car->Model().Name);
}

void ASaBootstrapGameMode::VehicleEndPlay(ASaVehicle* Car)
{
    if (Audio)
    {
        Audio->RemoveVehicle(Car);
    }
    VehiclesOfInterest.Remove(Car->GetUniqueID());
    RandomParkedCars.Remove(Car);
    // Nulled, not removed: the loops over the script cars may be destroying this one.
    for (TObjectPtr<ASaVehicle>& Script : ScriptCars)
    {
        if (Script == Car)
        {
            Script = nullptr;
        }
    }
}

void ASaBootstrapGameMode::StepParkedCars()
{
    const sa::TimerState& Time = Timer.State();
    // CPlayerPed::ProcessControl (0x60F5B0): the vehicle the player sits in.
    if (Vehicle && PlayerInVehicle)
    {
        VehiclesOfInterest.Register(Vehicle->GetUniqueID(), Time.timeInMilliseconds);
    }
    // CGame::Process (0x53C0B2), counted in 30 FPS frames like the rest of CCarCtrl here.
    if (Rate.Tick())
    {
        const float PlayerZ = PlayerInVehicle && Vehicle ? Vehicle->Physics().matrix.position.z : PedPhysics.matrix.position.z;
        VehiclesOfInterest.Prune(StepFrameCounter(), Time.timeInMilliseconds, PlayerZ);
    }
    if (!Audio)
    {
        return;
    }
    // Every vehicle's ProcessControl serves its CAEVehicleAudioEntity. The host steps no
    // parked script car, so a car that had an entity (the player's before he took another)
    // is served here as a vehicle without the player (STATUS_ABANDONED from SyncPedVehicles):
    // it leaves the player's engine and radio, and its loops follow its state instead of
    // keeping the last ones (bug 270).
    for (ASaVehicle* Car : ScriptCars)
    {
        if (!Car || Car == Vehicle.Get() || IsTrafficCar(Car) ||
            (ScriptWorld && (ScriptWorld->IsCarDrivenByAI(Car) || ScriptWorld->IsCarPlayingRecording(Car))))
        {
            continue;
        }
        Audio->ParkedVehicle(Car, Car->Physics(), Car->Handling().transmission, Car->GameStatus);
    }
}
