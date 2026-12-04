#include "SaVehicle.h"

#include "SaBootstrapGameMode.h"

#include "Engine/World.h"

void ASaVehicle::OwnOccupant(AActor* Occupant)
{
    if (!Occupant) return;
    Occupant->SetOwner(this);
    OccupantActors.Add(Occupant);
}

void ASaVehicle::EndPlay(const EEndPlayReason::Type Reason)
{
    // Actors owned by another actor are not destroyed automatically by Unreal.
    for (const auto& Occupant : OccupantActors)
        if (AActor* Actor = Occupant.Get()) Actor->Destroy();
    OccupantActors.Reset();
    // ~CPlane, ~CHeli, ~CBoat before the base's (SaVehicleAirSea.cpp).
    ReleaseAirSeaParts();
    // ~CVehicle: its audio entity and the lists that name it go with it (bug 270).
    if (UWorld* OwnWorld = GetWorld())
    {
        if (ASaBootstrapGameMode* Mode = OwnWorld->GetAuthGameMode<ASaBootstrapGameMode>())
        {
            Mode->VehicleEndPlay(this);
        }
    }
    Super::EndPlay(Reason);
}
