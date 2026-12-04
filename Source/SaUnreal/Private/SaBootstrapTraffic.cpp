// Roadmap P7: ambient cars over the streamed world. CStreaming's car models (vehicles/<name>.glb)
// are read and their textures decoded on worker threads, so a frame never waits for one;
// CCarCtrl::GenerateRandomCars (sa::CarCtrl) chooses where a car of a loaded model appears and
// sa::CarAI drives it along the car paths under the ported automobile physics.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaProfile.h"
#include "SaProfileSystems.h"

#include "Async/Async.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UnrealClient.h"

#include "SaRuntimeTexture.h"
#include "SaVehicle.h"
#include "SaVehicleUpgrades.h"

#include "CarHorn.h"

#include <cmath>
#include <vector>

DEFINE_LOG_CATEGORY_STATIC(LogSaTraffic, Log, All);

namespace
{
// CStreaming::desiredNumVehiclesLoaded (0x8A5A84) as stream.ini leaves it.
constexpr int32 kDesiredNumVehiclesLoaded = 22;

float BoundRadius(const sa::VehiclePhysicsState& State)
{
    const sa::Vector3 Size{State.collision.boxMax.x - State.collision.boxMin.x,
        State.collision.boxMax.y - State.collision.boxMin.y, State.collision.boxMax.z - State.collision.boxMin.z};
    return 0.5f * std::sqrt(Size.x * Size.x + Size.y * Size.y + Size.z * Size.z);
}
}

void ASaBootstrapGameMode::LoadTraffic(const FString& ContentRoot, std::vector<sa::PopulationModel>& Models)
{
    FString Ide;
    if (!FFileHelper::LoadFileToString(Ide, *FPaths::Combine(ContentRoot, TEXT("maps/VEHICLES.IDE"))))
    {
        UE_LOG(LogSaTraffic, Warning, TEXT("Traffic: no maps/VEHICLES.IDE; no ambient cars."));
        return;
    }
    TUniquePtr<FSaVehicleData> Data = MakeUnique<FSaVehicleData>();
    FString Error;
    if (!Data->Load(ContentRoot, Error))
    {
        UE_LOG(LogSaTraffic, Warning, TEXT("Traffic: %s; no ambient cars."), *Error);
        return;
    }
    std::vector<sa::VehicleModelLine> Lines;
    sa::LoadVehicleModels(TCHAR_TO_UTF8(*Ide), Models, Lines);
    for (const sa::VehicleModelLine& Line : Lines)
    {
        // Only automobiles have a ported physics; other vehicle types are never loaded.
        if (Line.type == "car")
        {
            Streamed->CarModelNames.Add(Line.id, UTF8_TO_TCHAR(Line.name.c_str()));
        }
        if (Line.type == "bmx")
        {
            Streamed->Cars.bmxModels.push_back(Line.id);
        }
    }
    // The image decoder is used from the worker threads that read the models.
    FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    Streamed->VehicleData = MoveTemp(Data);
    Streamed->ContentRoot = ContentRoot;
    UE_LOG(LogSaTraffic, Display, TEXT("Traffic: %d vehicle models, %d automobiles."), static_cast<int32>(Lines.size()),
        Streamed->CarModelNames.Num());
}

bool ASaBootstrapGameMode::RequestTrafficCarModel(int32 Model)
{
    const FString* Name = Streamed->CarModelNames.Find(Model);
    if (!Name || Streamed->CarModels.Contains(Model) || Streamed->CarModelReads.Contains(Model))
    {
        return false;
    }
    const FString Path = FPaths::Combine(Streamed->ContentRoot, TEXT("vehicles"), *Name + TEXT(".glb"));
    // The mip chains are built here with the pixels, not at each car's creation (bug 345).
    const bool bMips = SaRuntimeTextureMips();
    Streamed->CarModelReads.Add(Model, Async(EAsyncExecution::ThreadPool, [Path, bMips]() -> TSharedPtr<FSaVehicleModel>
    {
        TSharedPtr<FSaVehicleModel> Read = MakeShared<FSaVehicleModel>();
        FString Error;
        if (!SaLoadVehicleModel(Path, *Read, Error))
        {
            return nullptr;
        }
        SaDecodeVehicleTextures(*Read, bMips);
        SaPrepareVehicleMeshes(*Read);
        return Read;
    }));
    return true;
}

void ASaBootstrapGameMode::StreamCopModels(bool bInitial)
{
    if (!Streamed->VehicleData)
    {
        return;
    }
    sa::cop::CopModelStreamingInputs In;
    In.level = bInitial ? 1u : static_cast<std::uint32_t>(Streamed->PopZones.State().currentLevel);
    In.currArea = bInitial ? 0 : CurrArea;
    // LoadInitialPeds runs before the player exists: FindPlayerWanted is null then.
    In.hasWanted = !bInitial && WantedState != nullptr;
    In.wantedLevel = In.hasWanted ? WantedState->Wanted.wantedLevel : 0;
    // CStreaming::m_bDisableCopBikes (script 0x072C) is not stored by the host: false.
    In.timeInMs = Timer.State().timeInMilliseconds;
    const sa::cop::CopModelRequest Request = sa::cop::StreamCopModels(Streamed->CopStreaming, In, Random,
        [this](std::int32_t Model)
        {
            const sa::PopulationModel* Info = Streamed->PopGroups.Model(Model);
            return Info && Info->loaded;
        });
    if (!Request.request)
    {
        return;
    }
    // SetModelIsDeletable of the other levels' cops and cars: the host never unloads a car or
    // ped model, so it has nothing to do.
    RequestTrafficPed(Request.pedModel);
    Streamed->OutOfZoneCarModels.Add(Request.carModel);
    if (!RequestTrafficCarModel(Request.carModel) && !Streamed->CarModelNames.Contains(Request.carModel))
    {
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaTraffic, Display, TEXT("Traffic: StreamCopModels asks for the cop bike %d, which is not loaded: traffic bikes are not ported."),
                Request.carModel);
        }
    }
}

