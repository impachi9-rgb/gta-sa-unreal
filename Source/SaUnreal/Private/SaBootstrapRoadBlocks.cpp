// The police road blocks (docs/notes/police.ru.md): CRoadBlocks::GenerateRoadBlocks (0x4629E0)
// once a frame after CCarCtrl::GenerateRandomCars, as CGame::Process calls them (0x53C1C6);
// CreateRoadBlockBetween2Points (0x4619C0) for each block it puts up; and the cops of
// CCarCtrl::RemoveDistantCars (0x42CD10) for a road block car within 54.5 m of the player
// (CRoadBlocks::GenerateRoadBlockPedsForCar 0x461170). The core chooses where and how; this
// file makes the cars, the barriers and the cops. -SaNoRoadBlocks switches it off.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "CopPed.h"
#include "LeaveCar.h"
#include "PoliceCars.h"
#include "ScriptCarCommands.h"
#include "Wanted.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaRoadBlocks, Log, All);

namespace
{
constexpr int32 kRhino = 432, kFireTruck = 407, kAmbulance = 416, kMrWhoopee = 423;

// CVehicle::UsesSiren (0x6D8470).
bool UsesSiren(int32 Model)
{
    if (Model == kFireTruck || Model == kAmbulance || Model == kMrWhoopee)
    {
        return true;
    }
    return Model != kRhino && sa::police::IsLawEnforcementVehicle(Model);
}

bool BoxTouchesSphere(const sa::Vector3& Min, const sa::Vector3& Max, const sa::Vector3& Centre, float Radius)
{
    // CWorld::FindObjectsIntersectingCube tests each entity's bounding sphere against the cube
    // as given; with a min above its max on an axis (the exe's Multiply3x3 of the box turns it)
    // nothing can touch it.
    return Centre.x + Radius >= Min.x && Centre.x - Radius <= Max.x && Centre.y + Radius >= Min.y &&
        Centre.y - Radius <= Max.y && Centre.z + Radius >= Min.z && Centre.z - Radius <= Max.z;
}
}

