// Trains over the level (docs/notes/trains.ru.md): sa::Trains (CTrain) moves the carriages
// along data/Paths/tracks*.dat on the 30 Hz step; each carriage is an ASaVehicle of a train
// model that draws between the last two steps like the other vehicles.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include "SaVehicle.h"

#include <cmath>
#include <string>

DEFINE_LOG_CATEGORY_STATIC(LogSaTrains, Log, All);

namespace
{
const TCHAR* TrainModelName(int32 Model)
{
    switch (Model)
    {
    case sa::kModelTram: return TEXT("tram");
    case sa::kModelFreight: return TEXT("freight");
    case sa::kModelStreak: return TEXT("streak");
    case sa::kModelFreightFlat: return TEXT("freiflat");
    case sa::kModelStreakCarriage: return TEXT("streakc");
    default: return nullptr;
    }
}

// The carriage model, read on first use (the exe streams it; the host reads it at once).
TSharedPtr<FSaVehicleModel> TrainModel(FSaTrainState& State, int32 Model)
{
    if (const TSharedPtr<FSaVehicleModel>* Found = State.Models.Find(Model))
    {
        return *Found;
    }
    const TCHAR* Name = TrainModelName(Model);
    if (!Name || State.MissingModels.Contains(Model))
    {
        return nullptr;
    }
    TSharedPtr<FSaVehicleModel> Read = MakeShared<FSaVehicleModel>();
    FString Error;
    if (!SaLoadVehicleModel(FPaths::Combine(State.ContentRoot, TEXT("vehicles"), FString(Name) + TEXT(".glb")), *Read, Error))
    {
        UE_LOG(LogSaTrains, Warning, TEXT("Trains: model %d: %s"), Model, *Error);
        State.MissingModels.Add(Model);
        return nullptr;
    }
    SaDecodeVehicleTextures(*Read);
    SaPrepareVehicleMeshes(*Read);
    State.Models.Add(Model, Read);
    return Read;
}
}