void ASaBootstrapGameMode::UpdateTraffic(const sa::RendererInputs& Inputs)
{
    if (!Streamed->VehicleData)
    {
        return;
    }
    const sa::TimerState& Time = Timer.State();
    // Car model reads that finished: CStreaming's loaded car list (AddToLoadedVehiclesList).
    for (auto It = Streamed->CarModelReads.CreateIterator(); It; ++It)
    {
        if (!It.Value().IsReady())
        {
            continue;
        }
        TSharedPtr<FSaVehicleModel> Model = It.Value().Get();
        if (Model.IsValid())
        {
            Streamed->CarModels.Add(It.Key(), Model);
            if (!Streamed->OutOfZoneCarModels.Contains(It.Key()))
            {
                Streamed->LoadedCars.push_back(It.Key());
            }
            if (sa::PopulationModel* Info = Streamed->PopGroups.Model(It.Key()))
            {
                Info->loaded = true;
            }
        }
        else
        {
            UE_LOG(LogSaTraffic, Warning, TEXT("Traffic: model %d did not load."), It.Key());
        }
        It.RemoveCurrent();
    }
    // CStreaming::StreamVehiclesAndPeds_Always (every 64 frames while fewer than three cars are
    // loaded) and StreamVehiclesAndPeds (one car every 350 frames up to the desired number).
    // Counted in frames: with sim-rate (docs/notes/sim-rate.ru.md) once per 30 FPS frame.
    const int32 Loaded = static_cast<int32>(Streamed->LoadedCars.size());
    // The theme cheats' car group (sa::CheatCarGroup): StreamOneNewCar loads only its cars and
    // the selection below takes only loaded cars of it (CStreaming::ReclassifyLoadedCars with
    // IsCarModelNeededInCurrentZone; the zone's own appropriateness is not ported).
    sa::CarThemeCheats Themes;
    Themes.beachParty = CheatActive(sa::cheat::BeachParty);
    Themes.countrysideInvasion = CheatActive(sa::cheat::CountrysideInvasion);
    Themes.allCarsAreShit = CheatActive(sa::cheat::AllCarsAreShit);
    Themes.allCarsAreGreat = CheatActive(sa::cheat::AllCarsAreGreat);
    Themes.ninja = CheatActive(sa::cheat::Ninja);
    Themes.funhouse = CheatActive(sa::cheat::Funhouse);
    const int CheatGroup = sa::CheatCarGroup(Themes);
    bool StreamOne = Rate.Tick() && StepFrameCounter() % 64 == 0 && Loaded < 3;
    if (!Rate.Tick())
    {
    }
    else if (Streamed->FramesBeforeNextCarModel >= 0)
    {
        --Streamed->FramesBeforeNextCarModel;
    }
    else if (Loaded <= kDesiredNumVehiclesLoaded)
    {
        StreamOne = true;
        Streamed->FramesBeforeNextCarModel = 350;
    }
    if (StreamOne)
    {
        const int32 Model = sa::StreamOneNewCar(Streamed->PopCycleData, Streamed->PopZones, Streamed->PopGroups, Random,
            CheatGroup);
        if (RequestTrafficCarModel(Model))
        {
            const unsigned Level = static_cast<unsigned>(Streamed->PopZones.State().currentLevel);
            for (const int32 Ped : Streamed->Occupants.LoadSpecificDriverModelsForCar(
                     Model, Level, Streamed->PopGroups, Random)) RequestTrafficPed(Ped);
        }
    }
    if (Rate.Tick())
    {
        // StreamVehiclesAndPeds (0x40B700) starts with StreamCopModels(CTheZones::m_CurrLevel).
        StreamCopModels(false);
    }

    const sa::Vector3 Centre = PedActor && !PlayerInVehicle ? PedPhysics.matrix.position
        : Vehicle && PlayerInVehicle ? Vehicle->Physics().matrix.position : Inputs.camera.Position();
    sa::Vector3 Forward{0.f, 1.f, 0.f};
    StepCameraPosition(&Forward);
    const float FrontLength = std::sqrt(Forward.x * Forward.x + Forward.y * Forward.y);

    // CCarCtrl::RemoveDistantCars: PossiblyRemoveVehicle's distance from the player. A car on
    // screen beyond it fades out (bFadeOut) and goes when its alpha reaches 0; one off screen goes
    // at once. Then CVehicle::UpdateClumpAlpha, once a frame (sim-rate: once per 30 FPS frame).
    {
    CSV_SCOPED_TIMING_STAT(SaUnreal, TrafficRemove);
    for (int32 Index = Streamed->TrafficCars.Num() - 1; Index >= 0; --Index)
    {
        ASaVehicle* Car = Streamed->TrafficCars[Index].Actor.Get();
        const auto Release = [this, Index]()
        {
            if (Audio)
            {
                // CAEVehicleAudioEntity::Terminate in the vehicle's destructor.
                Audio->RemoveVehicle(Streamed->TrafficCars[Index].AudioKey);
            }
            RemoveTrafficCrew(Streamed->TrafficCars[Index]);
            if (sa::PopulationModel* Info = Streamed->PopGroups.Model(Streamed->TrafficCars[Index].Model))
            {
                --Info->references;
            }
            if (Streamed->TrafficCars[Index].Type == 13 || Streamed->TrafficCars[Index].Type == 24)
            {
                --Streamed->Cars.numLawEnforcerCars; // CVehicle::ChangeLawEnforcerState(false) in its destructor
            }
            Streamed->TrafficCars.RemoveAtSwap(Index);
            --Streamed->Cars.numRandomCars;
        };
        if (!Car)
        {
            Release();
            continue;
        }
        const sa::Vector3 Position = Car->Physics().matrix.position;
        const float Distance = std::sqrt((Position.x - Centre.x) * (Position.x - Centre.x) +
                                         (Position.y - Centre.y) * (Position.y - Centre.y));
        const bool OnScreen = Inputs.camera.IsSphereVisible(Position, BoundRadius(Car->Physics()));
        // The second rule of PossiblyRemoveVehicle: a car that has not moved for 5 s out of view.
        sa::CarAIState Stuck;
        Stuck.position = Position;
        Stuck.forward = Car->Physics().matrix.forward;
        const bool Jammed = sa::CarCtrl::StuckCarIsRemoved(Streamed->TrafficCars[Index].Pilot, Time.timeInMilliseconds,
            OnScreen, Distance,
            sa::CarAI::ShouldCarStopForLight(Streamed->Paths, Stuck, Streamed->TrafficCars[Index].Pilot, Time.timeInMilliseconds,
                CheatActive(sa::cheat::GreenLights)));
        sa::VehicleFade& Fade = Streamed->TrafficCars[Index].Fade;
        const sa::CarRemoval Removal = sa::PossiblyRemoveVehicle(Fade, OnScreen, Position, Centre,
            sa::CarCtrl::RemovalDistance(OnScreen, Forward.z, 1.f));
        if (Removal == sa::CarRemoval::FadeOut && !Fade.fadeOut)
        {
            Fade.fadeOut = true;
            ++Streamed->CarsFadedOut;
        }
        if (Removal == sa::CarRemoval::Remove || (Removal == sa::CarRemoval::Keep && Jammed))
        {
            Car->Destroy();
            Release();
            ++Streamed->CarsRemoved;
            Streamed->StuckCarsRemoved += Removal == sa::CarRemoval::Keep ? 1 : 0;
            continue;
        }
        if (Rate.Tick())
        {
            const int32 Before = Fade.alpha;
            Fade.alpha = sa::StepVehicleClumpAlpha(Fade.alpha, Fade.fadeOut);
            if (Before == 0 && Fade.alpha > 0 && !Fade.fadeOut)
            {
                // Evidence for the fade check: how far the car is from the camera when it starts
                // to appear, and whether it is in view then.
                const sa::Vector3 Camera = Inputs.camera.Position();
                const float FromCamera = std::sqrt((Position.x - Camera.x) * (Position.x - Camera.x) +
                    (Position.y - Camera.y) * (Position.y - Camera.y) + (Position.z - Camera.z) * (Position.z - Camera.z));
                UE_LOG(LogSaTraffic, Display, TEXT("Traffic: car %d starts fading in %.1f m from the camera, %s."),
                    Streamed->TrafficCars[Index].Id, FromCamera,
                    OnScreen ? TEXT("in view")
                    : SaRunParam(TEXT("SaCarFadeOutOfView")) ? TEXT("out of view (faded at every distance, -SaCarFadeOutOfView)")
                    : TEXT("out of view (drawn whole within the high-detail distance, as the executable)"));
                Streamed->TrafficCars[Index].bFadeStartedInView = OnScreen;
                Streamed->CarsFadeStartedInView += OnScreen ? 1 : 0;
                if (OnScreen && Streamed->FadeCaptureCar < 0 && Streamed->FadeCaptureShots == 0 &&
                    FParse::Param(SaCommandLine(), TEXT("SaCaptureCarFade")))
                {
                    Streamed->FadeCaptureCar = Streamed->TrafficCars[Index].Id;
                }
                Streamed->CarsFadeStartedOutOfView += OnScreen ? 0 : 1;
            }
        }
    }
    }
    // The same pass over the random cars that are not traffic: the scripts' released cars and
    // the cars the player left for another (bug 270).
    RemoveDistantParkedCars(Centre, Forward.z, Inputs);

    sa::CarCreationInputs In;
    In.playerCentre = Centre;
    In.cameraFrontXNorm = FrontLength > 0.f ? Forward.x / FrontLength : 0.f;
    In.cameraFrontYNorm = FrontLength > 0.f ? Forward.y / FrontLength : 1.f;
    In.cameraFrontZ = Forward.z;
    if (Vehicle && PlayerInVehicle)
    {
        In.playerVehicleMoveSpeed = Vehicle->Physics().moveSpeed;
    }
    // FindPlayerSpeed: the speed of the vehicle while the player drives, else of the ped.
    In.playerSpeed = Vehicle && PlayerInVehicle ? Vehicle->Physics().moveSpeed
        : PedActor ? PedPhysics.moveSpeed : sa::Vector3{};
    In.cameraPosition = Inputs.camera.Position();
    In.frameCounter = StepFrameCounter();
    In.timeInMs = Time.timeInMilliseconds;
    In.fewerCars = Zones.FewerCars();
    In.carDensityMultiplier = CarDensityMultiplier;      // CCarCtrl::CarDensityMultiplier
    In.cutsceneRunning = CutscenePlayer && CutscenePlayer->IsRunning(); // CCutsceneMgr::ms_running
    In.selection.police.currentLevel = static_cast<unsigned>(Streamed->PopZones.State().currentLevel);
    // CGame::currLevel for the plate back of the car models used from now on (bug 292).
    ASaVehicle::SetPlateLevel(static_cast<int32>(Streamed->PopZones.State().currentLevel));
    std::vector<int> ThemedLoadedCars;
    if (CheatGroup >= 0)
    {
        for (const int Model : Streamed->LoadedCars)
        {
            if (sa::CarGroupHasModel(Streamed->PopGroups, CheatGroup, Model)) ThemedLoadedCars.push_back(Model);
        }
        In.selection.loadedCars = std::span<const int>(ThemedLoadedCars.data(), ThemedLoadedCars.size());
    }
    else
    {
        In.selection.loadedCars = std::span<const int>(Streamed->LoadedCars.data(), Streamed->LoadedCars.size());
    }
    In.selection.emptyStreets = CheatActive(sa::cheat::ReducedTraffic); // 0x96917A, CCarCtrl::ChooseModel
    In.selection.gangWarActive = GangWarFightingGoingOn(); // CGangWars::GangWarFightingGoingOn 0x443AC0
    In.selection.gangsControlStreets = CheatActive(sa::cheat::GangLand); // 0x96915B, CCarCtrl::ChooseModel
    // The police cars of GenerateOneRandomCar (PoliceCars.h): the player's CWanted.
    if (WantedState)
    {
        const sa::WantedState& Wanted = WantedState->Wanted;
        In.police.wantedLevel = Wanted.wantedLevel;
        In.police.maxCopCarsInPursuit = Wanted.maxCopCarsInPursuit;
        In.police.numCopsInPursuit = Wanted.numCopsInPursuit;
        In.police.maxCopsInPursuit = Wanted.maxCopsInPursuit;
        In.selection.police.swatRequired = sa::WantedAreSwatRequired(Wanted);
        In.selection.police.fbiRequired = sa::WantedAreFbiRequired(Wanted);
        In.selection.police.armyRequired = sa::WantedAreArmyRequired(Wanted);
    }
    In.police.currentArea = CurrArea;
    In.police.gangWarFighting = GangWarFightingGoingOn();
    // CGameLogic::LaRiotsActiveHere: the riots of the scripts and the cheat are not fed (false).
    sa::CarCreationWorld World;
    World.modelIsBike = [this](std::int32_t Model)
    {
        const TSharedPtr<FSaVehicleModel>* Found = Streamed->CarModels.Find(Model);
        return Found && Found->IsValid() && (*Found)->IsBike;
    };
    World.modelMaxVelocity = [this](std::int32_t Model)
    {
        const TSharedPtr<FSaVehicleModel>* Found = Streamed->CarModels.Find(Model);
        if (!Found || !Found->IsValid() || !Streamed->VehicleData)
        {
            return 0.f;
        }
        const int Id = sa::HandlingDataMgr::GetHandlingId(TCHAR_TO_UTF8(*(*Found)->HandlingName));
        const sa::VehicleHandling* Handling =
            Id >= 0 ? Streamed->VehicleData->Handlings.GetVehiclePointer(static_cast<unsigned>(Id)) : nullptr;
        return Handling ? Handling->transmission.maxVelocity : 0.f;
    };
    World.isSphereVisible = [&Inputs](const sa::Vector3& Point, float Radius) { return Inputs.camera.IsSphereVisible(Point, Radius); };
    const auto ModelCollision = [this](std::int32_t Model) -> const sa::ColModel*
    {
        const TSharedPtr<FSaVehicleModel>* Found = Streamed->CarModels.Find(Model);
        return Found && Found->IsValid() ? &(*Found)->Setup.collision : nullptr;
    };
    World.modelRadius = [ModelCollision](std::int32_t Model)
    {
        const sa::ColModel* Col = ModelCollision(Model);
        return Col ? Col->sphereRadius : 0.f;
    };
    World.modelLength = [ModelCollision](std::int32_t Model)
    {
        const sa::ColModel* Col = ModelCollision(Model);
        return Col ? Col->boxMax.y - Col->boxMin.y : 0.f;
    };
    World.isAreaClear = [this](const sa::Vector3& Point, float Radius)
    {
        // CWorld::FindObjectsKindaColliding in 2D over the vehicles and peds.
        const auto Touches = [&Point, Radius](const sa::Vector3& Centre, float Bound)
        {
            const float Dx = Centre.x - Point.x, Dy = Centre.y - Point.y;
            return Dx * Dx + Dy * Dy < (Radius + Bound) * (Radius + Bound);
        };
        for (const FTrafficCar& Car : Streamed->TrafficCars)
        {
            if (const ASaVehicle* Actor = Car.Actor.Get(); Actor && Touches(Actor->Physics().matrix.position, BoundRadius(Actor->Physics())))
            {
                return false;
            }
        }
        if (Vehicle && Touches(Vehicle->Physics().matrix.position, BoundRadius(Vehicle->Physics())))
        {
            return false;
        }
        if (PedActor && Touches(PedPhysics.matrix.position, 1.f))
        {
            return false;
        }
        for (const sa::PopulationPed& Ped : Streamed->PedPopulation.Peds())
        {
            if (Touches(Ped.position, 1.f))
            {
                return false;
            }
        }
        return true;
    };
    const auto Create = [this, &Time](const sa::CarCreation& Creation)
    {
        const double SpawnStart = FPlatformTime::Seconds();
        CSV_SCOPED_TIMING_STAT(SaUnreal, TrafficCreate);
        SA_SYSTEM_SCOPE(Traffic);
        CSV_CUSTOM_STAT(SaUnreal, TrafficCarsCreated, 1, ECsvCustomStatOp::Accumulate);
        const TSharedPtr<FSaVehicleModel>* Model = Streamed->CarModels.Find(Creation.model);
        ASaVehicle* Car = nullptr;
        {
            CSV_SCOPED_TIMING_STAT(SaUnreal, TrafficSpawnActor);
            Car = Model ? GetWorld()->SpawnActor<ASaVehicle>() : nullptr;
        }
        if (!Car)
        {
            return false;
        }
        // 0x431719: the ground above or below the point (CWorld::ProcessVerticalLine 1000 m up
        // and down, the nearer hit); none, or one more than 7 m from the height between the
        // nodes, and the car is not made.
        float Base = 1.0e9f;
        {
            sa::ColPoint Hit;
            std::int32_t HitEntity = -1;
            const float Middle = Creation.position.z;
            if (Collision.ProcessVerticalLine(Creation.position, 1000.f, Hit, HitEntity, false, nullptr))
            {
                Base = Hit.point.z;
            }
            if (Collision.ProcessVerticalLine(Creation.position, -1000.f, Hit, HitEntity, false, nullptr) &&
                FMath::Abs(Hit.point.z - Middle) < FMath::Abs(Base - Middle))
            {
                Base = Hit.point.z;
            }
            if (Base == 1.0e9f || !(FMath::Abs(Base - Middle) <= 7.f))
            {
                Car->Destroy();
                return false;
            }
        }
        const float Heading = std::atan2(-Creation.forward.x, Creation.forward.y);
        // CVehicleModelInfo::ChooseVehicleColour: the model's next colour pair (ASaVehicle::Spawn).
        const int32 Colours = -1;
        FString Error;
        CSV_SCOPED_TIMING_STAT(SaUnreal, TrafficCarSpawn);
        if (!Car->Spawn(*Streamed->VehicleData, *Model, {Creation.position.x, Creation.position.y, Base}, Heading, Collision,
                GtaOrigin, Colours, Error))
        {
            UE_LOG(LogSaTraffic, Warning, TEXT("Traffic: model %d: %s"), Creation.model, *Error);
            Car->Destroy();
            return false;
        }
        sa::VehiclePhysicsState& State = Car->Physics();
        State.matrix.position.z = Base - State.collision.boxMin.z;
        Car->UpdateVisual();
        if (sa::PopulationModel* Info = Streamed->PopGroups.Model(Creation.model))
        {
            ++Info->references;
        }
        FTrafficCar& Entry = Streamed->TrafficCars.AddDefaulted_GetRef();
        Entry.Actor = Car;
        Entry.Model = Creation.model;
        Entry.Type = Creation.type;
        Entry.Pilot = Creation.pilot;
        Entry.Pilot.timeToStartMission = Time.timeInMilliseconds;
        Entry.Pilot.timeSwitchedToRealPhysics = Time.timeInMilliseconds;
        Entry.Id = ++Streamed->NextCarId;
        Entry.AudioKey = Car;
        // 0x431973: CVisibilityPlugins::SetClumpAlpha(clump, 0); UpdateClumpAlpha fades it in.
        Entry.Fade.alpha = 0;
        Car->SetClumpAlpha(0);
        // CVehicle::PreRender runs CalculateLightingFromCollision (0x6D648D) and the renderer
        // SetupLighting before every draw, the first included: a new car has its lights before it
        // is drawn, from m_anCollisionLighting's initial 0x48s (bug 160). The step's lighting
        // (FinishTrafficStep) reaches only cars that stepped, so a car made in this step is lit here.
        Car->CalculateLightingFromCollision(DNBalance);
        LightVehicle(*Car, sa::SetLightsWithTimeOfDayColour(TimeCycle, CoronasLightsMult(), GameWeather.State().lightningFlash));
        // 0x431917: a new traffic car is STATUS_SIMPLE - on rails, on the curve of its two links
        // (sa::CarRails). -SaTrafficPhysics (diagnostic) starts every car under real physics.
        const bool bPhysicsOnly = SaRunParam(TEXT("SaTrafficPhysics"));
        Entry.Rails.id = Entry.Id;
        Entry.Rails.model = Creation.model;
        Entry.Rails.entitySeed = static_cast<std::uint16_t>(Random.Next());  // CEntity::m_nRandomSeed
        // The CAutomobile constructor's hydraulics roll (after CEntity's seed, as the constructors
        // run) and GenerateOneRandomCar's Funhouse hydraulics (SaVehicleUpgrades.cpp).
        VehicleUpgradesService().OnAutomobileCreated(*Car);
        VehicleUpgradesService().OnRandomCarCreated(*Car, CheatActive(sa::cheat::Funhouse));
        Entry.Rails.boxMin = State.collision.boxMin;
        Entry.Rails.boxMax = State.collision.boxMax;
        Entry.Rails.heightAboveRoad = State.frontHeightAboveRoad;
        Entry.Rails.frontHeight = Base;
        Entry.Rails.rearHeight = Base;
        if (bPhysicsOnly)
        {
            Entry.Pilot.onRails = false;
        }
        if (Entry.Pilot.onRails)
        {
            State.moveSpeed = Creation.moveSpeed;
            State.status = 2;
            Car->bOnRails = true;
        }
        {
            CSV_SCOPED_TIMING_STAT(SaUnreal, TrafficCrew);
            CreateTrafficCrew(Entry, Creation.type);
        }
        ++Streamed->CarsCreated;
        // Evidence for the smoke log: how far the centre of the nearest other car is from the new
        // one (bounding spheres apart or not) and whether a car was created at this spot in the
        // last 5 s.
        float Nearest = 1.0e9f;
        bool Touching = false;
        const auto Other = [&](const ASaVehicle* Existing)
        {
            if (!Existing || Existing == Car)
            {
                return;
            }
            const sa::Vector3& P = Existing->Physics().matrix.position;
            const float D = std::sqrt((P.x - Creation.position.x) * (P.x - Creation.position.x) +
                                      (P.y - Creation.position.y) * (P.y - Creation.position.y));
            Nearest = FMath::Min(Nearest, D);
            Touching = Touching || D < Existing->Physics().collision.sphereRadius + State.collision.sphereRadius;
        };
        for (const FTrafficCar& Existing : Streamed->TrafficCars)
        {
            Other(Existing.Actor.Get());
        }
        Other(Vehicle.Get());
        bool Repeated = false;
        for (int32 I = Streamed->RecentCarSpawns.Num() - 1; I >= 0; --I)
        {
            const FVector4f& Spawn = Streamed->RecentCarSpawns[I];
            if (Time.timeInMilliseconds - static_cast<uint32>(Spawn.W) > 5000u)
            {
                Streamed->RecentCarSpawns.RemoveAtSwap(I);
                continue;
            }
            Repeated = Repeated || (FMath::Abs(Spawn.X - Creation.position.x) < 3.f && FMath::Abs(Spawn.Y - Creation.position.y) < 3.f);
        }
        Streamed->RecentCarSpawns.Add(FVector4f(Creation.position.x, Creation.position.y, Creation.position.z,
            static_cast<float>(Time.timeInMilliseconds)));
        Streamed->CarsCreatedTouching += Touching ? 1 : 0;
        Streamed->CarsCreatedRepeated += Repeated ? 1 : 0;
        UE_LOG(LogSaTraffic, Display,
            TEXT("Traffic: car %d (model %d) created at %.1f, %.1f, %.1f; nearest car %.1f m%s%s."), Streamed->NextCarId, Creation.model,
            Creation.position.x, Creation.position.y, Creation.position.z, Nearest,
            Touching ? TEXT(", BOUNDING SPHERES TOUCH") : TEXT(""), Repeated ? TEXT(", SAME SPOT WITHIN 5 S") : TEXT(""));
        Streamed->LongestCarSpawnMs = FMath::Max(Streamed->LongestCarSpawnMs, (FPlatformTime::Seconds() - SpawnStart) * 1000.0);
        return true;
    };
    // CCarCtrl::GenerateRandomCars tries once a frame (sim-rate: once per 30 FPS frame).
    if (Rate.Tick())
    {
        Streamed->Cars.GenerateRandomCars(In, Streamed->PopCycleData, Streamed->PopZones, Streamed->PopGroups, Streamed->Paths,
            World, Random, Create);
    }
    // CRoadBlocks::GenerateRoadBlocks and the road block cops of RemoveDistantCars (0x53C1C6).
    StepRoadBlocks();
}

