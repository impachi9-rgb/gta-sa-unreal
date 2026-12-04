// Roadmap P7: the game mode's side of the streamed world (FSaWorldStreamer) and the
// cross-map fly route used for measurements.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaProfile.h"
#include "SaProfileSystems.h"
#include "Cheat.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

#include <algorithm>
#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaWorldStream, Log, All);

void ASaBootstrapGameMode::UpdateStreamedWorld(const sa::RendererInputs& Inputs, float TimecycleLodDistMult)
{
    const double Start = FPlatformTime::Seconds();
    Streamed->LastInputs = Inputs;
    Streamed->bHasInputs = true;
    if (!bStreamSceneLoaded)
    {
        // CGame::Initialise: CEntryExitManager::Init and the IPL enex lines, then
        // CStreaming::LoadScene at the start position.
        bStreamSceneLoaded = true;
        sa::StreamingUpdateInputs Update;
        Update.camera = Inputs.camera.Position();
        GtaCamera(&Update.cameraForward);
        Update.player = PedActor ? PedPhysics.matrix.position : Update.camera;
        Update.clockHours = Inputs.clockHours;
        Update.farClipPlane = Inputs.farClipPlane;
        Update.lodDistMultiplier = Inputs.lodDistMultiplier;
        Update.lowLodDistScale = Inputs.lowLodDistScale;
        Update.renderOutsideTunnels = Inputs.renderOutsideTunnels;
        // CGeneral::RandomBool(50): GetRandomNumberInRange(0, 100) < 50 on the CRT rand().
        Streamed->EntryExits.Init([this]() { return static_cast<int>(Random.Next() * (1.f / 32768.f) * 100.f) < 50; });
        int32 StartArea = 0;
        if (FParse::Value(SaCommandLine(), TEXT("SaArea="), StartArea))
        {
            CurrArea = static_cast<std::uint8_t>(StartArea);
        }
        Update.currArea = Update.playerArea = CurrArea;
        for (const auto& Def : Streamer->Streaming().EntryExits())
        {
            Streamed->EntryExits.AddOne(Def.data);
        }
        // CGame::Init2 -> CEntryExitManager::PostEntryExitsCreation (0x43F0A0).
        Streamed->EntryExits.PostEntryExitsCreation();
        // GenericLoad runs after CGame::Init2 in the executable: a game loaded before the world
        // was streamed in gets its entry-exit flags now.
        ApplyLoadedEntryExits();
        Streamer->LoadScene(Update);
        // Without the scripts nothing places the player after the world is streamed in: the ped
        // (and the car parked by -SaVehicle) were put on a ground that was not loaded yet and
        // fell under the map. The scene at the ped is loaded and both stand on its ground.
        if (PedActor && !ScriptWorld)
        {
            sa::StreamingUpdateInputs AtPed = Update;
            AtPed.camera = AtPed.player = PedPhysics.matrix.position;
            Streamer->Streaming().AddIplsNeededAtPosn(AtPed.player);
            Streamer->LoadScene(AtPed);
            ScriptTeleportPed({PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, -100.f}, true);
            // -SaPedAt's height above that ground (a fall, a drop into the sea) stays.
            PedPhysics.matrix.position.z += PedStartDrop;
            if (Vehicle)
            {
                sa::VehiclePhysicsState& State = Vehicle->Physics();
                bool Found = false;
                const float Ground = Collision.FindGroundZFor3DCoord(
                    {State.matrix.position.x, State.matrix.position.y, PedPhysics.matrix.position.z + 3.f}, &Found);
                if (Found)
                {
                    State.matrix.position.z = Ground - State.collision.boxMin.z;
                    Vehicle->UpdateVisual();
                }
            }
        }
        FString ContentRoot;
        if (FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot) &&
            !FParse::Param(SaCommandLine(), TEXT("SaNoPopulation")))
        {
            LoadPopulation(ContentRoot);
        }
        if (bCutsceneLoadScenePending)
        {
            bCutsceneLoadScenePending = false;
            CutsceneLoadScene();
        }
    }
    UpdateCutsceneScene();
    const double DrawStart = FPlatformTime::Seconds();
    CSV_SCOPED_TIMING_STAT(SaUnreal, WorldDraw);
    SA_SYSTEM_SCOPE(Streaming);
    Streamer->Draw(Inputs);
    CostMs[3] += (FPlatformTime::Seconds() - DrawStart) * 1000.0;
    DrawnEntities = Streamer->DrawnEntities();
    DrawnLods = Streamer->DrawnLods();
    FadingEntities = Streamer->FadingEntities();
    StreamFrameMsMax = FMath::Max(StreamFrameMsMax, (FPlatformTime::Seconds() - Start) * 1000.0);
}