void ASaBootstrapGameMode::LoadTrains()
{
    const TCHAR* CommandLine = SaCommandLine();
    FString ContentRoot;
    if (!FParse::Value(CommandLine, TEXT("SaContentRoot="), ContentRoot))
    {
        return;
    }
    TUniquePtr<FSaTrainState> State = MakeUnique<FSaTrainState>();
    std::array<std::string, sa::Trains::kTracks> Files;
    for (int32 I = 0; I < sa::Trains::kTracks; ++I)
    {
        TArray<uint8> Bytes;
        const FString Path = FPaths::Combine(ContentRoot, TEXT("data/Paths"), UTF8_TO_TCHAR(sa::Trains::kTrackFiles[I]));
        if (!FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent))
        {
            UE_LOG(LogSaTrains, Warning, TEXT("Trains: %s is missing; no trains."), *Path);
            return;
        }
        Files[I].assign(reinterpret_cast<const char*>(Bytes.GetData()), static_cast<size_t>(Bytes.Num()));
    }
    State->Core.InitTrains(Files);
    State->ContentRoot = ContentRoot;
    State->VehicleData = MakeShared<FSaVehicleData>();
    FString Error;
    if (!State->VehicleData->Load(ContentRoot, Error))
    {
        UE_LOG(LogSaTrains, Warning, TEXT("Trains: %s; no trains."), *Error);
        return;
    }
    State->bRandomTrains = FParse::Param(CommandLine, TEXT("SaRandomTrains"));
    FParse::Value(CommandLine, TEXT("SaCitiesUnlocked="), State->CityUnlocked);
    Trains = MoveTemp(State);
    UE_LOG(LogSaTrains, Display, TEXT("Trains: tracks of %d, %d, %d and %d nodes (%.0f, %.0f, %.0f, %.0f m)."),
        static_cast<int32>(Trains->Core.tracks[0].nodes.size()), static_cast<int32>(Trains->Core.tracks[1].nodes.size()),
        static_cast<int32>(Trains->Core.tracks[2].nodes.size()), static_cast<int32>(Trains->Core.tracks[3].nodes.size()),
        Trains->Core.tracks[0].totalLength, Trains->Core.tracks[1].totalLength, Trains->Core.tracks[2].totalLength,
        Trains->Core.tracks[3].totalLength);

    // -SaTrainAt=track,distance[,type[,clockwise[,cruise]]]: a train of CTrain's type table (0 the
    // freight engine with four wagons, 1 the streak with two carriages) whose engine stands that
    // far along the track (metres), driven by CTrain's AI at the cruise speed.
    FString At;
    if (!FParse::Value(CommandLine, TEXT("SaTrainAt="), At, false))
    {
        return;
    }
    TArray<FString> Parts;
    At.ParseIntoArray(Parts, TEXT(","));
    if (Parts.Num() < 2)
    {
        UE_LOG(LogSaTrains, Error, TEXT("-SaTrainAt needs track,distance."));
        return;
    }
    const int32 Track = FMath::Clamp(FCString::Atoi(*Parts[0]), 0, sa::Trains::kTracks - 1);
    const float Distance = FCString::Atof(*Parts[1]);
    const uint32 Type = Parts.Num() > 2 ? static_cast<uint32>(FCString::Atoi(*Parts[2])) & 15u : 0u;
    const bool Clockwise = Parts.Num() > 3 && FCString::Atoi(*Parts[3]) != 0;
    const int32 Cruise = Parts.Num() > 4 ? FMath::Clamp(FCString::Atoi(*Parts[4]), 0, 255) : 20;
    const sa::TrainTrack& Path = Trains->Core.tracks[Track];
    if (Path.nodes.empty())
    {
        return;
    }
    // The node whose segment holds the distance.
    int32 Node = 0;
    for (int32 I = 0; I < static_cast<int32>(Path.nodes.size()); ++I)
    {
        if (static_cast<float>(Path.nodes[I].distance) / 3.f <= Distance)
        {
            Node = I;
        }
    }
    sa::TrainWorld World = TrainWorld();
    sa::Train* Engine = nullptr;
    // A mission train: the random trains' removal leaves it alone and it passes the stations.
    Trains->Core.CreateMissionTrain({}, Clockwise, Type, &Engine, nullptr, Node, Track, false, World);
    if (!Engine)
    {
        return;
    }
    for (sa::Train* Car = Engine; Car; Car = Car->next)
    {
        Car->flags |= sa::train_flags::kMissionTrain;
        Car->flags &= static_cast<std::uint8_t>(~sa::train_flags::kStopsAtStations);
    }
    Engine->railDistance = Distance;
    sa::Trains::SetTrainSpeed(*Engine, 0.f);
    Engine->cruiseSpeed = static_cast<std::uint8_t>(Cruise);
    for (sa::Train* Car = Engine; Car; Car = Car->next)
    {
        Trains->Core.ProcessControl(*Car, World);
    }
    Trains->Engine = Engine;
    for (FSaTrainCar& Entry : Trains->Cars)
    {
        if (ASaVehicle* Actor = Entry.Actor.Get())
        {
            Actor->Physics().matrix = Entry.Train->matrix;
            Actor->UpdateVisual();
        }
    }
    UE_LOG(LogSaTrains, Display, TEXT("Train of type %u on track %d at %.1f m (%.2f, %.2f, %.2f), %d carriages, cruise %d."), Type,
        Track, Distance, Engine->matrix.position.x, Engine->matrix.position.y, Engine->matrix.position.z,
        static_cast<int32>(sa::Trains::FindNumCarriagesPulled(*Engine)) + 1, Cruise);

    // Without -SaVehicle the engine is the player's vehicle: the car code's door, seat, camera
    // and enter/leave tasks run on it (F at its door, W/S for CTrain's gas and brake), and
    // -SaDrive starts in its seat.
    ASaVehicle* EngineActor = nullptr;
    for (const FSaTrainCar& Entry : Trains->Cars)
    {
        EngineActor = Entry.Train == Engine ? Entry.Actor.Get() : EngineActor;
    }
    if (Vehicle || !EngineActor)
    {
        return;
    }
    Vehicle = EngineActor;
    VehicleSession = MakeUnique<FSaVehicleSession>();
    VehicleSession->RecordingCar.physics = &Vehicle->Physics();
    Vehicle->PhysicsWorld()->objects = PedPhysicsWorld.Get();
    PlayerInVehicle = FParse::Param(CommandLine, TEXT("SaDrive"));
    if (PlayerInVehicle && PedPhysicsWorld)
    {
        PedPhysicsWorld->RemovePed();
    }
    if (PlayerInVehicle && PedActor)
    {
        VehicleSession->CarTask = ESaCarTask::Driving;
        StartVehicleSitting(1000.f);
    }
}