void ASaBootstrapGameMode::RemoveDistantParkedCars(const sa::Vector3& Centre, float CameraFrontZ,
    const sa::RendererInputs& Inputs)
{
    for (auto It = RandomParkedCars.CreateIterator(); It; ++It)
    {
        ASaVehicle* Car = It.Key().Get();
        if (!Car)
        {
            It.RemoveCurrent();
            continue;
        }
        // CVehicle::CanBeDeleted: nobody getting in or out, no mission ped inside (the player
        // included). The player's own vehicle stays: the host keeps its session (a deviation,
        // docs/notes/population-control.ru.md).
        if (Car == Vehicle.Get() || (ScriptWorld && (ScriptWorld->IsMissionCar(Car) || ScriptWorld->CarHasScriptOccupant(Car))))
        {
            continue;
        }
        sa::VehicleFade& Fade = It.Value().Fade;
        const sa::Vector3 Position = Car->Physics().matrix.position;
        const bool OnScreen = Inputs.camera.IsSphereVisible(Position, BoundRadius(Car->Physics()));
        sa::CarRemoval Removal = sa::PossiblyRemoveVehicle(Fade, OnScreen, Position, Centre,
            sa::CarCtrl::RemovalDistance(OnScreen, CameraFrontZ, 1.f));
        // 0x4251A0: out of range, a vehicle of interest stays (IsThisVehicleInteresting comes
        // after the faded-out removal at 0x4251E5).
        if (Removal != sa::CarRemoval::Keep && !(Fade.fadeOut && Fade.alpha == 0) &&
            VehiclesOfInterest.IsInteresting(Car->GetUniqueID()))
        {
            Removal = sa::CarRemoval::Keep;
        }
        if (Removal == sa::CarRemoval::FadeOut)
        {
            Fade.fadeOut = true;
        }
        else if (Removal == sa::CarRemoval::Remove)
        {
            const float Distance = std::hypot(Position.x - Centre.x, Position.y - Centre.y);
            UE_LOG(LogSaTraffic, Display, TEXT("Traffic: random parked car %s removed %.1f m from the player at %.1f, %.1f, %.1f (CCarCtrl::PossiblyRemoveVehicle)."),
                *Car->Model().Name, Distance, Position.x, Position.y, Position.z);
            It.RemoveCurrent();
            if (ScriptWorld)
            {
                ScriptWorld->ForgetCarActor(Car);
            }
            ++RandomParkedCarsRemoved;
            Car->Destroy(); // VehicleEndPlay: CAEVehicleAudioEntity::Terminate
            continue;
        }
        if (Fade.fadeOut && Rate.Tick())
        {
            // CVehicle::UpdateClumpAlpha.
            Fade.alpha = sa::StepVehicleClumpAlpha(Fade.alpha, true);
            Car->SetClumpAlpha(Fade.alpha);
        }
    }
}