void ASaBootstrapGameMode::StepRoadBlocks()
{
    if (!Streamed || !Streamed->VehicleData || SaRunParam(TEXT("SaNoRoadBlocks")))
    {
        static TSaPerRun<bool> bLoggedOff;
        if (!bLoggedOff && SaRunParam(TEXT("SaNoRoadBlocks")))
        {
            bLoggedOff = true;
            UE_LOG(LogSaRoadBlocks, Display, TEXT("Road blocks: off (-SaNoRoadBlocks)."));
        }
        return;
    }
    if (!RoadBlockState)
    {
        RoadBlockState = MakeUnique<FSaRoadBlockState>();
        TArray<uint8> Bytes;
        const FString Path = FPaths::Combine(Streamed->ContentRoot, TEXT("data/paths/ROADBLOX.DAT"));
        RoadBlockState->bLoaded = FFileHelper::LoadFileToArray(Bytes, *Path) &&
            RoadBlockState->Blocks.Init(std::span<const std::uint8_t>(Bytes.GetData(), Bytes.Num()));
        UE_LOG(LogSaRoadBlocks, Display, TEXT("Road blocks: %s, %d nodes. Not ported: the cops' pistols and tasks "
            "(CTaskComplexWanderCop, CTaskSimpleStandStill, crouching), the sirens, the open doors of the cars facing "
            "the player, the barriers' collision, the gang road blocks of the scripts."),
            RoadBlockState->bLoaded ? TEXT("ROADBLOX.DAT read") : TEXT("no ROADBLOX.DAT"),
            RoadBlockState->Blocks.numRoadBlockNodes);
    }
    FSaRoadBlockState& State = *RoadBlockState;
    if (!State.bLoaded || !Rate.Tick())
    {
        return;
    }
    const sa::TimerState& Time = Timer.State();
    const sa::Vector3 Player = PlayerInVehicle && Vehicle ? Vehicle->Physics().matrix.position : PedPhysics.matrix.position;

    sa::RoadBlocks::Inputs In;
    In.chanceOnRoadBlock = WantedState ? WantedState->Wanted.chanceOnRoadBlock : 0;
    // -SaRoadBlockChance=N (diagnostic): CWanted::m_nChanceOnRoadBlock for the checks.
    int32 Chance = 0;
    if (FParse::Value(SaCommandLine(), TEXT("SaRoadBlockChance="), Chance))
    {
        In.chanceOnRoadBlock = static_cast<std::uint16_t>(Chance);
    }
    In.playerInVehicle = PlayerInVehicle && Vehicle;
    In.playerCoors = Player;
    In.frameCounter = StepFrameCounter();
    In.lineOfSightClear = [this](const sa::Vector3& A, const sa::Vector3& B)
    {
        return Collision.GetIsLineOfSightClear(A, B, sa::CollisionWorld::Query{});
    };
    In.create = [this](const sa::RoadBlockSpan& Span) { BuildRoadBlock(Span); };
    State.Blocks.GenerateRoadBlocks(Streamed->Paths, In, Random);

    // CCarCtrl::RemoveDistantCars: the cops of a road block car within 54.5 m (in 2D) of the player.
    for (int32 Index = State.Cars.Num() - 1; Index >= 0; --Index)
    {
        FSaRoadBlockState::FCar& Car = State.Cars[Index];
        ASaVehicle* Actor = Car.Actor.Get();
        if (!Actor)
        {
            State.Cars.RemoveAtSwap(Index);
            continue;
        }
        // CVehicle::UpdateClumpAlpha: the car fades in as a traffic car does.
        if (FRandomParkedCar* Parked = RandomParkedCars.Find(Actor); Parked && !Parked->Fade.fadeOut && Parked->Fade.alpha < 255)
        {
            Parked->Fade.alpha = sa::StepVehicleClumpAlpha(Parked->Fade.alpha, false);
            Actor->SetClumpAlpha(Parked->Fade.alpha);
        }
        const sa::Vector3& P = Actor->Physics().matrix.position;
        if (Car.bCreatePeds && std::sqrt((P.x - Player.x) * (P.x - Player.x) + (P.y - Player.y) * (P.y - Player.y)) <
            sa::RoadBlocks::kPedsCreationDistance)
        {
            MakeRoadBlockCops(Car);
        }
    }
    // A TEMP_OBJECT goes when its m_nEndOfLifeTime has passed (CObject::ProcessControl's removal of
    // temporary objects; the exe also waits until it is out of view, which is not ported).
    for (int32 Index = State.Barriers.Num() - 1; Index >= 0; --Index)
    {
        if (Time.timeInMilliseconds > State.Barriers[Index].EndOfLife)
        {
            ScriptObjectDelete(State.Barriers[Index].Handle);
            State.Barriers.RemoveAtSwap(Index);
        }
    }
}

