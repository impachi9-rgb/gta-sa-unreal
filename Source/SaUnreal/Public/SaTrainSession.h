#pragma once

#include "CoreMinimal.h"

#include "SaVehicleContent.h"
#include "Train.h"

class ASaVehicle;
struct FSaVehicleData;

// A carriage of sa::Trains and the actor that draws it.
struct FSaTrainCar
{
    sa::Train* Train{};
    TWeakObjectPtr<ASaVehicle> Actor;
};

// The level's trains (SaBootstrapTrains.cpp, docs/notes/trains.ru.md): CTrain's tracks and
// carriages, the carriage models read from content/vehicles and one actor per carriage.
struct FSaTrainState
{
    sa::Trains Core;
    FString ContentRoot;
    TSharedPtr<FSaVehicleData> VehicleData;
    TMap<int32, TSharedPtr<FSaVehicleModel>> Models;
    TSet<int32> MissingModels;
    TArray<FSaTrainCar> Cars;
    sa::Train* Engine{};     // the -SaTrainAt train's first carriage
    bool bRandomTrains{};    // -SaRandomTrains: CTrain::DoTrainGenerationAndRemoval runs
    bool bDerailLogged{};
    float CityUnlocked{};    // -SaCitiesUnlocked=: CStats::GetStatValue(181), 0 in a new game
    double Travelled{};      // metres the engine moved (smoke log)
    int32 LogSteps{};        // steps since the engine's last log line
};