bool ASaBootstrapGameMode::TrafficStepsNow() const
{
    // As StepStreamedWorld reaches UpdateTraffic.
    return Streamer && bStreamSceneLoaded && Streamed && Streamed->bHasInputs && Streamed->bPopulationReady &&
        Streamed->VehicleData && !Timer.State().userPause;
}

void ASaBootstrapGameMode::StepTrafficControl()
{
    TrafficStepped.Reset();
    if (!TrafficStepsNow())
    {
        return;
    }
    const sa::TimerState& Time = Timer.State();
    // CWorld::Process for the ambient cars: CAutomobile::ProcessAI's STATUS_PHYSICS branch
    // steers them with CCarCtrl::SteerAICarWithPhysics along the car paths, then
    // CVehicle::PreRender's lighting and the frames DrawTraffic draws between.
    std::vector<sa::TrafficCar> Others;
    Others.reserve(Streamed->TrafficCars.Num() + 1);
    for (const FTrafficCar& Entry : Streamed->TrafficCars)
    {
        if (const ASaVehicle* Car = Entry.Actor.Get())
        {
            Others.push_back(sa::TrafficCarFromVehicle(Car->Physics(), Entry.Id, Entry.Pilot.timeSwitchedToRealPhysics, false));
        }
    }
    if (Vehicle)
    {
        Others.push_back(sa::TrafficCarFromVehicle(Vehicle->Physics(), 0, 0, true));
    }
    // CCarCtrl::SlowCarDownForCarsSectorList (0x432420) takes every vehicle of the sector lists,
    // whatever its status: the script cars too, driven by their tasks or played back from a
    // recording (bug 8: the drivers did not see them and ran into a car in the oncoming lane).
    Streamed->ScriptCarsSeenByTraffic = 0;
    for (auto It = Streamed->ScriptCarsSeen.CreateIterator(); It; ++It)
    {
        if (!It.Key().IsValid() || !ScriptCars.Contains(It.Key().Get()))
        {
            It.RemoveCurrent();
        }
    }
    for (ASaVehicle* Car : ScriptCars)
    {
        if (!Car || Car == Vehicle.Get() || IsTrafficCar(Car))
        {
            continue;
        }
        FStreamedState::FScriptCarSeen* Seen = Streamed->ScriptCarsSeen.Find(Car);
        if (!Seen)
        {
            Seen = &Streamed->ScriptCarsSeen.Add(Car, FStreamedState::FScriptCarSeen{++Streamed->NextCarId, Time.timeInMilliseconds});
        }
        sa::NoteVehicleProgress(Car->Physics().moveSpeed, Seen->LastMoved, Time.timeInMilliseconds);
        Others.push_back(sa::TrafficCarFromVehicle(Car->Physics(), Seen->Id, Seen->LastMoved, false));
        ++Streamed->ScriptCarsSeenByTraffic;
    }
    std::vector<sa::TrafficPed> Walkers;
    for (const sa::PopulationPed& Ped : Streamed->PedPopulation.Peds())
    {
        Walkers.push_back({Ped.position});
    }
    if (PedActor && !PlayerInVehicle)
    {
        Walkers.push_back({PedPhysics.matrix.position});
    }
    sa::CarAIInputs Ai;
    Ai.timeInMs = Time.timeInMilliseconds;
    // CTrafficLights::LightForCars1/2: green with CGameLogic::LaRiotsActiveHere or the GreenLights flag 0x96914E.
    Ai.greenLights = LaRiotsActiveHere() || CheatActive(sa::cheat::GreenLights);
    Ai.frameCounter = StepFrameCounter();
    Ai.timeStep = Time.timeStep;
    // -SaTrafficBlind (diagnostic): the drivers do not see the other cars, so they run into each
    // other and only the collisions between the vehicles keep them apart.
    const bool bBlind = SaRunParam(TEXT("SaTrafficBlind"));
    if (!bBlind)
    {
        Ai.cars = Others;
    }
    Ai.peds = Walkers;
    sa::VehicleFrameInput Step;
    Step.timeStep = Time.timeStep;
    Step.timeInMilliseconds = Time.timeInMilliseconds;
    Step.frameCounter = Time.frameCounter;
    Step.rate = Rate;
    Step.wetRoads = GameWeather.State().wetRoads;
    Step.aiDriven = true;
    Step.notPlayerVehicle = true;
    Step.perfectHandling = CheatActive(sa::cheat::PerfectHandling);
    Step.allCarsHaveNitro = CheatActive(sa::cheat::AllCarsHaveNitro);
    Step.carsFly = CheatActive(sa::cheat::CarsFly);
    Step.boatsFly = CheatActive(sa::cheat::BoatsFly);
    CSV_SCOPED_TIMING_STAT(SaUnreal, TrafficCarsStep);
    SA_SYSTEM_SCOPE(Traffic);
    for (int32 Index = 0; Index < Streamed->TrafficCars.Num(); ++Index)
    {
        FTrafficCar& Entry = Streamed->TrafficCars[Index];
        ASaVehicle* Car = Entry.Actor.Get();
        if (!Car)
        {
            continue;
        }
        sa::VehiclePhysicsState& State = Car->Physics();
        // Off the rails: STATUS_PHYSICS, which the host's cars keep as status 0
        // (docs/notes/vehicle-ingame.ru.md).
        const auto OffRails = [&Entry, &State, Car]()
        {
            Entry.Pilot.onRails = false;
            State.status = 0;
            Car->bOnRails = false;
        };
        if (Entry.Pilot.onRails && State.status != 2)
        {
            // Another vehicle's collision pass (0x54C8E7) or a ped (0x54C91B) hit the car:
            // CCarCtrl::SwitchVehicleToRealPhysics.
            sa::CarAI::SwitchVehicleToRealPhysics(Entry.Pilot, Time.timeInMilliseconds);
            OffRails();
            ++Streamed->CarsOffRailsHit;
        }
        // CAutomobile::ProcessControl starts with CAEVehicleAudioEntity::Service (0x6B18F1);
        // CAutomobile::ProcessAI then clears the honk flags (0x6B4811) before the AI runs.
        ServeTrafficAudio(Entry, *Car);
        Entry.Pilot.honkAtCar = false;
        Entry.Pilot.honkAtPed = false;
        sa::CarAIState CarState;
        CarState.physics = !Entry.Pilot.onRails;
        CarState.id = Entry.Id;
        CarState.model = Entry.Model;
        CarState.position = State.matrix.position;
        CarState.forward = State.matrix.forward;
        CarState.moveSpeed = State.moveSpeed;
        CarState.boxMin = State.collision.boxMin;
        CarState.boxMax = State.collision.boxMax;
        sa::CarAI::UpdateCarAI(CarState, Entry.Pilot, Time.timeInMilliseconds);
        FTrafficStepped& Stepped = TrafficStepped.AddDefaulted_GetRef();
        Stepped.Index = Index;
        Stepped.Id = Entry.Id;
        Stepped.Before = State.matrix.position;
        if (Entry.Pilot.onRails)
        {
            // CAutomobile::ProcessControl of a STATUS_SIMPLE car (0x6B1E6F):
            // CCarCtrl::UpdateCarOnRails puts it on its curve, its wheels turn with its speed
            // and its physics does not run.
            Stepped.bRails = true;
            Entry.Rails.matrix = State.matrix;
            Entry.Rails.moveSpeed = State.moveSpeed;
            sa::CarRails::UpdateCarOnRails(Streamed->Paths, Collision, Entry.Rails, Entry.Pilot, Ai, Random);
            ++Streamed->CarStepsOnRails;
            if (!Entry.Pilot.onRails)
            {
                // The route turned back (PickNextNodeRandomly, 0x42E4E0).
                OffRails();
                ++Streamed->CarsOffRailsTurn;
            }
            else
            {
                State.matrix = Entry.Rails.matrix;
                State.moveSpeed = Entry.Rails.moveSpeed;
                // 0x6B521F: CalculateGearForSimpleCar after UpdateCarOnRails (SaBootstrapSimpleCarGear.cpp).
                StepSimpleCarGear(Entry, *Car);
                State.turnSpeed = {};
                State.steerAngle = Entry.Rails.steerAngle;
                State.collisionLighting = Entry.Rails.collisionLighting;
                Car->LastStepFrame = Time.frameCounter;
                Car->bSafeAfterStep = true;
                State.entityFlags |= sa::VehicleEntityFlag::kIsInSafePosition;
                if (sa::VehiclePhysicsWorld* CarWorld = Car->PhysicsWorld())
                {
                    CarWorld->StepOnRails(State);
                    // CPhysical::ProcessCollisionSectorList_SimpleCar (0x54CFF0): touching a
                    // vehicle puts the car under real physics, and its collision passes answer
                    // the touch in this step, with the other vehicles' (StepVehiclesJointly).
                    if (CarWorld->SimpleCarTouchesVehicle(State))
                    {
                        sa::CarAI::SwitchVehicleToRealPhysics(Entry.Pilot, Time.timeInMilliseconds);
                        OffRails();
                        ++Streamed->CarsOffRailsHit;
                        CarWorld->timeStep = Time.timeStep;
                        CarWorld->timeInMilliseconds = Time.timeInMilliseconds;
                        CarWorld->frameCounter = Time.frameCounter;
                        State.entityFlags &= ~sa::VehicleEntityFlag::kIsInSafePosition;
                        JointVehicles.Add({Car, false});
                    }
                }
            }
            // The STATUS_SIMPLE branch of ProcessAI ends with PlayHornIfNecessary and
            // ReduceHornCounter (a car the step put under physics reads alike: the horn
            // tests only STATUS_SIMPLE or STATUS_PHYSICS, and STATUS_WRECKED).
            TrafficHorn(Entry, 2);
            if (Rate.Tick())
            {
                sa::CarHorn::ReduceHornCounter(Entry.Horn);
            }
            continue;
        }
        ++Streamed->CarStepsPhysics;
        const sa::CarAIControls Controls = sa::CarAI::SteerAICarWithPhysics(Streamed->Paths, CarState, Entry.Pilot, Ai, Random);
        Step.aiSteerAngle = Controls.steerAngle;
        Step.aiGasPedal = Controls.gasPedal;
        Step.aiBrakePedal = Controls.brakePedal;
        Step.aiHandbrake = Controls.handbrake;
        // ProcessAI's STATUS_PHYSICS branch: PlayHornIfNecessary after the steering
        // (CCarCtrl::ReconsiderRoute between them is not ported).
        TrafficHorn(Entry, 3);
        if (Car->StepControl(Step))
        {
            JointVehicles.Add({Car, true});
        }
        else
        {
            Car->FinishStep();
        }
        // ProcessControl, after the wheels (0x6B2B6B): a vehicle not the player's counts its
        // horn down when no alarm sounds.
        if (Rate.Tick() && sa::CarHorn::CanUpdateHornCounter(Entry.Horn, 3))
        {
            sa::CarHorn::ReduceHornCounter(Entry.Horn);
        }
    }
}

