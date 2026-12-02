// The vehicles' particles and skidmarks (docs/notes/vehicle-fx.ru.md): CSkidmarks::Update in
// CGame::Process, then the particle part of each car's and bike's PreRender (VehicleFx.h): the
// wheels' dust, sand, grass, mud, water and smoke (cars and bikes), burst-wheel sparks, the
// skidmarks, rain splashing on the body, the exhaust and the overheating engine's smoke. The particles go to the FX manager's static
// systems (SaBootstrapExplosions.cpp); the skidmarks are drawn as one strip mesh with
// particleskid.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "SaVehicle.h"
#include "SaVehicleContent.h"
#include "SaRenderOnly.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaVehicleFx, Log, All);

namespace
{
// CVehicle::m_nVehicleSubClass of a vehicle the port runs: the automobile subclasses by model
// (VEHICLE_MTRUCK 1 for the monster trucks, VEHICLE_QUAD 2 for the quad), bike 9, BMX 10.
std::int32_t SubClassOf(const sa::VehiclePhysicsState& State)
{
    switch (State.kind)
    {
    case sa::VehicleKind::Bike: return 9;
    case sa::VehicleKind::Bmx: return 10;
    case sa::VehicleKind::Boat: return 5;
    case sa::VehicleKind::Heli: return 3;
    case sa::VehicleKind::Plane: return 4;
    default: break;
    }
    const std::int16_t Model = static_cast<std::int16_t>(State.modelId);
    if (Model == 444 || Model == 556 || Model == 557)
    {
        return 1;
    }
    return Model == 471 ? 2 : 0;
}
}