void ASaBootstrapGameMode::StepStreamedWorld()
{
    if (!Streamer || !bStreamSceneLoaded || !Streamed->bHasInputs || Timer.State().userPause)
    {
        return;
    }
    const double Start = FPlatformTime::Seconds();
    const sa::RendererInputs& Inputs = Streamed->LastInputs;
    sa::StreamingUpdateInputs Update;
    Update.camera = StepCameraPosition(&Update.cameraForward);
    // TheCamera.CalculateGroundHeight(ENTITY_BB_BOTTOM) stands in as the collision ground under
    // the camera; with nothing streamed in under it the sea level is used.
    bool Found = false;
    const float Ground = Collision.FindGroundZFor3DCoord(Update.camera, &Found);
    Update.cameraHeightAboveGround = Update.camera.z - (Found ? Ground : 0.f);
    Update.player = PedActor ? PedPhysics.matrix.position : Update.camera;
    if (Vehicle && PlayerInVehicle)
    {
        Update.player = Vehicle->Physics().matrix.position;
        Update.playerVehicleSpeed = Vehicle->Physics().moveSpeed;
        Update.playerInVehicle = true;
    }
    else if (FlythroughSeconds > 0 && FParse::Param(SaCommandLine(), TEXT("SaFlyAsCar")))
    {
        // Measurement (bug 151): the flythrough camera stands in for the player's car, its speed
        // in m_vecMoveSpeed units (metres per 1/50 s).
        Update.playerVehicleSpeed = {static_cast<float>(FlyVelocity.X / 50.0), static_cast<float>(FlyVelocity.Y / 50.0),
            static_cast<float>(FlyVelocity.Z / 50.0)};
        Update.playerInVehicle = true;
    }
    Update.currArea = Update.playerArea = CurrArea;
    // CRenderer::ConstructRenderList (0x555745): ms_bInTheSky when the player in the normal world
    // is in a vehicle more than 50 m above the ground under the camera and 10 m above its top; the
    // one collision ground under the camera stands in for both CalculateGroundHeight kinds.
    Streamed->bInTheSky = PedActor && Vehicle && PlayerInVehicle && CurrArea == 0 &&
        Update.player.z - (Found ? Ground : 0.f) > 50.f;
    Update.clockHours = Clock.State().hours;
    Update.farClipPlane = Inputs.farClipPlane;
    Update.lodDistMultiplier = Inputs.lodDistMultiplier;
    Update.lowLodDistScale = Inputs.lowLodDistScale;
    Update.renderOutsideTunnels = Inputs.renderOutsideTunnels;
    // CEntryExitManager::Update (CGame::Process, before CStreaming::Update): SaBootstrapInteriors.cpp.
    if (UpdateEntryExits(Update.player, Update.camera, Update.cameraForward))
    {
        return;
    }
    UpdateCutsceneScene();
    {
        CSV_SCOPED_TIMING_STAT(SaUnreal, StepStreaming);
        SA_SYSTEM_SCOPE(Streaming);
        Streamer->Step(Update);
    }
    if (Streamed->bPopulationReady)
    {
        const double PopStart = FPlatformTime::Seconds();
        {
            CSV_SCOPED_TIMING_STAT(SaUnreal, StepPopulation);
            SA_SYSTEM_SCOPE(Peds);
            UpdatePopulation(Inputs);
        }
        const double TrafficStart = FPlatformTime::Seconds();
        CostMs[4] += (TrafficStart - PopStart) * 1000.0;
        CSV_SCOPED_TIMING_STAT(SaUnreal, StepTraffic);
        SA_SYSTEM_SCOPE(Traffic);
        UpdateTraffic(Inputs);
        CostMs[5] += (FPlatformTime::Seconds() - TrafficStart) * 1000.0;
    }
    StreamFrameMsMax = FMath::Max(StreamFrameMsMax, (FPlatformTime::Seconds() - Start) * 1000.0);
}

void ASaBootstrapGameMode::UpdateCutsceneScene()
{
    // Bug 235 (a deviation, docs/notes/cutscene-scene.ru.md): LoadCutsceneData_preload
    // (0x5B05A0, the "offset" line at 0x5B0AF0) loads the scene at the cutscene's offset once
    // (CutsceneLoadScene); from then until CLEAR_CUTSCENE every view the cutscene shows is
    // loaded and drawn whole in its first frame. The exe keeps streaming and fading meanwhile.
    static const bool bExe = FParse::Param(SaCommandLine(), TEXT("SaCutsceneStreamExe"));
    Streamer->SetInstantScene(!bExe && CutscenePlayer && CutscenePlayer->IsLoadedOrPlaying());
}

void ASaBootstrapGameMode::ScriptSetArea(int Area)
{
    // SET_AREA_VISIBLE (0x04BB): CGame::currArea; the streamed world draws and streams that area
    // from the next step (CStreaming::RemoveBuildingsNotInArea is its own memory pass).
    CurrArea = static_cast<std::uint8_t>(Area);
    UE_LOG(LogSaWorldStream, Display, TEXT("Scripts: area %d."), Area);
}

void ASaBootstrapGameMode::ScriptLoadScene(const sa::Vector3& Position)
{
    // LOAD_SCENE (0x03CB): CStreaming::LoadScene at the position, the IPLs there first.
    if (!Streamer || !bStreamSceneLoaded)
    {
        return;
    }
    Streamer->Streaming().AddIplsNeededAtPosn(Position);
    sa::StreamingUpdateInputs Scene;
    Scene.camera = Position;
    Scene.player = Position;
    Scene.currArea = CurrArea;
    Scene.playerArea = CurrArea;
    Scene.clockHours = Clock.State().hours;
    Scene.farClipPlane = TimeCycle.Current().farClip;
    Scene.lodDistMultiplier = sa::LodDistanceMultiplier(70.f, LodDistScale) * StreamDrawBoost();
    Streamer->LoadScene(Scene);
    UE_LOG(LogSaWorldStream, Display, TEXT("Scripts: LOAD_SCENE at %.1f,%.1f,%.1f (area %d)."), Position.x, Position.y,
        Position.z, static_cast<int32>(CurrArea));
}