void ASaBootstrapGameMode::FinishTrafficStep()
{
    if (TrafficStepped.IsEmpty() || !Streamed)
    {
        TrafficStepped.Reset();
        return;
    }
    // CVehicle::PreRender's lighting and the frames DrawTraffic draws between.
    const sa::FrameLights Frame = sa::SetLightsWithTimeOfDayColour(TimeCycle, CoronasLightsMult(), GameWeather.State().lightningFlash);
    for (const FTrafficStepped& Stepped : TrafficStepped)
    {
        if (!Streamed->TrafficCars.IsValidIndex(Stepped.Index) || Streamed->TrafficCars[Stepped.Index].Id != Stepped.Id)
        {
            continue;
        }
        FTrafficCar& Entry = Streamed->TrafficCars[Stepped.Index];
        ASaVehicle* Car = Entry.Actor.Get();
        if (!Car)
        {
            continue;
        }
        const sa::Vector3& Before = Stepped.Before;
        const sa::Vector3 After = Car->Physics().matrix.position;
        Streamed->CarDistance += std::sqrt((After.x - Before.x) * (After.x - Before.x) + (After.y - Before.y) * (After.y - Before.y));
        Car->CalculateLightingFromCollision(DNBalance);
        Car->SnapshotVisual();
        StepTrafficCrew(Entry, static_cast<float>(StepSeconds()));
        // CVehicle::SetupLighting with this car's contact surface brightness.
        LightVehicle(*Car, Frame);
    }
    TrafficStepped.Reset();
    CSV_SCOPED_TIMING_STAT(SaUnreal, TrafficOverlaps);
    LogTrafficOverlaps();
}