void ASaBootstrapGameMode::StepVehicleFx()
{
    const sa::TimerState& Time = Timer.State();
    // CGame::Process: CSkidmarks::Update, before this step's PreRender registers new parts. Both
    // run once a 30 FPS frame of the executable: with sim-rate an Update on the step between two
    // registrations found every mark not registered since the last Update, faded it and the next
    // RegisterOne began a new mark of no parts, so no strip was ever drawn (bug 108).
    if (Rate.Tick())
    {
        Skidmarks.Update(Time.timeInMilliseconds);
    }

    // -SaFxProbe=blood,x,y,z,dx,dy,dz,count,brightness,every: Fx_c::AddBlood at a fixed place every
    // `every` 30 FPS frames, as tools/fx-probe (FxProbe.asi) makes the original game do, for frames
    // of the same effect in both (docs/notes/weapon-fx.ru.md).
    if (Rate.Tick())
    {
        FString Probe;
        TArray<FString> Parts;
        if (FParse::Value(SaCommandLine(), TEXT("SaFxProbe="), Probe, false) && Probe.ParseIntoArray(Parts, TEXT(",")) == 10 &&
            Parts[0] == TEXT("blood"))
        {
            const int32 Every = FMath::Max(1, FCString::Atoi(*Parts[9]));
            if (++FxProbeFrames % Every == 0)
            {
                const sa::Vector3 At{FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]), FCString::Atof(*Parts[3])};
                const sa::Vector3 Dir{FCString::Atof(*Parts[4]), FCString::Atof(*Parts[5]), FCString::Atof(*Parts[6])};
                AddBlood(At, Dir, FCString::Atoi(*Parts[7]), FCString::Atof(*Parts[8]), TEXT("probe"));
            }
        }
    }

    // -SaVehicleHealth=h: the test car's health once it exists (a damaged car for the smoke).
    float TestHealth = 0.f;
    if (!bVehicleFxHealthSet && Vehicle && FParse::Value(SaCommandLine(), TEXT("SaVehicleHealth="), TestHealth))
    {
        bVehicleFxHealthSet = true;
        Vehicle->Physics().health = TestHealth;
        UE_LOG(LogSaVehicleFx, Display, TEXT("VehicleFx: the test car's health set to %.0f."), TestHealth);
    }

    // -SaVehicleDoorDamage=b,o,lf,rf,lr,rr: the test car's door states (0 intact, 1 swinging,
    // 2 bashed, 3 bashed and swinging, 4 missing) once it exists, through SetDoorDamage without
    // the flying component (bug 288: a loose bonnet is 3,0,0,0,0,0).
    FString DoorDamage;
    if (!bVehicleDoorDamageSet && Vehicle && FParse::Value(SaCommandLine(), TEXT("SaVehicleDoorDamage="), DoorDamage))
    {
        bVehicleDoorDamageSet = true;
        TArray<FString> States;
        DoorDamage.ParseIntoArray(States, TEXT(","));
        for (int32 Door = 0; Door < States.Num() && Door < 6; ++Door)
        {
            Vehicle->TestDoorDamage(Door, FCString::Atoi(*States[Door]));
        }
    }

    sa::vehfx::World& W = VehicleFxWorld;
    const sa::WeatherState& Weather = GameWeather.State();
    W.camera = DrawnCameraPosition;          // TheCamera's position of the last drawn frame
    W.timeInMilliseconds = Time.timeInMilliseconds;
    // CVehicle::PreRender runs once a drawn frame of the exe: with sim-rate (docs/notes/sim-rate.ru.md)
    // the particles and skidmark parts are made once per 30 FPS frame, with that frame's time
    // step and frame counter (HighFpsFixes particleEmissionRate).
    W.frameCounter = StepFrameCounter();
    W.timeStep = Rate.scaled ? Time.timeStep / Rate.frames : Time.timeStep;
    W.wetRoads = Weather.wetRoads;
    W.rain = Weather.rain;
    W.area = CurrArea;
    W.playerVehicle = PlayerInVehicle && Vehicle;
    W.camNoRain = Zones.CamNoRain();
    W.playerNoRain = Zones.PlayerNoRain();
    W.skidmarks = &Skidmarks;
    if (const sa::fx::Manager* M = VehicleFxManager())
    {
        W.fxQuality = M->fxQuality;
    }
    if (!W.rand)
    {
        W.rand = [] { return static_cast<std::int32_t>(FMath::Rand() & 0x7FFF); };
        W.addParticle = [this](const sa::vehfx::Particle& P) { AddVehicleParticle(P); };
        W.sphereVisible = [this](const sa::Vector3& Centre, float Radius) { return VehicleFxSphereVisible(Centre, Radius); };
        W.play = [this](std::int32_t System) { PlayVehicleFxSystem(System); };
    }
    const sa::WaterWaveInputs Waves{Time.timeInMilliseconds, 0, Weather.wavyness, Weather.sunGlare};
    W.waterLevel = [this, Waves](const sa::Vector3& At, float& Level)
    {
        return WaterLoaded && Water.GetWaterLevel(At, Level, true, Waves);
    };
    W.kill = [this](std::int32_t System) { if (sa::fx::Manager* M = VehicleFxManager()) { M->Kill(System); } };
    W.setConstTime = [this](std::int32_t System, bool bOn, float T) { if (sa::fx::Manager* M = VehicleFxManager()) { M->SetConstTime(System, bOn, T); } };
    W.setVelAdd = [this](std::int32_t System, const sa::Vector3& V) { if (sa::fx::Manager* M = VehicleFxManager()) { M->SetVelAdd(System, V); } };

    int32 Smoking = 0;
    int32 Vehicles = 0;
    // The vehicles CWorld holds: the test car, the traffic and the scripts' cars (as SyncPedVehicles).
    TArray<ASaVehicle*, TInlineAllocator<64>> Cars;
    if (Vehicle)
    {
        Cars.Add(Vehicle.Get());
    }
    if (Streamed)
    {
        for (const FTrafficCar& Entry : Streamed->TrafficCars)
        {
            if (ASaVehicle* Car = Entry.Actor.Get())
            {
                Cars.AddUnique(Car);
            }
        }
    }
    for (ASaVehicle* Car : ScriptCars)
    {
        if (Car)
        {
            Cars.AddUnique(Car);
        }
    }
    for (ASaVehicle* Car : Cars)
    {
        if (Car->Model().Train)
        {
            continue;
        }
        sa::VehiclePhysicsState& Physics = Car->Physics();
        const std::int32_t Sub = SubClassOf(Physics);
        // Helicopters, planes and boats have PreRenders of their own (not part of this port). A
        // BMX runs CBmx::PreRender's wheel loop only (no engine).
        if (Sub == 3 || Sub == 4 || Sub == 5)
        {
            continue;
        }
        ++Vehicles;
        sa::vehfx::VehicleState* Found = VehicleFxStates.Find(Car);
        if (!Found)
        {
            Found = &VehicleFxStates.Add(Car);
            // The executable's `this` plus the wheel names a skidmark; here a number per vehicle * 8.
            Found->id = VehicleFxNextId++ * 8u;
        }
        sa::vehfx::VehicleState& State = *Found;
        State.extra0 = static_cast<std::uint8_t>(Car->Components.first);
        State.driverIsPlayer = Car == Vehicle.Get() && PlayerInVehicle;
        State.offscreen = false;
        State.hasClump = true;
        sa::vehfx::Model Model;
        Model.subClass = Sub;
        const FSaVehicleModel& Data = Car->Model();
        if (const sa::Vector3* At = Data.Dummies.Find(TEXT("exhaust"))) { Model.exhaust = *At; }
        // DUMMY_EXHAUST_SECONDARY (11) is the model's miscpos_a.
        if (const sa::Vector3* At = Data.Dummies.Find(TEXT("miscPosA"))) { Model.exhaustSecondary = *At; }
        if (const sa::Vector3* At = Data.Dummies.Find(TEXT("engine"))) { Model.engine = *At; }
        Model.wheelSizeFront = Physics.wheelSizeFront;
        Model.wheelSizeRear = Physics.wheelSizeRear;
        Model.middleWheels = Data.bMiddleWheels;
        W.surfaces = Car->PhysicsWorld() ? &Car->PhysicsWorld()->Surfaces() : &PedSurfaces;
        const FString CarName = Data.Name;
        W.createSystem = [this, &Physics, CarName](std::string_view Name, const sa::Vector3& Point)
        {
            const std::string Text(Name);
            const int32 Created = CreateVehicleFxSystem(Physics.matrix, Text.c_str(), Point);
            if (Created >= 0)
            {
                UE_LOG(LogSaVehicleFx, Display, TEXT("VehicleFx: %hs on vehicle %s at %.2f, %.2f, %.2f: created."), Text.c_str(),
                    *CarName, Physics.matrix.position.x, Physics.matrix.position.y, Physics.matrix.position.z);
            }
            return Created;
        };
        sa::vehfx::Vehicle V{Physics, Model, State, (Sub == 9 || Sub == 10) ? Car->RiderChassisMatrix() : Physics.matrix};
        if (!Rate.Tick())
        {
        }
        else if (Sub == 9)
        {
            sa::vehfx::BikePreRenderParticles(V, W);
        }
        else if (Sub == 10)
        {
            sa::vehfx::BmxWheelParticles(V, W);
        }
        else
        {
            sa::vehfx::AutomobilePreRenderParticles(V, W);
        }
        if (State.overheatSystem >= 0)
        {
            ++Smoking;
            // The parent pointer of the executable points at the live matrix.
            SetVehicleFxParent(State.overheatSystem, Physics.matrix);
        }
    }
    // A vehicle that is gone takes its smoke with it.
    for (auto It = VehicleFxStates.CreateIterator(); It; ++It)
    {
        if (!It.Key().IsValid())
        {
            if (It.Value().overheatSystem >= 0 && W.kill)
            {
                W.kill(It.Value().overheatSystem);
            }
            It.RemoveCurrent();
        }
    }
    static const TCHAR* const Unported[] = {
        TEXT("AudioEngine.ReportCollision of a burst wheel's sparks"),
        TEXT("CVehicle::MakeDirty (0x6D2BF0): the car's dirt level"),
        TEXT("the wheel points of a car on rails (STATUS_SIMPLE) from its wheel frames"),
    };
    for (uint32 Bit = 0; Bit < UE_ARRAY_COUNT(Unported); ++Bit)
    {
        if ((W.unported & (1u << Bit)) && !(VehicleFxLoggedUnported & (1u << Bit)))
        {
            VehicleFxLoggedUnported |= 1u << Bit;
            UE_LOG(LogSaVehicleFx, Display, TEXT("VehicleFx: not ported: %s."), Unported[Bit]);
        }
    }
    if (Rate.Tick() && --VehicleFxLogCountdown <= 0)
    {
        VehicleFxLogCountdown = 150; // 5 s of the 30 Hz step
        int32 Marks = 0, Parts = 0;
        for (const sa::vehfx::Skidmark& Mark : Skidmarks.marks)
        {
            if (Mark.state != 0)
            {
                ++Marks;
                Parts += Mark.numParts;
            }
        }
        UE_LOG(LogSaVehicleFx, Display, TEXT("VehicleFx: %u particles so far, %d skidmarks (%d parts), %d smoking engines, %d vehicles."),
            VehicleFxParticles, Marks, Parts, Smoking, Vehicles);
        if (Vehicle)
        {
            const sa::VehiclePhysicsState& P = Vehicle->Physics();
            const float Dx = P.matrix.position.x - W.camera.x, Dy = P.matrix.position.y - W.camera.y,
                        Dz = P.matrix.position.z - W.camera.z;
            UE_LOG(LogSaVehicleFx, Display, TEXT("VehicleFx: the test car at %.1f, %.1f, %.1f: health %.0f, %.1f m from the camera, speed %.2f, engine %s."),
                P.matrix.position.x, P.matrix.position.y, P.matrix.position.z, P.health, FMath::Sqrt(Dx * Dx + Dy * Dy + Dz * Dz),
                FMath::Sqrt(P.moveSpeed.x * P.moveSpeed.x + P.moveSpeed.y * P.moveSpeed.y + P.moveSpeed.z * P.moveSpeed.z),
                (P.vehicleFlags & sa::VehicleFlag::kEngineOn) ? TEXT("on") : TEXT("off"));
        }
    }
}