void ASaBootstrapGameMode::FlyRoute()
{
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    APawn* Pawn = Player ? Player->GetPawn() : nullptr;
    if (!Pawn)
    {
        return;
    }
    if (RoutePoints.IsEmpty())
    {
        // -SaFlyRoute=x,y,z;x,y,z;... in GTA metres. The default crosses the map low: Grove
        // Street, downtown Los Santos, Flint County, San Fierro, Bone County, Las Venturas.
        FString Text = TEXT("2495,-1685,45;1500,-1500,60;400,-1700,45;-400,-800,90;-1500,-500,70;-2100,200,80;-1600,1200,70;-500,1700,110;600,1500,90;1600,1600,70;2100,1700,60");
        FParse::Value(SaCommandLine(), TEXT("SaFlyRoute="), Text, false);
        TArray<FString> Points;
        Text.ParseIntoArray(Points, TEXT(";"));
        for (const FString& Point : Points)
        {
            TArray<FString> Parts;
            if (Point.ParseIntoArray(Parts, TEXT(",")) == 3)
            {
                RoutePoints.Add(FVector(FCString::Atod(*Parts[0]), FCString::Atod(*Parts[1]), FCString::Atod(*Parts[2])));
            }
        }
        if (RoutePoints.Num() < 2)
        {
            UE_LOG(LogSaWorldStream, Error, TEXT("-SaFlyRoute= needs at least two x,y,z points."));
            FlythroughSeconds = 0;
            return;
        }
    }
    // Constant speed along the polyline over the flythrough time.
    double Length = 0;
    for (int32 Index = 1; Index < RoutePoints.Num(); ++Index)
    {
        Length += FVector::Dist(RoutePoints[Index - 1], RoutePoints[Index]);
    }
    double Along = FMath::Clamp(ElapsedMilliseconds / 1000.0 / FlythroughSeconds, 0.0, 1.0) * Length;
    FVector Position = RoutePoints.Last();
    FVector Direction = RoutePoints.Last() - RoutePoints[RoutePoints.Num() - 2];
    for (int32 Index = 1; Index < RoutePoints.Num(); ++Index)
    {
        const double Segment = FVector::Dist(RoutePoints[Index - 1], RoutePoints[Index]);
        if (Along <= Segment)
        {
            Direction = RoutePoints[Index] - RoutePoints[Index - 1];
            Position = RoutePoints[Index - 1] + Direction.GetSafeNormal() * Along;
            break;
        }
        Along -= Segment;
    }
    // -SaFlyAboveGround=<m>: the height over the collision ground under the route point (its z is
    // where the search starts), as a car's camera goes along the streets: the plants, the peds and
    // the near world of a drive (bug 152). Without ground streamed in yet the route's z is kept.
    static TSaPerRunOnce<double> AboveGroundOnce;
    const double AboveGround = AboveGroundOnce.Get([]
    {
        double Value = 0.0;
        FParse::Value(SaCommandLine(), TEXT("SaFlyAboveGround="), Value);
        return Value;
    });
    if (AboveGround > 0.0)
    {
        bool Found = false;
        const float Ground = Collision.FindGroundZFor3DCoord(
            {static_cast<float>(Position.X), static_cast<float>(Position.Y), static_cast<float>(Position.Z)}, &Found);
        if (Found)
        {
            Position.Z = Ground + AboveGround;
        }
    }
    const auto ToUnreal = [this](const FVector& Gta)
    {
        return FVector((Gta.X - GtaOrigin.x) * 100.0, -(Gta.Y - GtaOrigin.y) * 100.0, (Gta.Z - GtaOrigin.z) * 100.0);
    };
    Pawn->SetActorLocation(ToUnreal(Position));
    FlyVelocity = ElapsedMilliseconds / 1000.0 < FlythroughSeconds ?Direction.GetSafeNormal() * (Length / FlythroughSeconds) : FVector::ZeroVector;
    // Look ahead along the route, slightly down. -SaFlySpin=<degrees per second> turns the view
    // about the vertical as well (the camera spin of bug 151's measurements).
    const FVector Ahead = Direction.GetSafeNormal() * 100.0 + FVector(0, 0, -15.0);
    FRotator Rotation = (ToUnreal(Position + Ahead) - ToUnreal(Position)).Rotation();
    float SpinDegrees = 0.f;
    if (FParse::Value(SaCommandLine(), TEXT("SaFlySpin="), SpinDegrees))
    {
        Rotation.Yaw += SpinDegrees * ElapsedMilliseconds / 1000.0;
    }
    // -SaFlyLook=<degrees>,<seconds away>,<period>,<start> (bug 293): from <start> seconds on, every
    // <period> seconds the view turns <degrees> to the right (E in a car) for <seconds away> and
    // snaps back, as a quick look aside does.
    static TSaPerRunOnce<FVector4> FlyLookOnce;
    const FVector4 FlyLook = FlyLookOnce.Get([]
    {
        FString Text;
        FVector4 Value(0, 0, 0, 0);
        if (FParse::Value(SaCommandLine(), TEXT("SaFlyLook="), Text, false))
        {
            TArray<FString> Parts;
            Text.ParseIntoArray(Parts, TEXT(","));
            for (int32 Index = 0; Index < FMath::Min(4, Parts.Num()); ++Index)
            {
                Value[Index] = FCString::Atod(*Parts[Index]);
            }
        }
        return Value;
    });
    const double LookSeconds = ElapsedMilliseconds / 1000.0 - FlyLook.W;
    if (FlyLook.Z > 0.0 && LookSeconds >= 0.0 && FMath::Fmod(LookSeconds, FlyLook.Z) < FlyLook.Y)
    {
        Rotation.Yaw += FlyLook.X; // Unreal's yaw turns to the right seen from above (GTA y is flipped)
    }
    Player->SetControlRotation(Rotation);
}