void ASaBootstrapGameMode::ServeTrafficAudio(FTrafficCar& Entry, ASaVehicle& Car)
{
    if (!Audio)
    {
        return;
    }
    sa::VehiclePhysicsState& State = Car.Physics();
    // The host keeps STATUS_PHYSICS as status 0 for its cars (docs/notes/vehicle-ingame.ru.md).
    const std::uint8_t Status = Entry.Pilot.onRails ? 2 : State.status == 4 || State.status == 5 ? State.status : 3;
    Audio->TrafficVehicle(Entry.AudioKey, State, Car.Handling().transmission, Status, Entry.Pilot.speed, Entry.Horn);
}

void ASaBootstrapGameMode::TrafficHorn(FTrafficCar& Entry, std::uint8_t Status)
{
    // The horn's timer and counter count calls, one a frame: with sim-rate one per 30 FPS frame.
    if (!Rate.Tick())
    {
        return;
    }
    const sa::CarHornResult Horn = sa::CarHorn::PlayHornIfNecessary(Streamed->Paths.Areas(), Entry.Horn, Entry.Pilot, Status,
        Entry.Crew.driver.has_value(), [this] { return Random.Next(); });
    if (Horn.hornStarted)
    {
        ++Streamed->CarHornsStarted;
    }
    if (Horn.driverSays)
    {
        // CAutomobile::PlayCarHorn (0x6A37EE, 0x6A3812): the driver's CPed::Say(CTX_GLOBAL_BLOCKED).
        AmbientPedSay(TrafficOccupantId(Entry.Id, -1), sa::speech_context::kBlocked);
    }
}

