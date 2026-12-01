#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Components/PoseableMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TrafficOccupants.h"
#include "CopPed.h"
#include "PoliceCars.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaTrafficOccupants, Log, All);

void ASaBootstrapGameMode::RequestTrafficPed(int32 Model)
{
    if (Streamed->PedMeshes.Contains(Model) || Streamed->PedMeshReads.Contains(Model)) return;
    if (const FSoftObjectPath* Path = Streamed->PedMeshPaths.Find(Model))
    {
        Streamed->PedMeshReads.Add(Model,
            Streamed->PedLoader.RequestAsyncLoad(*Path, FStreamableDelegate()));
        StartPedSkinRead(Model);
        if (auto* Info = Streamed->PopGroups.Model(Model)) Info->streamingState = 2;
    }
    else if (!Streamed->MissingTrafficPeds.Contains(Model))
    {
        Streamed->MissingTrafficPeds.Add(Model);
        UE_LOG(LogSaTrafficOccupants, Error,
            TEXT("Traffic occupant model %d is not cooked; its seat stays invisible."), Model);
    }
}

void ASaBootstrapGameMode::CreateTrafficCrew(FTrafficCar& Entry, int32 Rating)
{
    ASaVehicle* Car = Entry.Actor.Get();
    if (!Car) return;
    if (Rating == 13 || Rating == 24)
    {
        // A police car (0x431EE2): CCarAI::AddPoliceCarOccupants instead of the civilian crew;
        // each cop is CPopulation::AddPedInCar's cop of the model (0x613A00) as CCopPed makes it.
        const sa::police::PoliceCarOccupants Cops =
            sa::police::AddPoliceCarOccupants(Entry.Model, PlayerWantedLevel(), false, false, Random);
        const std::uint32_t CopType = sa::cop::CopTypeForVehicleModel(Entry.Model);
        const std::uint32_t Level = static_cast<std::uint32_t>(Streamed->PopZones.State().currentLevel);
        std::int32_t DefaultCop = sa::cop::GetDefaultCopModel(Level, [this](std::int32_t Model)
            { return Streamed->PedMeshes.Contains(Model); });
        if (DefaultCop < 0)
        {
            // No cop model is resident: the exe would make the cop with model -1. The port asks
            // for the level's cop and lets the crew appear once it is streamed (logged).
            DefaultCop = sa::cop::kDefaultCopModels[Level < 5 ? Level : 1];
            UE_LOG(LogSaTrafficOccupants, Display, TEXT("Traffic police car %d: no cop model resident, requesting %d."),
                Entry.Id, DefaultCop);
        }
        const sa::cop::CopPedSetup Setup = sa::cop::CopPedForType(CopType, DefaultCop);
        const auto Cop = [&Setup](int32 Seat)
        {
            sa::InCarPed Ped;
            Ped.model = Setup.model;
            Ped.pedType = 6;
            Ped.seat = Seat;
            return Ped;
        };
        Entry.Crew = {};
        if (Cops.driver)
        {
            Entry.Crew.driver = Cop(-1);
        }
        for (int32 Seat = 0; Seat < Cops.passengers && Seat < 8; ++Seat)
        {
            Entry.Crew.passengers[Seat] = Cop(Seat);
        }
        UE_LOG(LogSaTrafficOccupants, Display, TEXT("Traffic police car %d model %d: cop type %u model %d, %d passengers, "
            "mission %d, cruise %d (CTaskComplexCopInCar is not ported)."), Entry.Id, Entry.Model, CopType, Setup.model,
            Cops.passengers, Entry.Pilot.mission, Entry.Pilot.cruiseSpeed);
        StepTrafficCrew(Entry, 0.f);
        return;
    }
    sa::TrafficOccupantInputs In;
    In.vehicleModel = Entry.Model;
    In.rating = Rating;
    const auto* Info = Streamed->PopGroups.Model(Entry.Model);
    In.vehicleClass = Info ? Info->vehicleClass : -1;
    In.currentLevel = static_cast<unsigned>(Streamed->PopZones.State().currentLevel);
    const auto Region = static_cast<int32>(GameWeather.State().weatherRegion);
    In.worldZone = Region == 2 ? 1u : Region == 3 ? 2u : 0u;
    In.civilian.loadedPeds = Streamed->PedSlots.pedsLoaded;
    // CCheat::IsZoneStreamingAllowed (0x407410) and the same eight theme flags read in
    // ChooseCivilianOccupationForVehicle (0x6132C4).
    In.civilian.zoneStreamingAllowed = Cheats && Cheats->ThemedPeds();
    In.themeCheat = In.civilian.zoneStreamingAllowed;
    In.civilian.currentArea = CurrArea;
    In.civilian.rain = GameWeather.State().rain;
    const auto& Model = Car->Model();
    int Doors = 0;
    for (const auto& Frame : Model.Frames)
        if (Frame.Kind == ESaVehicleFrameKind::Door) ++Doors;
    const auto Flags = Car->Handling().modelFlags;
    In.bus = (Flags & 2) != 0;
    In.tandemSeats = (Flags & 0x200) != 0;
    In.vanAnimationBlock = Model.AnimationBlock.Equals(TEXT("van"), ESearchCase::IgnoreCase);
    In.maxPassengers = sa::MaximumPassengers(Entry.Model, 0, Doors, In.tandemSeats, Model.BackSeat);
    Entry.Crew = Streamed->Occupants.SetUpDriverAndPassengersForVehicle(In,
        Streamed->PopCycleData, Streamed->PopZones, Streamed->PopGroups, Random);
    int32 Count = 0;
    if (Entry.Crew.driver) ++Count;
    for (const auto& Ped : Entry.Crew.passengers) if (Ped) ++Count;
    UE_LOG(LogSaTrafficOccupants, Display, TEXT("Traffic car %d model %d: driver %d, occupants %d, seats %d."),
        Entry.Id, Entry.Model, Entry.Crew.driver ? Entry.Crew.driver->model : -1, Count, In.maxPassengers);
    StepTrafficCrew(Entry, 0.f);
}