void ASaBootstrapGameMode::BuildRoadBlock(const sa::RoadBlockSpan& Span)
{
    FSaRoadBlockState& State = *RoadBlockState;
    const sa::TimerState& Time = Timer.State();
    const sa::Vector3 Player = PlayerInVehicle && Vehicle ? Vehicle->Physics().matrix.position : PedPhysics.matrix.position;
    const sa::WantedState* Wanted = WantedState ? &WantedState->Wanted : nullptr;
    const auto CarModel = [this](int32 Model) -> const FSaVehicleModel*
    {
        const TSharedPtr<FSaVehicleModel>* Found = Streamed->CarModels.Find(Model);
        return Found && Found->IsValid() ? Found->Get() : nullptr;
    };

    sa::RoadBlockWorld World;
    World.playerCoors = Player;
    World.armyRequired = Wanted && sa::WantedAreArmyRequired(*Wanted);
    World.fbiRequired = Wanted && sa::WantedAreFbiRequired(*Wanted);
    World.swatRequired = Wanted && sa::WantedAreSwatRequired(*Wanted);
    {
        sa::PoliceCarInputs Police;
        Police.currentLevel = static_cast<unsigned>(Streamed->PopZones.State().currentLevel);
        const sa::PopulationModel* Bike = Streamed->PopGroups.Model(523);
        Police.copBikeLoaded = Bike && Bike->loaded;
        World.defaultCopCarModel = Streamed->PopGroups.GetDefaultCopCarModel(Police);  // 0x407C50 (false)
    }
    World.timeInMs = Time.timeInMilliseconds;
    World.modelLoaded = [&CarModel](std::int32_t Model) { return CarModel(Model) != nullptr; };
    World.boundingBox = [this, &CarModel, &State, &World](std::int32_t Model, sa::Vector3& Min, sa::Vector3& Max)
    {
        if (const FSaVehicleModel* Car = CarModel(Model))
        {
            Min = Car->Setup.collision.boxMin;
            Max = Car->Setup.collision.boxMax;
            return true;
        }
        if (Model != World.barrierModel)
        {
            return false;
        }
        if (!State.ObjectModels.Contains(Model))
        {
            FSaWeaponModel Loaded;
            FString Error;
            const FString* Path = PickupState ? PickupState->ModelPaths.Find(Model) : nullptr;
            if (!Path || !SaLoadWeaponModel(*Path, Loaded, Error))
            {
                UE_LOG(LogSaRoadBlocks, Warning, TEXT("Road blocks: barrier model %d is not loaded: %s"), Model,
                    Path ? *Error : TEXT("no glb"));
            }
            State.ObjectModels.Add(Model, MoveTemp(Loaded));
        }
        const FSaWeaponModel& Loaded = State.ObjectModels[Model];
        if (!Loaded.bHasColBounds)
        {
            return false;
        }
        Min = {Loaded.ColMin.X, Loaded.ColMin.Y, Loaded.ColMin.Z};
        Max = {Loaded.ColMax.X, Loaded.ColMax.Y, Loaded.ColMax.Z};
        return true;
    };
    // CRoadBlocks::ClearSpaceForRoadBlockObject (0x461020): at most two deletable entities in the
    // cube, which go; the player and his car are not deletable.
    World.clearSpace = [this, &State](const sa::Vector3& Min, const sa::Vector3& Max)
    {
        TArray<int32> Cars;
        TArray<sa::Vector3> Peds;
        int32 Found = 0;
        bool bBlocked = false;
        for (int32 Index = 0; Index < Streamed->TrafficCars.Num(); ++Index)
        {
            if (const ASaVehicle* Car = Streamed->TrafficCars[Index].Actor.Get();
                Car && BoxTouchesSphere(Min, Max, Car->Physics().matrix.position, Car->Physics().collision.sphereRadius))
            {
                ++Found;
                Cars.Add(Index);
            }
        }
        for (const FSaRoadBlockState::FCar& Block : State.Cars)
        {
            // Another road block's car waiting for its cops is skipped, not deleted.
            const ASaVehicle* Car = Block.Actor.Get();
            if (Car && BoxTouchesSphere(Min, Max, Car->Physics().matrix.position, Car->Physics().collision.sphereRadius))
            {
                ++Found;
                bBlocked = bBlocked || !Block.bCreatePeds;
            }
        }
        if (Vehicle && BoxTouchesSphere(Min, Max, Vehicle->Physics().matrix.position, Vehicle->Physics().collision.sphereRadius))
        {
            ++Found;
            bBlocked = true;
        }
        if (!PlayerInVehicle && BoxTouchesSphere(Min, Max, PedPhysics.matrix.position, 1.f))
        {
            ++Found;
            bBlocked = true;
        }
        for (const sa::PopulationPed& Ped : Streamed->PedPopulation.Peds())
        {
            if (BoxTouchesSphere(Min, Max, Ped.position, 1.f))
            {
                ++Found;
                Peds.Add(Ped.position);
            }
        }
        if (Found > 2 || bBlocked)
        {
            return false;
        }
        for (const sa::Vector3& Ped : Peds)
        {
            Streamed->PedPopulation.ClearArea(Ped, 0.01f, Streamed->PopGroups);
        }
        if (!Cars.IsEmpty())
        {
            TArray<sa::Vector3> At;
            for (int32 Index : Cars)
            {
                At.Add(Streamed->TrafficCars[Index].Actor->Physics().matrix.position);
            }
            ClearTrafficCars([&At](const sa::Vector3& P)
            {
                return At.ContainsByPredicate([&P](const sa::Vector3& Q) { return Q.x == P.x && Q.y == P.y && Q.z == P.z; });
            });
        }
        return true;
    };
    // new CAutomobile (made here, on the first question the core asks of the new car), then its
    // GetHeightAboveRoad and PlaceOnRoadProperly.
    TArray<ASaVehicle*> Made;
    World.heightAboveRoad = [this, &CarModel, &Made, &Span](std::int32_t Model)
    {
        ASaVehicle* Car = GetWorld()->SpawnActor<ASaVehicle>();
        FString Error;
        const TSharedPtr<FSaVehicleModel>* Found = Streamed->CarModels.Find(Model);
        if (Car && Found && !Car->Spawn(*Streamed->VehicleData, *Found, Span.a, 0.f, Collision, GtaOrigin, -1, Error))
        {
            UE_LOG(LogSaRoadBlocks, Warning, TEXT("Road blocks: car %d: %s"), Model, *Error);
            Car->Destroy();
            Car = nullptr;
        }
        Made.Add(Car);
        return Car ? Car->Physics().frontHeightAboveRoad : 0.f;
    };
    World.placeOnRoadProperly = [this, &Made](std::int32_t, sa::Matrix& Matrix)
    {
        ASaVehicle* Car = Made.IsEmpty() ? nullptr : Made.Last();
        if (!Car)
        {
            return;
        }
        sa::VehiclePhysicsState& Physics = Car->Physics();
        Physics.matrix = Matrix;
        sa::scriptcar::PlaceAutomobileOnRoadProperly(Physics,
            [this](const sa::Vector3& Origin, float ToZ, float& HitZ, std::uint8_t& Lighting)
            {
                sa::ColPoint Point;
                std::int32_t Entity = -1;
                if (!Collision.ProcessVerticalLine(Origin, ToZ, Point, Entity))
                {
                    return false;
                }
                HitZ = Point.point.z;
                Lighting = Point.lightingB;
                return true;
            });
        Matrix = Physics.matrix;
    };
    World.usesSiren = [](std::int32_t Model) { return UsesSiren(Model); };
    World.findGroundZ = [this](float X, float Y, float Z, bool& Found)
    {
        return Collision.FindGroundZFor3DCoord({X, Y, Z}, &Found);
    };

    const sa::RoadBlockLayout Layout =
        sa::RoadBlocks::CreateRoadBlockBetween2Points(Span.a, Span.b, Span.type != 0, World, Random);
    if (Span.type != 0)
    {
        static TSaPerRun<bool> bLoggedGang;
        if (!bLoggedGang)
        {
            bLoggedGang = true;
            UE_LOG(LogSaRoadBlocks, Display, TEXT("Road blocks: a gang road block: the wrecks, fires and gang peds are not made."));
        }
    }
    int32 CarIndex = 0, Kept = 0;
    for (const sa::RoadBlockCar& Block : Layout.cars)
    {
        if (Block.wreckObject)
        {
            continue;
        }
        ASaVehicle* Car = CarIndex < Made.Num() ? Made[CarIndex] : nullptr;
        ++CarIndex;
        if (!Car)
        {
            continue;
        }
        if (!Block.kept)
        {
            Car->Destroy(); // delete pNewCar: up.z not above 0.94 on the road
            continue;
        }
        sa::VehiclePhysicsState& Physics = Car->Physics();
        Physics.matrix = Block.matrix;
        Physics.moveSpeed = {};
        Physics.turnSpeed = {};
        Car->UpdateVisual();
        Car->CalculateLightingFromCollision(DNBalance);
        // CVisibilityPlugins::SetClumpAlpha(clump, 0), CWorld::Add; the random car CCarCtrl removes
        // out of range (STATUS_ABANDONED, bNeverUseSmallerRemovalRange).
        Car->SetClumpAlpha(0);
        RandomParkedCars.FindOrAdd(Car).Fade.alpha = 0;
        ScriptCars.Add(Car);
        if (sa::PopulationModel* Info = Streamed->PopGroups.Model(Block.model))
        {
            ++Info->references;
        }
        FSaRoadBlockState::FCar& Entry = State.Cars.AddDefaulted_GetRef();
        Entry.Actor = Car;
        Entry.Model = Block.model;
        Entry.bCreatePeds = true;
        Entry.NumPeds = Block.numPeds;
        Entry.PedsPosition = Block.pedsPosition;
        Entry.KeepUntil = Block.keepUntil;
        ++Kept;
        ++State.CarsMade;
        UE_LOG(LogSaRoadBlocks, Display, TEXT("Road blocks: car model %d at %.2f %.2f %.2f, %s, %d cops on its %s%s."),
            Block.model, Block.matrix.position.x, Block.matrix.position.y, Block.matrix.position.z,
            Block.facingPlayer ? TEXT("facing the player") : TEXT("across the road"), Block.numPeds,
            Block.pedsPosition == 2 ? TEXT("sides") : Block.pedsPosition == 0 ? TEXT("left") : TEXT("right"),
            Block.siren ? TEXT(", siren on (not drawn)") : TEXT(""));
    }
    for (int32 Index = CarIndex; Index < Made.Num(); ++Index)
    {
        if (Made[Index])
        {
            Made[Index]->Destroy();
        }
    }
    if (Layout.deleteTempObjects)
    {
        // CObject::DeleteAllTempObjectsInArea: the earlier blocks' barriers here.
        for (int32 Index = State.Barriers.Num() - 1; Index >= 0; --Index)
        {
            const sa::Vector3& P = State.Barriers[Index].Position;
            const float Dx = P.x - Layout.deleteCentre.x, Dy = P.y - Layout.deleteCentre.y, Dz = P.z - Layout.deleteCentre.z;
            if (Dx * Dx + Dy * Dy + Dz * Dz < Layout.deleteRadius * Layout.deleteRadius)
            {
                ScriptObjectDelete(State.Barriers[Index].Handle);
                State.Barriers.RemoveAtSwap(Index);
            }
        }
    }
    for (const sa::Matrix& Barrier : Layout.barriers)
    {
        const std::int32_t Handle = ScriptObjectCreate(World.barrierModel, Barrier.position, true);
        if (FSaScriptObjectState::FObject* Object = ScriptObjectState ? ScriptObjectState->Objects.Find(Handle) : nullptr)
        {
            Object->Matrix = Barrier;
        }
        State.Barriers.Add({Handle, Barrier.position, Layout.barrierEndOfLife});
        ++State.BarriersMade;
    }
    ++State.BlocksBuilt;
    UE_LOG(LogSaRoadBlocks, Display, TEXT("Road blocks: block %d from %.1f %.1f %.1f to %.1f %.1f %.1f (%.1f m from the player): "
        "model %d, %d of %d cars, %d barriers."), State.BlocksBuilt, Span.a.x, Span.a.y, Span.a.z, Span.b.x, Span.b.y, Span.b.z,
        std::sqrt((Span.a.x - Player.x) * (Span.a.x - Player.x) + (Span.a.y - Player.y) * (Span.a.y - Player.y)),
        Layout.model, Kept, Layout.numCars, Layout.barriers.size());
}