// Evidence for the smoke log that cars keep out of each other: every pair of cars (the traffic
// and the player car) once a step - the closest centres, the pairs whose bounding spheres
// intersect and the pairs whose collision boxes (oriented, in the plane, with overlapping
// heights) do.
void ASaBootstrapGameMode::LogTrafficOverlaps()
{
    TArray<ASaVehicle*, TInlineAllocator<64>> Cars;
    TArray<int32, TInlineAllocator<64>> Ids;
    for (const FTrafficCar& Entry : Streamed->TrafficCars)
    {
        if (ASaVehicle* Car = Entry.Actor.Get())
        {
            Cars.Add(Car);
            Ids.Add(Entry.Id);
        }
    }
    if (Vehicle)
    {
        Cars.Add(Vehicle.Get());
        Ids.Add(0);
    }
    const auto BoxesOverlap = [](const sa::VehiclePhysicsState& A, const sa::VehiclePhysicsState& B, float& Depth)
    {
        // Separating axes: the right and forward of each, in the plane.
        Depth = 1.0e9f;
        const sa::VehiclePhysicsState* Both[2] = {&A, &B};
        for (int32 Which = 0; Which < 2; ++Which)
        {
            for (int32 Axis = 0; Axis < 2; ++Axis)
            {
                const sa::Vector3& Dir = Axis == 0 ? Both[Which]->matrix.right : Both[Which]->matrix.forward;
                const float Length = std::sqrt(Dir.x * Dir.x + Dir.y * Dir.y);
                if (Length <= 0.f)
                {
                    continue;
                }
                const float Nx = Dir.x / Length, Ny = Dir.y / Length;
                float Low[2], High[2];
                for (int32 Car = 0; Car < 2; ++Car)
                {
                    const sa::VehiclePhysicsState& S = *Both[Car];
                    Low[Car] = 1.0e9f;
                    High[Car] = -1.0e9f;
                    for (int32 Corner = 0; Corner < 4; ++Corner)
                    {
                        const float Lx = Corner & 1 ? S.collision.boxMax.x : S.collision.boxMin.x;
                        const float Ly = Corner & 2 ? S.collision.boxMax.y : S.collision.boxMin.y;
                        const float X = S.matrix.position.x + S.matrix.right.x * Lx + S.matrix.forward.x * Ly;
                        const float Y = S.matrix.position.y + S.matrix.right.y * Lx + S.matrix.forward.y * Ly;
                        const float Dot = X * Nx + Y * Ny;
                        Low[Car] = FMath::Min(Low[Car], Dot);
                        High[Car] = FMath::Max(High[Car], Dot);
                    }
                }
                const float Overlap = FMath::Min(High[0], High[1]) - FMath::Max(Low[0], Low[1]);
                if (Overlap <= 0.f)
                {
                    return false;
                }
                Depth = FMath::Min(Depth, Overlap);
            }
        }
        const float ZLow = FMath::Max(A.matrix.position.z + A.collision.boxMin.z, B.matrix.position.z + B.collision.boxMin.z);
        const float ZHigh = FMath::Min(A.matrix.position.z + A.collision.boxMax.z, B.matrix.position.z + B.collision.boxMax.z);
        return ZHigh > ZLow;
    };
    for (int32 I = 0; I < Cars.Num(); ++I)
    {
        for (int32 J = I + 1; J < Cars.Num(); ++J)
        {
            const sa::VehiclePhysicsState& A = Cars[I]->Physics();
            const sa::VehiclePhysicsState& B = Cars[J]->Physics();
            const sa::Vector3 Ca = sa::TransformPoint(A.matrix, A.collision.sphereCentre);
            const sa::Vector3 Cb = sa::TransformPoint(B.matrix, B.collision.sphereCentre);
            const float Distance = std::sqrt((Ca.x - Cb.x) * (Ca.x - Cb.x) + (Ca.y - Cb.y) * (Ca.y - Cb.y) +
                                             (Ca.z - Cb.z) * (Ca.z - Cb.z));
            Streamed->ClosestCarPair = FMath::Min(Streamed->ClosestCarPair, Distance);
            // -SaTrafficPairs (diagnostic): every pair closer than 9 m, each fifth step, with
            // the heights and the pitch.
            const bool bPairs = SaRunParam(TEXT("SaTrafficPairs"));
            if (bPairs && Distance < 9.f && Timer.State().frameCounter % 5 == 0)
            {
                UE_LOG(LogSaTraffic, Display,
                    TEXT("Pair %d (%.1f, %.1f, %.2f; fwd %.2f %.2f %.2f; up.z %.2f; v %.3f %.3f %.3f; gas %.2f brake %.2f) %d (%.1f, %.1f, %.2f; fwd %.2f %.2f %.2f; up.z %.2f; v %.3f %.3f %.3f; gas %.2f brake %.2f) d %.2f"),
                    Ids[I], A.matrix.position.x, A.matrix.position.y, A.matrix.position.z, A.matrix.forward.x, A.matrix.forward.y,
                    A.matrix.forward.z, A.matrix.up.z, A.moveSpeed.x, A.moveSpeed.y, A.moveSpeed.z, A.gasPedal, A.brakePedal,
                    Ids[J], B.matrix.position.x, B.matrix.position.y, B.matrix.position.z, B.matrix.forward.x, B.matrix.forward.y,
                    B.matrix.forward.z, B.matrix.up.z, B.moveSpeed.x, B.moveSpeed.y, B.moveSpeed.z, B.gasPedal, B.brakePedal,
                    Distance);
            }
            if (Distance >= A.collision.sphereRadius + B.collision.sphereRadius)
            {
                continue;
            }
            ++Streamed->CarPairStepsSpheres;
            float Depth = 0.f;
            if (!BoxesOverlap(A, B, Depth))
            {
                continue;
            }
            ++Streamed->CarPairStepsBoxes;
            Streamed->DeepestCarOverlap = FMath::Max(Streamed->DeepestCarOverlap, Depth);
            // The bounding boxes are wider than the bodies: the collision models themselves
            // (CCollision::ProcessColModels, the test the physics runs) and how deep they are in.
            sa::VehiclePhysicsState& Ma = Cars[I]->Physics();
            sa::VehiclePhysicsState& Mb = Cars[J]->Physics();
            std::array<sa::ColPoint, 32> Points;
            const int Hits = sa::ProcessColModels(Ma.matrix, Ma.collisionWithoutLines, Mb.matrix, Mb.collisionWithoutLines,
                Points, nullptr, nullptr, false);
            float Deepest = 0.f;
            for (int Hit = 0; Hit < Hits; ++Hit)
            {
                Deepest = FMath::Max(Deepest, Points[static_cast<std::size_t>(Hit)].depth);
            }
            if (Hits > 0)
            {
                ++Streamed->CarPairStepsModels;
                Streamed->DeepestCarPenetration = FMath::Max(Streamed->DeepestCarPenetration, Deepest);
            }
            // A line for every step the models are in each other (none is expected: a collision
            // pass that hits puts the car back), and now and then one for boxes that only overlap.
            if ((Hits > 0 || Streamed->CarPairStepsBoxes % 100 == 1) && Streamed->CarOverlapsLogged < 60)
            {
                ++Streamed->CarOverlapsLogged;
                UE_LOG(LogSaTraffic, Display,
                    TEXT("Traffic: cars %d at %.1f, %.1f (heading %.0f, speed %.3f) and %d at %.1f, %.1f (heading %.0f, speed %.3f): boxes overlap by %.2f m, centres %.2f m apart, collision models %s (%d points, deepest %.3f m)."),
                    Ids[I], A.matrix.position.x, A.matrix.position.y,
                    FMath::RadiansToDegrees(std::atan2(-A.matrix.forward.x, A.matrix.forward.y)),
                    std::sqrt(A.moveSpeed.x * A.moveSpeed.x + A.moveSpeed.y * A.moveSpeed.y),
                    Ids[J], B.matrix.position.x, B.matrix.position.y,
                    FMath::RadiansToDegrees(std::atan2(-B.matrix.forward.x, B.matrix.forward.y)),
                    std::sqrt(B.moveSpeed.x * B.moveSpeed.x + B.moveSpeed.y * B.moveSpeed.y), Depth, Distance,
                    Hits > 0 ? TEXT("TOUCH") : TEXT("apart"), Hits, Deepest);
            }
        }
    }
    // The records the cars keep of touching another vehicle this step.
    for (const ASaVehicle* Car : Cars)
    {
        const sa::VehiclePhysicsState& S = Car->Physics();
        for (std::uint8_t I = 0; I < S.numEntitiesCollided && I < S.collidedEntities.size(); ++I)
        {
            if (S.collidedEntities[I] >= 0 && Collision.KindAt(S.collidedEntities[I]) == sa::CollisionWorld::EntityKind::Vehicle)
            {
                ++VehicleContacts;
                break;
            }
        }
    }
}