void ASaBootstrapGameMode::StepTrafficCrew(FTrafficCar& Entry, float Seconds)
{
    ASaVehicle* Car = Entry.Actor.Get();
    if (!Car) return;
    const auto Step = [&](const sa::InCarPed& Occupant)
    {
        const int32 Id = TrafficOccupantId(Entry.Id, Occupant.seat);
        const auto& Model = Car->Model();
        const sa::Matrix Pose = sa::PedPositionInCar(Car->Physics().matrix, Model.FrontSeat,
            Model.BackSeat, Occupant.seat, Model.AnimGroup);
        sa::PopulationPed Ped;
        Ped.id = Id;
        Ped.model = Occupant.model;
        Ped.pedType = Occupant.pedType;
        Ped.position = Pose.position;
        Ped.heading = std::atan2(-Pose.forward.x, Pose.forward.y);
        if (!Streamed->AmbientPeds.Contains(Id))
        {
            RequestTrafficPed(Occupant.model);
            const auto* Mesh = Streamed->PedMeshes.Find(Occupant.model);
            if (!Mesh) return;
            const sa::InCarAnimation InCar = OccupantInCarAnimation(*Car, Occupant.seat);
            const int32 Anim = InCar.id;
            AActor* Actor = SpawnAmbientPed(Ped, Mesh->Get(), Anim, true, InCar.group);
            if (!Actor) return;
            Car->OwnOccupant(Actor);
            auto& Ambient = *Streamed->AmbientPeds[Id];
            Ambient.InCarVehicle = Car;
            Ambient.InCarLocal = OccupantSeatTransform(*Car, Occupant.seat);
            UE_LOG(LogSaTrafficOccupants, Display, TEXT("Traffic ped %d model %d: car %d seat %d, anim %d."),
                Id, Occupant.model, Entry.Id, Occupant.seat, Anim);
            // CPed's CAEPedSpeechAudioEntity::Initialise (0x4E68D0) with the model's next voice.
            if (Audio)
            {
                if (sa::AudioPedVoice* Voice = Streamed->PedVoices.Find(Occupant.model))
                {
                    Audio->AddPedSpeech(Id, *Voice, Occupant.pedType, Ped.position);
                }
            }
        }
        StepAmbientPed(Ped, false, Seconds);
        if (Audio)
        {
            const FInCarOccupant* Shot = InCarOccupants.Find(Id);
            Audio->PedSpeechState(Id, Ped.position, !Shot || (!Shot->bDying && Shot->State.health > 0.f));
        }
        StepInCarDeath(Entry, Occupant.seat); // a shot dead occupant's CTaskComplexDieInCar
    };
    if (Entry.Crew.driver) Step(*Entry.Crew.driver);
    for (const auto& Ped : Entry.Crew.passengers) if (Ped) Step(*Ped);
}

void ASaBootstrapGameMode::RemoveTrafficCrew(FTrafficCar& Entry)
{
    const auto Remove = [&](int32 Seat)
    {
        const int32 Id = TrafficOccupantId(Entry.Id, Seat);
        const auto* Ped = Streamed->AmbientPeds.Find(Id);
        if (Ped && (*Ped)->Mesh.IsValid())
            if (AActor* Actor = (*Ped)->Mesh->GetOwner()) Actor->Destroy();
        RemoveAmbientPedPhysics(Id);
        Streamed->AmbientPeds.Remove(Id);
        InCarOccupants.Remove(Id);
        if (Audio)
        {
            Audio->RemovePedSpeech(Id); // CAEPedSpeechAudioEntity::Terminate in ~CPed
        }
    };
    Remove(-1);
    for (int32 Seat = 0; Seat < 8; ++Seat) Remove(Seat);
    sa::TrafficOccupants::Release(Entry.Crew, Streamed->PopGroups);
    Entry.Crew = {};
}

void ASaBootstrapGameMode::PlaceTrafficCrewCamera()
{
    const bool Passenger = FParse::Param(SaCommandLine(), TEXT("SaTrafficPassengerCamera"));
    if (!Passenger && !FParse::Param(SaCommandLine(), TEXT("SaTrafficCrewCamera"))) return;
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    APawn* Pawn = Player ? Player->GetPawn() : nullptr;
    if (!Pawn) return;
    for (const FTrafficCar& Entry : Streamed->TrafficCars)
    {
        const ASaVehicle* Car = Entry.Actor.Get();
        const auto& Ped = Passenger ? Entry.Crew.passengers[0] : Entry.Crew.driver;
        if (!Car || !Ped || !Streamed->AmbientPeds.Contains(TrafficOccupantId(Entry.Id, Passenger ? 0 : -1)))
            continue;
        const FTransform& Frame = Car->DrawnChassis();
        const FVector Position = Frame.TransformPosition(FVector(Passenger ? 350 : -350, -150, 120));
        const FVector Target = Frame.TransformPosition(FVector(Passenger ? 35 : -35, -10, 35));
        Pawn->SetActorLocation(Position);
        Player->SetControlRotation((Target - Position).Rotation());
        return;
    }
}