// CTheZones::Init, the map and info zones of CFileLoader, CTheZones::InitZonesPopulationSettings:
// read when the game starts (StartPlay), before main.scm's SET_ZONE_* commands, which a later
// read would undo.
void ASaBootstrapGameMode::LoadPopulationZones()
{
    FString ContentRoot;
    if (!Streamed || !FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        return;
    }
    const auto Text = [&ContentRoot](const TCHAR* Logical)
    {
        FString Result;
        FFileHelper::LoadFileToString(Result, *FPaths::Combine(ContentRoot, Logical));
        return std::string(TCHAR_TO_UTF8(*Result));
    };
    std::string Error;
    Streamed->PopZones.Init();
    Streamed->bPopulationZonesLoaded = Streamed->PopZones.LoadZonesFromIpl(Text(TEXT("data/map.zon")), &Error) &&
        Streamed->PopZones.LoadZonesFromIpl(Text(TEXT("data/info.zon")), &Error);
    Streamed->PopZones.InitZonesPopulationSettings();
    if (!Streamed->bPopulationZonesLoaded)
    {
        UE_LOG(LogSaWorldStream, Error, TEXT("Population: the zones were not read: %hs"), Error.c_str());
    }
}

void ASaBootstrapGameMode::LoadPopulation(const FString& ContentRoot)
{
    if (!LoadPedBaseAnimations(ContentRoot)) return;
    const auto Text = [&ContentRoot](const TCHAR* Logical)
    {
        FString Result;
        FFileHelper::LoadFileToString(Result, *FPaths::Combine(ContentRoot, Logical));
        return std::string(TCHAR_TO_UTF8(*Result));
    };
    std::string Error;
    bool Ok = Streamed->bPopulationZonesLoaded;
    if (!Ok) Error = "the zones were not read";
    Ok = Ok && Streamed->PopCycleData.Load(Text(TEXT("data/popcycle.dat")), &Error);
    Ok = Ok && Streamed->PopStats.LoadPedStats(Text(TEXT("data/pedstats.dat")), &Error);
    LoadPedReactions(ContentRoot);
    std::vector<sa::PopulationModel> Models;
    sa::LoadPedModels(Text(TEXT("maps/PEDS.IDE")), Streamed->PopStats, Models);
    // CFileLoader::LoadPedObject's voice fields (CAEPedSpeechAudioEntity::GetAudioPedType, GetVoice).
    for (const auto& [Id, Voice] : sa::LoadPedVoices(Text(TEXT("maps/PEDS.IDE"))))
    {
        Streamed->PedVoices.Add(Id, Voice);
    }
    // The imported mesh of each ped model: CStreaming::StreamZoneModels requests a model, its
    // mesh is read in the background and the model counts as loaded once it arrives.
    for (const auto& Model : Models)
    {
        const FString Name = FString(UTF8_TO_TCHAR(Model.name.c_str())).ToLower();
        Streamed->PedModelNames.Add(Model.id, Name);
        // CFileLoader::LoadPedObject: the first animgrp.dat group of this name, the default
        // group (0) when there is none.
        const std::int32_t Group = PedAnims.FindPedAnimGroup(Model.animGroupName);
        Streamed->PedModelAnimGroups.Add(Model.id,
            Group >= 0 && Group < static_cast<std::int32_t>(PedAnims.Definitions().size()) ? Group : 0);
        const FString Package = FString::Printf(TEXT("/Game/Peds/%s/%s/SkeletalMeshes/%s"), *Name, *Name, *Name);
        if (FPackageName::DoesPackageExist(Package))
        {
            Streamed->PedMeshPaths.Add(Model.id, FSoftObjectPath(Package + TEXT(".") + Name));
        }
    }
    const int32 PedModelCount = static_cast<int32>(Models.size());
    LoadTraffic(ContentRoot, Models);
    Ok = Ok && Streamed->PopGroups.SetModels(Models, &Error) && Streamed->PopGroups.LoadPedGroups(Text(TEXT("data/pedgrp.dat")), &Error) &&
         Streamed->PopGroups.LoadCarGroups(Text(TEXT("data/cargrp.dat")), &Error);
    if (Ok)
    {
        // CStreaming::LoadInitialPeds (0x40D3D0): MALE01, then StreamCopModels(LEVEL_NAME_LOS_SANTOS).
        RequestTrafficPed(7);
        StreamCopModels(true);
    }
    for (std::uint16_t Area = 0; Ok && Area < 64; ++Area)
    {
        TArray<uint8> Bytes;
        Ok = FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(ContentRoot, FString::Printf(TEXT("paths/nodes%u.dat"), Area))) &&
             Streamed->Paths.LoadPathFindData(Area, std::span<const std::uint8_t>(Bytes.GetData(), Bytes.Num()), &Error);
    }
    Streamed->bPopulationReady = Ok;
    UE_LOG(LogSaWorldStream, Display, TEXT("Population: %s (%d ped models, %d with meshes; %d vehicle models) %hs"),
        Ok ? TEXT("ready") : TEXT("not loaded"), PedModelCount, Streamed->PedMeshPaths.Num(),
        static_cast<int32>(Models.size()) - PedModelCount, Ok ? "" : Error.c_str());
}