void ASaBootstrapGameMode::MakeRoadBlockCops(FSaRoadBlockState::FCar& Car)
{
    FSaRoadBlockState& State = *RoadBlockState;
    ASaVehicle* Actor = Car.Actor.Get();
    if (!Actor || !PedPhysicsWorld)
    {
        return;
    }
    const std::uint32_t Level = static_cast<std::uint32_t>(Streamed->PopZones.State().currentLevel);
    const std::int32_t DefaultCop = sa::cop::GetDefaultCopModel(Level, [this](std::int32_t Model)
        { return Streamed->PedMeshes.Contains(Model); });
    float DefaultRadius = Actor->Physics().collision.sphereRadius;
    {
        sa::PoliceCarInputs Police;
        Police.currentLevel = Level;
        const TSharedPtr<FSaVehicleModel>* Found = Streamed->CarModels.Find(Streamed->PopGroups.GetDefaultCopCarModel(Police));
        if (Found && Found->IsValid())
        {
            DefaultRadius = (*Found)->Setup.collision.sphereRadius;
        }
    }
    const std::vector<sa::RoadBlockPed> Peds = sa::RoadBlocks::RoadBlockPedsForCar(Car.Model, Actor->Physics().matrix,
        Car.NumPeds, Car.PedsPosition, Actor->Physics().collision.sphereRadius, DefaultRadius);
    // The models first: CCopPed of the type (SWAT, FBI, army when their model is loaded, else a
    // city cop of the level). The exe's are resident; the port waits for a mesh still streaming.
    TArray<int32> Models;
    for (const sa::RoadBlockPed& Ped : Peds)
    {
        const std::uint32_t Type = Ped.copType != 0 && Streamed->PedMeshes.Contains(Ped.model) ? Ped.copType : 0u;
        const int32 Model = sa::cop::CopPedForType(Type, DefaultCop >= 0 ? DefaultCop : sa::cop::kDefaultCopModels[Level < 5 ? Level : 1]).model;
        if (Model < 0 || !Streamed->PedMeshes.Contains(Model))
        {
            RequestTrafficPed(Model);
            if (!Car.bWaitingForCopModel)
            {
                Car.bWaitingForCopModel = true;
                UE_LOG(LogSaRoadBlocks, Display, TEXT("Road blocks: cop model %d is streaming; the cops come when it is in."), Model);
            }
            return;
        }
        Models.Add(Model);
    }
    Car.bCreatePeds = false;
    for (int32 Index = 0; Index < static_cast<int32>(Peds.size()); ++Index)
    {
        sa::Vector3 Position = Peds[Index].position;
        sa::FindZCoorForPed(Collision, Position);  // CPedPlacement::FindZCoorForPed (0x616920)
        sa::PopulationPed Ped;
        Ped.id = State.NextCopId--;
        Ped.model = Models[Index];
        Ped.pedType = 6;
        Ped.position = Position;
        Ped.heading = -UE_PI / 2.f;  // SetOrientation(0, 0, -PI / 2)
        Streamed->PedPopulation.Peds().push_back(Ped);
        AActor* Spawned = SpawnAmbientPed(Ped, Streamed->PedMeshes[Ped.model].Get());
        if (!Spawned)
        {
            Streamed->PedPopulation.Peds().pop_back();
            continue;
        }
        if (sa::PopulationModel* Info = Streamed->PopGroups.Model(Ped.model))
        {
            ++Info->references;
        }
        Streamed->PopulationActors.Add(Ped.id, Spawned);
        if (TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Ped.id); Found && (*Found)->Physics)
        {
            (*Found)->Physics->bStanding = true; // bStayInSamePlace
        }
        StepAmbientPed(Ped, false, 0.f);
        State.CopIds.Add(Ped.id);
        ++State.CopsMade;
        UE_LOG(LogSaRoadBlocks, Display, TEXT("Road blocks: cop %d (model %d, type %u%s) at %.2f %.2f %.2f by car model %d."),
            Ped.id, Ped.model, Peds[Index].copType, Peds[Index].crouchWhenShooting ? TEXT(", crouches") : TEXT(""),
            Position.x, Position.y, Position.z, Car.Model);
    }
}