sa::TrainWorld ASaBootstrapGameMode::TrainWorld()
{
    const sa::TimerState& Time = Timer.State();
    sa::TrainWorld World;
    World.timeStep = Time.timeStep;
    World.timeMs = Time.timeInMilliseconds;
    World.previousTimeMs = Time.previousTimeInMilliseconds;
    World.dnBalance = DNBalance;
    World.cityUnlocked = Trains->CityUnlocked;
    World.cameraPosition = StepCameraPosition(nullptr);
    World.playerPosition = PedActor && !PlayerInVehicle ? PedPhysics.matrix.position
        : Vehicle ? Vehicle->Physics().matrix.position : World.cameraPosition;
    World.weatherRegion = static_cast<std::int16_t>(GameWeather.State().weatherRegion);
    World.verticalLine = [this](const sa::Vector3& From, float ToZ, std::uint8_t& Lighting)
    {
        sa::ColPoint Point;
        std::int32_t Entity = -1;
        if (!Collision.ProcessVerticalLine(From, ToZ, Point, Entity))
        {
            return false;
        }
        Lighting = Point.lightingB;
        return true;
    };
    World.rand = [this] { return Random.Next(); };
    World.tunnelAttributes = [this](const sa::Vector3& Point)
    {
        return static_cast<std::uint32_t>(Zones.FindTunnelAttributesForCoors(Point));
    };
    World.modelLoaded = [this](std::int32_t Model) { return Trains->Models.Contains(Model); };
    World.requestModel = [this](std::int32_t Model) { TrainModel(*Trains, Model); };
    World.modelInfo = [this](std::int32_t Model)
    {
        sa::TrainModelInfo Info;
        if (const TSharedPtr<FSaVehicleModel> Read = TrainModel(*Trains, Model))
        {
            Info.boundMinY = Read->Setup.collision.boxMin.y;
            Info.boundMaxY = Read->Setup.collision.boxMax.y;
            Info.boundMinZ = Read->Setup.collision.boxMin.z;
            const int Id = sa::HandlingDataMgr::GetHandlingId(TCHAR_TO_UTF8(*Read->HandlingName));
            if (const sa::VehicleHandling* Handling =
                    Id >= 0 ? Trains->VehicleData->Handlings.GetVehiclePointer(static_cast<unsigned>(Id)) : nullptr)
            {
                Info.suspensionLowerLimit = Handling->suspensionLowerLimit;
            }
        }
        return Info;
    };
    World.created = [this](sa::Train& Train)
    {
        FSaTrainCar& Entry = Trains->Cars.AddDefaulted_GetRef();
        Entry.Train = &Train;
        const TSharedPtr<FSaVehicleModel> Model = TrainModel(*Trains, Train.modelId);
        ASaVehicle* Actor = Model ? GetWorld()->SpawnActor<ASaVehicle>() : nullptr;
        if (!Actor)
        {
            return;
        }
        FString Error;
        if (!Actor->Spawn(*Trains->VehicleData, Model, Train.matrix.position, 0.f, Collision, GtaOrigin, -1, Error))
        {
            UE_LOG(LogSaTrains, Warning, TEXT("Trains: model %d: %s"), Train.modelId, *Error);
            Actor->Destroy();
            return;
        }
        Actor->Physics().matrix = Train.matrix;
        Actor->UpdateVisual();
        Entry.Actor = Actor;
    };
    World.removing = [this](sa::Train& Train)
    {
        for (int32 Index = Trains->Cars.Num() - 1; Index >= 0; --Index)
        {
            if (Trains->Cars[Index].Train != &Train)
            {
                continue;
            }
            if (ASaVehicle* Actor = Trains->Cars[Index].Actor.Get(); Actor && Actor != Vehicle)
            {
                Actor->Destroy();
            }
            Trains->Cars.RemoveAt(Index);
        }
        if (Trains->Engine == &Train)
        {
            Trains->Engine = nullptr;
        }
    };
    return World;
}