void ASaBootstrapGameMode::AimTrafficFadeCapture()
{
    if (!Streamed || Streamed->FadeCaptureCar < 0)
    {
        return;
    }
    for (const FTrafficCar& Entry : Streamed->TrafficCars)
    {
        const ASaVehicle* Car = Entry.Actor.Get();
        if (!Car || Entry.Id != Streamed->FadeCaptureCar)
        {
            continue;
        }
        const sa::Matrix& M = Car->Physics().matrix;
        const auto ToUnreal = [this](const sa::Vector3& G)
        {
            return FVector((G.x - GtaOrigin.x) * 100.0, -(G.y - GtaOrigin.y) * 100.0, (G.z - GtaOrigin.z) * 100.0);
        };
        const sa::Vector3 P = M.position;
        const FVector Target = ToUnreal(P);
        const FVector Eye = ToUnreal({P.x + M.forward.x * 10.f - M.right.x * 6.f, P.y + M.forward.y * 10.f - M.right.y * 6.f,
            P.z + 2.5f});
        ApplyCameraView(Eye, (Target - Eye).Rotation(), 70.f);
        return;
    }
}

bool SaCarFadeExe()
{
    const bool bExe = SaRunParam(TEXT("SaCarFadeExe"));
    return bExe;
}

void ASaBootstrapGameMode::DrawTraffic(float Alpha)
{
    if (!Streamed)
    {
        return;
    }
    // The clump alpha as the executable draws it (sa::VehicleDrawnAlpha): by default at every
    // distance; with -SaCarFadeExe only beyond the high-detail distance, as the "really low
    // detail" model the port does not draw would.
    const sa::Vector3 View = DrawnCameraPosition;
    for (const FTrafficCar& Entry : Streamed->TrafficCars)
    {
        if (ASaVehicle* Car = Entry.Actor.Get())
        {
            Car->DrawVisual(Alpha);
            const sa::Vector3& P = Car->Physics().matrix.position;
            const float DistanceSquared = (P.x - View.x) * (P.x - View.x) + (P.y - View.y) * (P.y - View.y) + (P.z - View.z) * (P.z - View.z);
            // Bug 336: a car created out of view (CCarCtrl's 38-45 m ring, mostly behind the
            // player) fades in where the executable draws it opaque (its high detail ignores the
            // clump alpha below ~99 m). The smooth fade at every distance (ADR 0027) is kept for
            // the cars whose fade began in view; the others take the executable's rule, or a look
            // back showed them half transparent, part by part. -SaCarFadeOutOfView: as before.
            const bool bAllDistances = !SaCarFadeExe() && (Entry.bFadeStartedInView || SaRunParam(TEXT("SaCarFadeOutOfView")));
            Car->SetClumpAlpha(sa::VehicleDrawnAlpha(Entry.Fade.alpha, DistanceSquared, 1.f, bAllDistances));
            // -SaCaptureCarFade: a picture whenever the watched car's drawn alpha changes, the
            // frame series of its fade (Saved/Screenshots/<capture name>_carfade_NN.png).
            if (Entry.Id == Streamed->FadeCaptureCar && Car->ClumpAlpha() != Streamed->FadeCaptureAlpha &&
                !FScreenshotRequest::IsScreenshotRequested())
            {
                FString CaptureName = TEXT("traffic");
                FParse::Value(SaCommandLine(), TEXT("SaCaptureName="), CaptureName);
                FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots") /
                    FString::Printf(TEXT("%s_carfade_%02d.png"), *CaptureName, Streamed->FadeCaptureShots), false, false);
                UE_LOG(LogSaTraffic, Display, TEXT("Traffic: fade capture %02d: car %d drawn at alpha %d, %.1f m from the camera."),
                    Streamed->FadeCaptureShots, Entry.Id, Car->ClumpAlpha(), std::sqrt(DistanceSquared));
                Streamed->FadeCaptureAlpha = Car->ClumpAlpha();
                ++Streamed->FadeCaptureShots;
            }
            else if (Entry.Id == Streamed->FadeCaptureCar && Streamed->FadeCaptureAlpha >= 255 &&
                !FScreenshotRequest::IsScreenshotRequested())
            {
                // The picture at 255 is taken: the game's camera again.
                Streamed->FadeCaptureCar = -1;
            }
        }
    }
    PlaceTrafficCrewCamera();
}