void ASaBootstrapGameMode::UpdatePopulation(const sa::RendererInputs& Inputs)
{
    // CPopulation::CurrentWorldZone from the weather region: SF 1, LV 2, else 0.
    const auto Region = static_cast<int32>(GameWeather.State().weatherRegion);
    const unsigned WorldZone = Region == 2 ? 1u : Region == 3 ? 2u : 0u;
    // CStreaming::Update (0x40E670): StreamVehiclesAndPeds_Always (0x40B650) streams the zone's
    // gangs unless the player flies a plane, or a helicopter faster than 0.1; then
    // StreamZoneModels fills the ped slots of the zone and moves the gangs on. A requested
    // model's mesh is read.
    std::vector<std::int32_t> Requests;
    bool bFlying = false;
    if (Vehicle && PlayerInVehicle)
    {
        const sa::Vector3& Speed = Vehicle->Physics().moveSpeed;
        bFlying = Vehicle->Model().Plane || (Vehicle->Model().Heli && std::sqrt(Speed.y * Speed.y + Speed.x * Speed.x) > 0.1f);
    }
    if (!bFlying)
    {
        // The gang cars of StreamVehiclesAndPeds_Always and StreamZoneModels_Gangs, and
        // CGangWars::TellStreamingWhichGangsAreNeeded, are not ported.
        static TSaPerRun<bool> bGangCarsLogged;
        if (!bGangCarsLogged)
        {
            bGangCarsLogged = true;
            UE_LOG(LogSaWorldStream, Display, TEXT("Population: gang members stream by zone; gang car groups and gang wars' gangs are not ported."));
        }
        Requests = Streamed->PedSlots.StreamZoneModelsGangs(Streamed->PopCycleData, Streamed->PopZones, Streamed->PopGroups,
            CheatActive(sa::cheat::GangLand)); // 0x96915B
    }
    for (const std::int32_t Request : Streamed->PedSlots.StreamZoneModels(Streamed->PopCycleData, Streamed->PopZones,
             Streamed->PopGroups, WorldZone, Random, Cheats && Cheats->ThemedPeds()))
    {
        Requests.push_back(Request);
    }
    for (const std::int32_t Request : Requests)
    {
        const FSoftObjectPath* Path = Streamed->PedMeshPaths.Find(Request);
        if (Path && !Streamed->PedMeshes.Contains(Request) && !Streamed->PedMeshReads.Contains(Request))
        {
            Streamed->PedMeshReads.Add(Request, Streamed->PedLoader.RequestAsyncLoad(*Path, FStreamableDelegate()));
            StartPedSkinRead(Request);
        }
    }
    // Ped meshes that finished reading: their models are loaded.
    for (auto It = Streamed->PedMeshReads.CreateIterator(); It; ++It)
    {
        if (!It.Value().IsValid() || !It.Value()->HasLoadCompleted())
        {
            continue;
        }
        if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(It.Value()->GetLoadedAsset()))
        {
            Streamed->PedMeshes.Add(It.Key(), TStrongObjectPtr<USkeletalMesh>(Mesh));
            if (sa::PopulationModel* Info = Streamed->PopGroups.Model(It.Key()))
            {
                Info->loaded = true;
                Info->hasRenderObject = true;
                Info->streamingState = 1;
            }
        }
        It.RemoveCurrent();
    }
    const sa::Vector3 Centre = Vehicle && PlayerInVehicle ? Vehicle->Physics().matrix.position
        : PedActor ? PedPhysics.matrix.position : Inputs.camera.Position();
    // CTheZones::Update and CPopCycle::Update (CGame::Process) at the player centre.
    sa::ZoneUpdateInputs ZoneInputs;
    ZoneInputs.playerPosition = Centre;
    ZoneInputs.timeInMilliseconds = Timer.State().timeInMilliseconds;
    ZoneInputs.currentArea = CurrArea;
    Streamed->PopZones.Update(ZoneInputs);
    sa::PopCycleInputs Cycle;
    Cycle.playerPosition = Centre;
    Cycle.now = Timer.State().timeInMilliseconds;
    Cycle.previous = Streamed->PopCyclePrevious;
    Cycle.hour = Clock.State().hours;
    Cycle.weekday = Clock.State().weekday;
    Cycle.rain = GameWeather.State().rain;
    Cycle.riots = LaRiotsActiveHere(); // CPopCycle::UpdatePercentages 0x610A57
    Cycle.gangWarsActive = Streamed->GangWars.State().gangWarsActive; // UpdateDealerStrengths 0x96AB90
    Streamed->PopCycleData.Update(Streamed->PopZones, Cycle, Random);
    Streamed->PopCyclePrevious = Cycle.now;
    UpdateGangWars(Centre, Vehicle && PlayerInVehicle && (Vehicle->Model().Heli || Vehicle->Model().Plane));

    sa::PopulationInputs In;
    In.playerCentre = Centre;
    // -SaNoAmbientPeds: CGameLogic::DontCreateCivilians; the ped models still stream in.
    In.dontCreateCivilians = FParse::Param(SaCommandLine(), TEXT("SaNoAmbientPeds")) ||
                             Streamed->GangWars.DontCreateCivilians(); // 0x4439C0
    In.timeInMs = Timer.State().timeInMilliseconds;
    In.currArea = CurrArea;
    // CPopulation::PedDensityMultiplier, and no ped is added while CCutsceneMgr::ms_cutsceneProcessing
    // (0x61673B) is set.
    In.pedDensityMultiplier = PedDensityMultiplier;
    // TheCamera.m_fGenerationDistMultiplier, set by CCamera::Process (0x52C9D9..0x52C9F1) to
    // 70 / CDraw::ms_fFOV (the horizontal angle; the Unreal camera's stands in). Bug 290: the
    // host left it at 1. The cutscene branch (0xB5F851 set and 0xB5F853 clear: 1.0) is not
    // ported; no ped is added during a cutscene anyway (In.cutscene).
    if (const APlayerController* FovPlayer = GetWorld()->GetFirstPlayerController())
    {
        if (FovPlayer->PlayerCameraManager && FovPlayer->PlayerCameraManager->GetFOVAngle() > 0.f)
        {
            In.generationDistMultiplier = 70.0f / FovPlayer->PlayerCameraManager->GetFOVAngle();
        }
    }
    In.cutscene = CutscenePlayer && CutscenePlayer->IsProcessing();
    In.selection.civilian.currentArea = CurrArea;
    In.selection.civilian.rain = GameWeather.State().rain;
    In.selection.worldZone = WorldZone;
    In.selection.gangsControlStreets = CheatActive(sa::cheat::GangLand); // 0x96915B, PickGangToCreateMembersOf
    In.selection.gangWarActive = GangWarFightingGoingOn(); // CGangWars::GangWarFightingGoingOn 0x443AC0
    In.reducedTraffic = CheatActive(sa::cheat::ReducedTraffic); // 0x96917A, AddToPopulation
    // CCullZones::FewerPeds (0x72DD90): the player's cull zone flag 0x400, budget x 0.6.
    In.fewerPeds = Zones.FewerPeds();
    In.playerPedPosition = PedPhysics.matrix.position;
    In.hour = static_cast<std::uint8_t>(Clock.State().hours);
    In.wantedLevel = WantedState ? WantedState->Wanted.wantedLevel : 0;
    // CCheat::IsZoneStreamingAllowed (0x407410) in CPopCycle::PedIsAcceptableInCurrentZone: true
    // only while a themed-ped cheat is on; otherwise the zone's races decide.
    In.selection.civilian.zoneStreamingAllowed = Cheats && Cheats->ThemedPeds();
    const auto Count = [&In](int Type)
    {
        auto& C = In.selection.counts;
        if (Type == 4) ++C.civilianMale;
        else if (Type == 5) ++C.civilianFemale;
        else if (Type == 6) ++C.cops;
        else if (Type >= 7 && Type <= 16) ++C.gangs[Type - 7];
        else if (Type == 17) ++C.dealers;
    };
    for (const auto& Ped : Streamed->PedPopulation.Peds()) Count(Ped.pedType);
    for (const auto& Car : Streamed->TrafficCars)
    {
        if (Car.Crew.driver) { Count(Car.Crew.driver->pedType); ++In.extraPeds; }
        for (const auto& Ped : Car.Crew.passengers)
            if (Ped) { Count(Ped->pedType); ++In.extraPeds; }
    }
    std::copy(Streamed->PedSlots.pedsLoaded.begin(), Streamed->PedSlots.pedsLoaded.end(),
        In.selection.civilian.loadedPeds.begin());
    for (auto& Ped : Streamed->PedPopulation.Peds())
    {
        Ped.onScreen = Inputs.camera.IsSphereVisible(Ped.position, 1.0f);
    }
    sa::PopulationWorld World;
    World.isSphereVisible = [&Inputs](const sa::Vector3& Point, float Radius) { return Inputs.camera.IsSphereVisible(Point, Radius); };
    World.groundZ = [this](const sa::Vector3& Point) -> std::optional<float>
    {
        bool Found = false;
        const float Z = Collision.FindGroundZFor3DCoord(Point, &Found);
        return Found ? std::optional<float>(Z) : std::nullopt;
    };
    // CPedPlacement::IsPositionClearForPed (0x616860): CWorld::FindObjectsKindaColliding over the
    // vehicles, peds and objects near the point, with the radius AddToPopulation asks for (0.75
    // for one ped, the ped model's for a couple). The peds are the population's and the player
    // (peds in cars are in no sector list); a ped model's collision is ms_colModelPed1 (bound
    // sphere radius 1 at the ped's position).
    World.pedColRadius = 1.0f; // ms_colModelPed1 (PedPhysicsWorld::MakePedColModel)
    World.isPositionClearForPed = [this](const sa::Vector3& Point, float Radius) -> bool
    {
        std::vector<sa::PlacementEntity>& Near = PlacementScratch;
        Near.clear();
        for (const auto& Other : Streamed->PedPopulation.Peds())
        {
            Near.push_back({Other.position, 1.0f});
        }
        if (PedActor && !PlayerInVehicle)
        {
            Near.push_back({PedPhysics.matrix.position, 1.0f});
        }
        const auto AddVehicle = [&Near](const ASaVehicle* Car)
        {
            if (Car)
            {
                const auto& State = Car->Physics();
                Near.push_back({sa::TransformPoint(State.matrix, State.collision.sphereCentre), State.collision.sphereRadius});
            }
        };
        AddVehicle(Vehicle);
        for (const auto& Car : Streamed->TrafficCars)
        {
            if (Car.Actor.Get() != Vehicle)
            {
                AddVehicle(Car.Actor.Get());
            }
        }
        // The objects of the repeat sectors the point's square covers (CWorld::ms_aRepeatSectors).
        Collision.AdvanceScanCode();
        for (int32 Y = sa::CollisionWorld::SectorY(Point.y - Radius); Y <= sa::CollisionWorld::SectorY(Point.y + Radius); ++Y)
        {
            for (int32 X = sa::CollisionWorld::SectorX(Point.x - Radius); X <= sa::CollisionWorld::SectorX(Point.x + Radius); ++X)
            {
                for (const std::int32_t Object : Collision.RepeatSectorObjects(X, Y))
                {
                    if (!Collision.TakeScan(Object))
                    {
                        continue;
                    }
                    const auto& Entity = Collision.BuildingAt(Object);
                    const sa::ColModel& Col = Collision.Model(Entity.model);
                    Near.push_back({sa::TransformPoint(Entity.matrix, Col.sphereCentre), Col.sphereRadius});
                }
            }
        }
        return sa::IsPositionClearForPed(Point, Radius, Near);
    };
    // CPopulation::GeneratePedsAtAttractors after each AddToPopulation (bug 290).
    SetupPedAttractorWorld(World);
    const std::vector<sa::PopulationSpawn> Spawns = Streamed->PedPopulation.Update(In, Streamed->PopCycleData, Streamed->PopZones, Streamed->PopGroups, Streamed->Paths, World, Random);
    {
        int32 AtAttractors = 0;
        for (const sa::PopulationSpawn& Spawn : Spawns)
        {
            for (const sa::PopulationPed& Ped : Streamed->PedPopulation.Peds())
            {
                if (Ped.id == Spawn.id && Ped.attractorEntity >= 0)
                {
                    ++AtAttractors;
                }
            }
        }
        AfterPedAttractorPopulation(In.playerCentre, Timer.State().timeInMilliseconds / 1000.0, AtAttractors);
    }
    TSet<int32> SpawnedNow;
    for (const sa::PopulationSpawn& Spawn : Spawns)
    {
        SpawnedNow.Add(Spawn.id);
    }
    for (const int32 Removed : Streamed->PedPopulation.TakeRemoved())
    {
        RemoveAmbientPedPhysics(Removed); // CWorld::Remove
        ForgetAccidentPed(Removed);       // ~CPed clears the accident's reference to it
        if (Audio)
        {
            Audio->RemovePedSpeech(Removed); // CAEPedSpeechAudioEntity::Terminate in ~CPed
        }
        Streamed->AmbientPeds.Remove(Removed);
        TWeakObjectPtr<AActor> Actor;
        if (Streamed->PopulationActors.RemoveAndCopyValue(Removed, Actor) && Actor.IsValid())
        {
            Actor->Destroy();
        }
        ++Streamed->PopulationRemoved;
        Streamed->PedWanders.Remove(Removed);
    }
    // CTaskComplexWanderStandard for each ambient ped: node to node along the ped paths
    // (sa::PedWander), at a walk of 1.25 m/s, playing its group's walk clip (idle while it
    // waits); the clip's root movement does not move them. With the peds' world (-SaPed) each
    // is a CPed with physics and tasks (StepAmbientPedPhysics); without it the ped slides along
    // its path on the collision ground.
    const float StepSeconds = Timer.State().timeStep * 0.02f;
    if (PedPhysicsWorld)
    {
        // The vehicles as their last steps left them, for the peds' passes; the peds' collision
        // goes back to them afterwards.
        SyncPedVehicles();
        PedPhysicsWorld->fallDamage.clear();
        // CCarCtrl::ScanForPedDanger of each vehicle's ProcessControl, before the peds' own.
        PedDangerScan();
    }
    for (sa::PopulationPed& Ped : Streamed->PedPopulation.Peds())
    {
        // CPed::ProcessControl (0x5E8E49): the clump alpha, once per 30 FPS frame.
        if (Rate.Tick())
        {
            Ped.alpha = sa::StepPedClumpAlpha(Ped.alpha, Ped.fadeOut);
        }
        if (StepAmbientPedPhysics(Ped, StepSeconds))
        {
            continue;
        }
        // A ped at a seat, step or shelter attractor uses it (SaBootstrapPedAttractorUse.cpp). One
        // made at an attractor in this update gets its clump with the other new peds below; it
        // waits for it there rather than reading as a ped without one.
        if (Ped.usingAttractor && SpawnedNow.Contains(Ped.id))
        {
            continue;
        }
        if (StepAmbientPedAttractorUse(Ped, false))
        {
            StepAmbientPed(Ped, false, StepSeconds);
            continue;
        }
        sa::PedWander* Wander = Streamed->PedWanders.Find(Ped.id);
        if (!Wander)
        {
            Wander = &Streamed->PedWanders.Add(Ped.id);
            Wander->direction = static_cast<std::uint8_t>(Random.Next() % 8);
            Wander->randomSeed = static_cast<std::uint16_t>(Random.Next());
        }
        if (!Wander->Step(Streamed->Paths, Ped.position, StepFrameCounter(), Timer.State().timeInMilliseconds))
        {
            StepAmbientPed(Ped, false, StepSeconds);
            continue;
        }
        // CTaskComplexWander::ControlSubTask (0x674D1F): walking to a node, CPed::Say(CHAT, 0, 0.1)
        // once a frame (AddSayEvent lets it through on every 64th frame).
        if (Rate.Tick())
        {
            AmbientPedSay(Ped.id, sa::speech_context::kChat, 0.1f);
        }
        const float Dx = Wander->target.x - Ped.position.x, Dy = Wander->target.y - Ped.position.y;
        const float Length = std::sqrt(Dx * Dx + Dy * Dy);
        if (Length <= 0.f)
        {
            StepAmbientPed(Ped, false, StepSeconds);
            continue;
        }
        const float Move = std::min(1.25f * StepSeconds, Length);
        Ped.position.x += Dx / Length * Move;
        Ped.position.y += Dy / Length * Move;
        Streamed->PedDistance += Move;
        bool Found = false;
        const float Ground = Collision.FindGroundZFor3DCoord({Ped.position.x, Ped.position.y, Ped.position.z + 1.f}, &Found);
        if (Found)
        {
            Ped.position.z = Ground + 1.f;
        }
        Ped.heading = std::atan2(-Dx, Dy);
        StepAmbientPed(Ped, true, StepSeconds);
    }
    if (Audio)
    {
        for (const sa::PopulationPed& Ped : Streamed->PedPopulation.Peds())
        {
            const sa::PedPhysicsState* State = AmbientPedState(Ped.id);
            Audio->PedSpeechState(Ped.id, Ped.position, !State || State->health > 0.f);
        }
    }
    if (PedPhysicsWorld)
    {
        ApplyPedVehicles();
        HandleObjectDamage();
        PedPhysicsWorld->windowCollisions.clear();
        PedPhysicsWorld->objectEffects.clear();
    }
    SpawnTestPed();
    SpawnTestCrowd();
    // What AddToPopulation could not do as the exe does: once per kind.
    {
        static std::uint32_t LoggedUnported = 0;
        const std::uint32_t Fresh = Streamed->PedPopulation.unported & ~LoggedUnported;
        LoggedUnported |= Fresh;
        static const TCHAR* const Names[] = {
            TEXT("a couple's second ped and CTaskComplexBeInCouple"),
            TEXT("PlaceGangMembers (one gang member is made, no group)"),
            TEXT("the sunbathing placement on a beach"),
            TEXT("CPopulation::IsSkateable (skaters are placed anywhere)"),
            TEXT("CPopulation::GeneratePedsAtAttractors (-SaNoPedAttractors or no streamed world)"),
            TEXT("the cops AddToPopulation forces at wanted level 3 and above"),
            TEXT("CTaskComplexUseAttractor of the ATM, stop, pizza, script, look-at and park attractors "
                 "(a ped made there stands at the effect and walks on)")};
        for (int32 Bit = 0; Bit < static_cast<int32>(UE_ARRAY_COUNT(Names)); ++Bit)
        {
            if (Fresh & (1u << Bit))
            {
                UE_LOG(LogSaWorldStream, Warning, TEXT("Population: %s is not ported."), Names[Bit]);
            }
        }
    }
    for (const sa::PopulationSpawn& Spawn : Spawns)
    {
        const sa::PopulationPed* Ped = nullptr;
        for (const sa::PopulationPed& Candidate : Streamed->PedPopulation.Peds())
        {
            if (Candidate.id == Spawn.id)
            {
                Ped = &Candidate;
                break;
            }
        }
        if (!Ped)
        {
            continue;
        }
        ++Streamed->PopulationSpawned;
        // CPed's CAEPedSpeechAudioEntity::Initialise (0x4E68D0) with the model's next voice.
        if (Audio)
        {
            if (sa::AudioPedVoice* Voice = Streamed->PedVoices.Find(Ped->model))
            {
                Audio->AddPedSpeech(Ped->id, *Voice, Ped->pedType, Ped->position);
            }
        }
        // The model's cooked mesh, posed by its clump (SpawnAmbientPed).
        if (const TStrongObjectPtr<USkeletalMesh>* Mesh = Streamed->PedMeshes.Find(Spawn.model))
        {
            if (AActor* Actor = SpawnAmbientPed(*Ped, Mesh->Get()))
            {
                Streamed->PopulationActors.Add(Ped->id, Actor);
                StepAmbientPed(*Ped, false, 0.f);
            }
        }
    }
}