void ASaBootstrapGameMode::StepTrains()
{
    if (!Trains)
    {
        return;
    }
    sa::TrainWorld World = TrainWorld();
    // The player drives the engine that is their vehicle: CPad::GetAccelerate / GetBrake of the
    // keyboard (W and S, a full deflection).
    sa::Train* Driven = nullptr;
    for (const FSaTrainCar& Entry : Trains->Cars)
    {
        if (Vehicle && Entry.Actor.Get() == Vehicle)
        {
            const bool Driving = PlayerInVehicle && VehicleSession &&
                (VehicleSession->CarTask == ESaCarTask::Driving || !PedActor);
            Entry.Train->status = Driving ? 0 : 4;
            Driven = Driving ? Entry.Train : nullptr;
            World.playerVehicle = PlayerInVehicle ? Entry.Train : nullptr;
        }
    }
    if (Driven)
    {
        // CPad::GetAccelerate / GetBrake in layout 0: the driving actions' cross and square.
        World.accelerate = StepPadState.buttonCross;
        World.brake = StepPadState.buttonSquare;
    }
    // CGame::Process: CTrain::DoTrainGenerationAndRemoval, then CWorld::Process over the pool.
    if (Trains->bRandomTrains)
    {
        Trains->Core.DoTrainGenerationAndRemoval(World);
    }
    const sa::Vector3 Before = Trains->Engine ? Trains->Engine->matrix.position : sa::Vector3{};
    for (const auto& Train : Trains->Core.pool)
    {
        Trains->Core.ProcessControl(*Train, World);
        if (Train->derailedThisStep && !Trains->bDerailLogged)
        {
            Trains->bDerailLogged = true;
            UE_LOG(LogSaTrains, Display, TEXT("Train derailed at %.1f, %.1f, %.1f (its free physics is not ported: it stays there)."),
                Train->matrix.position.x, Train->matrix.position.y, Train->matrix.position.z);
        }
    }
    if (Trains->Engine)
    {
        const sa::Vector3& After = Trains->Engine->matrix.position;
        Trains->Travelled += std::sqrt((After.x - Before.x) * (After.x - Before.x) + (After.y - Before.y) * (After.y - Before.y));
        if (++Trains->LogSteps >= 150)
        {
            Trains->LogSteps = 0;
            UE_LOG(LogSaTrains, Display, TEXT("Train: engine at %.1f, %.1f, %.1f, rail %.1f m, speed %.3f, travelled %.1f m."), After.x,
                After.y, After.z, Trains->Engine->railDistance, Trains->Engine->speed, Trains->Travelled);
        }
    }
    // CVehicle::PreRender: the frames DrawTrains draws between, lit by the track's brightness.
    const sa::FrameLights Frame = sa::SetLightsWithTimeOfDayColour(TimeCycle, CoronasLightsMult(), GameWeather.State().lightningFlash);
    for (const FSaTrainCar& Entry : Trains->Cars)
    {
        ASaVehicle* Actor = Entry.Actor.Get();
        if (!Actor)
        {
            continue;
        }
        sa::VehiclePhysicsState& State = Actor->Physics();
        State.matrix = Entry.Train->matrix;
        State.moveSpeed = Entry.Train->moveSpeed;
        State.turnSpeed = Entry.Train->turnSpeed;
        State.contactSurfaceBrightness = Entry.Train->contactBrightness;
        LightVehicle(*Actor, Frame);
        if (Actor != Vehicle)
        {
            Actor->SnapshotVisual(); // UpdateVehicle snapshots the player's
        }
    }
}

void ASaBootstrapGameMode::DrawTrains(float Alpha)
{
    if (!Trains)
    {
        return;
    }
    for (const FSaTrainCar& Entry : Trains->Cars)
    {
        if (ASaVehicle* Actor = Entry.Actor.Get(); Actor && Actor != Vehicle)
        {
            Actor->DrawVisual(Alpha);
        }
    }
}