// CSkidmarks::Render (0x720640): each mark a strip of quads 10 cm above its points, no depth
// write, source alpha over inverse source alpha (the particle alpha material).
void ASaBootstrapGameMode::DrawSkidmarks()
{
    UWorld* World = GetWorld();
    bool bAny = false;
    for (const sa::vehfx::Skidmark& Mark : Skidmarks.marks)
    {
        bAny |= Mark.state != 0 && Mark.numParts > 0;
    }
    if (!World || (!bAny && !SkidmarkMesh.IsValid()))
    {
        return;
    }
    UMaterialInterface* Material = SkidmarkTextureMaterial();
    if (!Material)
    {
        return;
    }
    if (!SkidmarkMesh.IsValid())
    {
        AActor* Actor = World->SpawnActor<AActor>();
        USceneComponent* Root = NewObject<USceneComponent>(Actor);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(Actor);
        Component->SetupAttachment(Root);
        SaRenderOnly(*Component);
        Component->RegisterComponent();
        Component->SetCastShadow(false);
        SkidmarkActor = Actor;
        SkidmarkMesh = Component;
    }
    TArray<FVector> Positions;
    TArray<int32> Triangles;
    TArray<FVector2D> Uvs, Night0, Night1;
    TArray<FLinearColor> Colours;
    std::vector<sa::vehfx::SkidmarkVertex> Strip;
    for (int32 I = 0; I < sa::vehfx::Skidmarks::kCount; ++I)
    {
        if (!Skidmarks.Strip(I, Timer.State().timeInMilliseconds, DNBalance, Strip))
        {
            continue;
        }
        const int32 First = Positions.Num();
        for (const sa::vehfx::SkidmarkVertex& V : Strip)
        {
            const FColor Bytes(V.rgba[0], V.rgba[1], V.rgba[2], V.rgba[3]);
            Positions.Add(FVector((V.position.x - GtaOrigin.x) * 100.0, -(V.position.y - GtaOrigin.y) * 100.0,
                (V.position.z - GtaOrigin.z) * 100.0));
            Uvs.Add(FVector2D(V.u, V.v));
            Colours.Add(FLinearColor::FromSRGBColor(Bytes));
            Night0.Add(FVector2D(Bytes.R / 255.0, Bytes.G / 255.0));
            Night1.Add(FVector2D(Bytes.B / 255.0, Bytes.A / 255.0));
        }
        // CSkidmarks::Init's indices (0, 2, 1, 1, 2, 3 per part), both windings: RwIm3D draws
        // without culling.
        const int32 Parts = Strip.size() / 2 - 1;
        for (int32 P = 0; P < Parts; ++P)
        {
            const int32 A = First + 2 * P;
            Triangles.Append({A, A + 2, A + 1, A + 1, A + 2, A + 3, A, A + 1, A + 2, A + 1, A + 3, A + 2});
        }
    }
    UProceduralMeshComponent* Component = SkidmarkMesh.Get();
    Component->ClearAllMeshSections();
    if (Positions.Num() > 0)
    {
        Component->CreateMeshSection_LinearColor(0, Positions, Triangles, TArray<FVector>(), Uvs, Night0, Night1,
            TArray<FVector2D>(), Colours, TArray<FProcMeshTangent>(), false);
        Component->SetMaterial(0, Material);
    }
}
