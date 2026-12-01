// The AI drivers of the cars a script creates (docs/notes/car-ai-missions.ru.md): each script car
// whose driver runs a driving task keeps a CAutoPilot (FScriptEntities::FCar::Pilot), and in
// CWorld::Process its ProcessControl takes the controls of CCarCtrl::SteerAICarWithPhysics
// (CarAI.h, CarAIMission.h) under STATUS_PHYSICS, as a traffic car's does.
#include "SaScriptWorld.h"

#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaScriptEntities.h"
#include "SaVehicle.h"

#include "SaWorldStreamer.h"

#include "CarAI.h"
#include "Cheat.h"
#include "CarAIMission.h"
#include "CarWeave.h"
#include "ObjectDamage.h"
#include "PedPhysics.h"

#include <optional>
#include <vector>

DEFINE_LOG_CATEGORY_STATIC(LogSaCarMission, Log, All);

namespace
{
// The ids CCarCtrl's lists give the script cars beside the traffic's.
constexpr std::int32_t kCarMissionIdBase = 1 << 24;

// The driver of a script car: a living script ped in its driver's seat.
const FScriptEntities::FPed* ScriptDriver(const FScriptEntities& Entities, std::int32_t Car)
{
    for (const TPair<std::int32_t, FScriptEntities::FPed>& Pair : Entities.Peds)
    {
        if (Pair.Value.Alive && Pair.Value.Car == Car && Pair.Value.Seat < 0)
        {
            return &Pair.Value;
        }
    }
    return nullptr;
}
}

bool FSaScriptWorld::IsCarDrivenByAI(const ASaVehicle* Car) const
{
    for (const TPair<std::int32_t, FScriptEntities::FCar>& Pair : Entities->Cars)
    {
        if (Pair.Value.Actor == Car)
        {
            return Pair.Value.AiDriven;
        }
    }
    return false;
}

bool FSaScriptWorld::CarHasScriptDriver(const ASaVehicle* Car) const
{
    for (const TPair<std::int32_t, FScriptEntities::FCar>& Pair : Entities->Cars)
    {
        if (Pair.Value.Actor == Car)
        {
            return ScriptDriver(*Entities, Pair.Key) != nullptr;
        }
    }
    return false;
}

bool FSaScriptWorld::CarHasScriptOccupant(const ASaVehicle* Car) const
{
    for (const TPair<std::int32_t, FScriptEntities::FCar>& Pair : Entities->Cars)
    {
        if (Pair.Value.Actor != Car)
        {
            continue;
        }
        for (const TPair<std::int32_t, FScriptEntities::FPed>& Ped : Entities->Peds)
        {
            if (Ped.Value.Alive && Ped.Value.Car == Pair.Key)
            {
                return true;
            }
        }
    }
    return false;
}

bool FSaScriptWorld::IsMissionCar(const ASaVehicle* Car) const
{
    for (const TPair<std::int32_t, FScriptEntities::FCar>& Pair : Entities->Cars)
    {
        if (Pair.Value.Actor == Car && !Pair.Value.Released)
        {
            return true;
        }
    }
    return false;
}

void FSaScriptWorld::ForgetCarActor(const ASaVehicle* Car)
{
    for (auto It = Entities->Cars.CreateIterator(); It; ++It)
    {
        if (It.Value().Actor == Car)
        {
            Entities->RecordingCars.Remove(It.Key());
            It.RemoveCurrent();
        }
    }
}

bool FSaScriptWorld::IsCarPlayingRecording(const ASaVehicle* Car) const
{
    for (const TPair<std::int32_t, FScriptEntities::FCar>& Pair : Entities->Cars)
    {
        if (Pair.Value.Actor == Car)
        {
            const TUniquePtr<sa::VehicleRecordingCar>* Recording = Entities->RecordingCars.Find(Pair.Key);
            return Recording && (*Recording)->recordingId >= 0 && Mode.CarRecordings &&
                !Mode.CarRecordings->PlaybackAt((*Recording)->recordingId).useCarAI;
        }
    }
    return false;
}

std::vector<sa::TrafficCar> FSaScriptWorld::CarMissionOthers() const
{
    // The other vehicles as CCarCtrl::FindMaximumSpeedForThisCarInTraffic sees them: the traffic,
    // the player's vehicle and the other script cars.
    std::vector<sa::TrafficCar> Others;
    const std::int32_t NextId = kCarMissionIdBase;
    for (const ASaBootstrapGameMode::FTrafficCar& Entry : Mode.Streamed->TrafficCars)
    {
        if (const ASaVehicle* Actor = Entry.Actor.Get())
        {
            Others.push_back(sa::TrafficCarFromVehicle(Actor->Physics(), Entry.Id, Entry.Pilot.timeSwitchedToRealPhysics, false));
        }
    }
    for (const TPair<std::int32_t, FScriptEntities::FCar>& Pair : Entities->Cars)
    {
        if (Pair.Value.Actor && !Mode.IsTrafficCar(Pair.Value.Actor))
        {
            const bool Player = Mode.PlayerInVehicle && Pair.Value.Actor == Mode.Vehicle.Get();
            Others.push_back(sa::TrafficCarFromVehicle(Pair.Value.Actor->Physics(), NextId + Pair.Key,
                Pair.Value.Pilot.timeSwitchedToRealPhysics, Player));
        }
    }
    return Others;
}

// CCarAI::UpdateCarAI and CCarCtrl::SteerAICarWithPhysics for a script car (or the player's car
// under his driving task): the controls its ProcessControl takes.
sa::CarAIControls FSaScriptWorld::SteerScriptCar(std::int32_t Key, const std::vector<sa::TrafficCar>& Others)
{
    FScriptEntities::FCar& Car = Entities->Cars.FindChecked(Key);
    const sa::TimerState& Time = Mode.Timer.State();
    const std::int32_t NextId = kCarMissionIdBase;
    const sa::VehiclePhysicsState& State = Car.Actor->Physics();
    const sa::Vector3 PlayerPosition = Mode.PlayerInVehicle && Mode.Vehicle ? Mode.Vehicle->Physics().matrix.position
                                                                            : Mode.PedPhysics.matrix.position;
    std::uint8_t Status = State.status;
    sa::CarAIState CarState;
    CarState.id = NextId + Key;
    CarState.model = Car.Model;
    CarState.position = State.matrix.position;
    CarState.forward = State.matrix.forward;
    CarState.moveSpeed = State.moveSpeed;
    CarState.boxMin = State.collision.boxMin;
    CarState.boxMax = State.collision.boxMax;
    std::uint8_t Unported = 0;
    sa::CarMissionInputs Mission;
    Mission.playerPosition = PlayerPosition;
    // CWeather::WeatherRegion (0xC81314), the game's one region (of the camera), as
    // PickNextNodeToChaseCar reads it.
    Mission.weatherRegion = static_cast<std::int16_t>(Mode.GameWeather.State().weatherRegion);
    Mission.bmxControlPedaling = State.kind == sa::VehicleKind::Bmx ? &Car.Actor->Physics().bike.controlPedaling : nullptr;
    Mission.unportedMission = &Unported;
    Mission.target = [this](std::int32_t Handle) -> std::optional<sa::CarMissionTarget>
    {
        const FScriptEntities::FCar* Target = Entities->Cars.Find(Handle);
        if (!Target || !Target->Actor || !Target->Alive)
        {
            return std::nullopt;
        }
        const sa::VehiclePhysicsState& T = Target->Actor->Physics();
        return sa::CarMissionTarget{T.matrix, T.moveSpeed, T.collision.boxMax};
    };
    // CCarCtrl::FindAngleToWeaveThroughTraffic (CarWeave.h) for driving styles 2, 5 and 6: the
    // entities of the CRepeatSector lists as the host has them.
    Mission.weave = [this, &Car, Key](float AngleToTarget, float Heading)
    {
        const auto VehicleOf = [](const sa::VehiclePhysicsState& S, std::int32_t Id, const sa::AutoPilot* Pilot,
                                   bool ScriptTarget)
        {
            sa::WeaveVehicle V;
            V.id = Id;
            V.matrix = S.matrix;
            V.moveSpeed = S.moveSpeed;
            V.boxMin = S.collision.boxMin;
            V.boxMax = S.collision.boxMax;
            V.boundCentre = sa::TransformPoint(S.matrix, S.collision.sphereCentre);
            V.boundRadius = S.collision.sphereRadius;
            V.usesCollision = (S.entityFlags & sa::VehicleEntityFlag::kUsesCollision) != 0;
            if (Pilot)
            {
                V.mission = Pilot->mission;
                // A script car's target is a script car handle; a traffic car's is none here.
                V.target = ScriptTarget && Pilot->targetCar >= 0 ? kCarMissionIdBase + Pilot->targetCar : -1;
            }
            return V;
        };
        constexpr std::int32_t kScriptPedIdBase = 2 << 24, kAmbientPedIdBase = 3 << 24, kPlayerPedId = 4 << 24;
        constexpr std::int32_t kTrafficIdBase = 5 << 24, kPlayerVehicleId = 6 << 24;
        sa::WeaveWorld World;
        const ASaVehicle* PlayerVehicle = Mode.PlayerInVehicle ? Mode.Vehicle.Get() : nullptr;
        bool PlayerVehicleListed = false;
        for (const ASaBootstrapGameMode::FTrafficCar& Entry : Mode.Streamed->TrafficCars)
        {
            if (const ASaVehicle* Actor = Entry.Actor.Get())
            {
                World.vehicles.push_back(VehicleOf(Actor->Physics(), kTrafficIdBase + Entry.Id, &Entry.Pilot, false));
                if (Actor == PlayerVehicle)
                {
                    World.playerVehicle = World.vehicles.back().id;
                    PlayerVehicleListed = true;
                }
            }
        }
        for (const TPair<std::int32_t, FScriptEntities::FCar>& Other : Entities->Cars)
        {
            if (Other.Value.Actor && !Mode.IsTrafficCar(Other.Value.Actor))
            {
                World.vehicles.push_back(VehicleOf(Other.Value.Actor->Physics(), kCarMissionIdBase + Other.Key,
                    &Other.Value.Pilot, true));
                if (Other.Value.Actor == PlayerVehicle)
                {
                    World.playerVehicle = World.vehicles.back().id;
                    PlayerVehicleListed = true;
                }
            }
        }
        if (PlayerVehicle && !PlayerVehicleListed)
        {
            World.vehicles.push_back(VehicleOf(PlayerVehicle->Physics(), kPlayerVehicleId, nullptr, false));
            World.playerVehicle = kPlayerVehicleId;
        }
        // The peds on foot: the player, the script's peds and the population's. (A ped in a car is
        // in no ped list.)
        static const sa::ColModel PedCol = sa::PedPhysicsWorld::MakePedColModel();
        const auto AddPed = [&World](std::int32_t Id, const sa::Matrix& M, bool UsesCollision)
        {
            sa::WeavePed P;
            P.id = Id;
            P.position = M.position;
            P.boundCentre = sa::TransformPoint(M, PedCol.sphereCentre);
            P.boundRadius = PedCol.sphereRadius;
            P.usesCollision = UsesCollision;
            World.peds.push_back(P);
        };
        World.playerPed = kPlayerPedId;
        if (!Mode.PlayerInVehicle)
        {
            AddPed(kPlayerPedId, Mode.PedPhysics.matrix, (Mode.PedPhysics.entityFlags & sa::PedEntityFlag::kUsesCollision) != 0);
        }
        for (const TPair<std::int32_t, FScriptEntities::FPed>& Ped : Entities->Peds)
        {
            if (Ped.Value.Alive && Ped.Value.Car < 0)
            {
                sa::Matrix M;
                M.position = Ped.Value.Position;
                AddPed(kScriptPedIdBase + Ped.Key, M, true);
            }
        }
        for (const sa::PopulationPed& Ped : Mode.Streamed->PedPopulation.Peds())
        {
            sa::Matrix M;
            M.position = Ped.position;
            AddPed(kAmbientPedIdBase + Ped.id, M, true);
        }
        // The CObjects of the repeat sectors the scan can reach (24 m, the reach at full speed),
        // in the order the sector walk meets them.
        const sa::Vector3 At = Car.Actor->Physics().matrix.position;
        TSet<std::int32_t> SeenObjects;
        const sa::WorldStreaming* Core = Mode.Streamer ? &Mode.Streamer->Streaming() : nullptr;
        for (std::int32_t Y = sa::CollisionWorld::SectorY(At.y - 24.f); Y <= sa::CollisionWorld::SectorY(At.y + 24.f); ++Y)
        {
            for (std::int32_t X = sa::CollisionWorld::SectorX(At.x - 24.f); X <= sa::CollisionWorld::SectorX(At.x + 24.f); ++X)
            {
                for (const std::int32_t Entity : Mode.Collision.RepeatSectorObjects(X, Y))
                {
                    if (Mode.Collision.KindAt(Entity) != sa::CollisionWorld::EntityKind::Object || SeenObjects.Contains(Entity))
                    {
                        continue;
                    }
                    SeenObjects.Add(Entity);
                    const sa::CollisionWorld::Building& B = Mode.Collision.BuildingAt(Entity);
                    const sa::ColModel& Col = Mode.Collision.Model(B.model);
                    sa::WeaveObject O;
                    O.id = Entity;
                    O.matrix = B.matrix;
                    O.boundCentre = sa::TransformPoint(B.matrix, Col.sphereCentre);
                    O.boundRadius = Col.sphereRadius;
                    O.usesCollision = B.usesCollision;
                    // ModelIndices by name (MatchModelString is case-blind), then SwaysInWind.
                    const int32* Streamed = Mode.StreamObjectEntity.Find(Entity);
                    const sa::IdeModel* Ide = Core && Streamed
                        ? Core->Model(Core->Renderer().Entities()[static_cast<std::size_t>(*Streamed)].model) : nullptr;
                    if (Ide)
                    {
                        const FString Name = FString(UTF8_TO_TCHAR(Ide->name.c_str()));
                        O.model = Name.Equals(TEXT("trafficlight1"), ESearchCase::IgnoreCase) ? sa::WeaveObjectModel::TrafficLights
                            : Name.Equals(TEXT("lamppost1"), ESearchCase::IgnoreCase) ? sa::WeaveObjectModel::SingleStreetLights1
                            : Name.Equals(TEXT("lamppost2"), ESearchCase::IgnoreCase) ? sa::WeaveObjectModel::SingleStreetLights2
                            : Name.Equals(TEXT("lamppost3"), ESearchCase::IgnoreCase) ? sa::WeaveObjectModel::SingleStreetLights3
                            : Name.Equals(TEXT("doublestreetlght1"), ESearchCase::IgnoreCase) ? sa::WeaveObjectModel::DoubleStreetLights
                            : Ide->kind != sa::IdeKind::AnimatedObject && sa::IdeSwaysInWind(Ide->flags) ? sa::WeaveObjectModel::SwaysInWind
                            : sa::WeaveObjectModel::Other;
                    }
                    World.objects.push_back(O);
                }
            }
        }
        static TSaPerRun<bool> bWeaveLogged;
        if (!bWeaveLogged)
        {
            bWeaveLogged = true;
            UE_LOG(LogSaCarMission, Display, TEXT("Car AI: FindAngleToWeaveThroughTraffic for car %d: a ped's contact "
                "entity and attachment and CVehicle::bPartOfConvoy are not kept by the host (none, false); within a "
                "sector the lists hold the host's order, not the order the exe linked them in."), Key);
        }
        const sa::WeaveVehicle Self = VehicleOf(Car.Actor->Physics(), kCarMissionIdBase + Key, &Car.Pilot, true);
        const std::int32_t Ignore = sa::CarWeave::IgnoredEntity(Car.Pilot.mission, Self.target, World.playerVehicle);
        return sa::CarWeave::FindAngleToWeaveThroughTraffic(Self, static_cast<std::uint8_t>(Car.Pilot.drivingStyle),
            Ignore, AngleToTarget, Heading, 1.f, World);
    };
    std::vector<sa::TrafficCar> Seen;
    Seen.reserve(Others.size());
    for (const sa::TrafficCar& Other : Others)
    {
        if (Other.id != CarState.id)
        {
            Seen.push_back(Other);
        }
    }
    sa::CarAIInputs Ai;
    Ai.timeInMs = Time.timeInMilliseconds;
    Ai.frameCounter = Time.frameCounter;
    Ai.timeStep = Time.timeStep;
    Ai.cars = Seen;
    Ai.mission = &Mission;
    // CCarAI::UpdateCarAI (0x41DA30) before the steering: the mission changes of the script's
    // missions, then the progress rule (its stuck-car recovery is not ported).
    sa::CarAIMission::UpdateCarAIMission(Mode.Streamed->Paths, CarState, Car.Pilot, Ai, Status, Mode.Random);
    if (Car.Actor != Mode.Vehicle.Get())
    {
        Car.Actor->Physics().status = Status; // the player's car keeps the host's STATUS_PLAYER
    }
    sa::CarAI::UpdateCarAI(CarState, Car.Pilot, Time.timeInMilliseconds);
    const sa::CarAIControls Controls = sa::CarAI::SteerAICarWithPhysics(Mode.Streamed->Paths, CarState, Car.Pilot, Ai, Mode.Random);
    if (Unported && Car.UnportedMission != Unported)
    {
        Car.UnportedMission = Unported;
        UE_LOG(LogSaCarMission, Warning, TEXT("Car AI: car %d's mission %d is not ported: it stops."), Key, Unported);
    }
    return Controls;
}

void FSaScriptWorld::StepCarMissions()
{
    if (!Mode.Streamed)
    {
        return;
    }
    const sa::TimerState& Time = Mode.Timer.State();
    const std::vector<sa::TrafficCar> Others = CarMissionOthers();
    for (TPair<std::int32_t, FScriptEntities::FCar>& Pair : Entities->Cars)
    {
        FScriptEntities::FCar& Car = Pair.Value;
        ASaVehicle* Actor = Car.Actor;
        if (!Car.AiDriven || !Actor || !Car.Alive || Actor == Mode.Vehicle.Get() || !Actor->PhysicsWorld())
        {
            continue;
        }
        // A car played back without CarAI still runs its ProcessControl here, as every vehicle in
        // CWorld::Process; CVehicleRecording::SaveOrRetrieveDataForThisFrame (StepCarRecordings,
        // after the collision passes) then puts it in its frame (bug 241: a recorded bike kept the
        // lean of its last driven step and its snapshot was taken twice).
        const bool bRecorded = IsCarPlayingRecording(Actor);
        if (!ScriptDriver(*Entities, Pair.Key))
        {
            // No driver: CCarCtrl does not steer the car (STATUS_ABANDONED); the parked step runs.
            Car.AiDriven = false;
            continue;
        }
        sa::VehiclePhysicsState& State = Actor->Physics();
        if (Mode.ScriptCarsWaitingForCollision.Contains(Actor))
        {
            // m_bIsStaticWaitingForCollision, as for the parked bikes: held until the ground under
            // the car is in the collision world.
            bool Found = false;
            const sa::Vector3& P = State.matrix.position;
            Mode.Collision.FindGroundZFor3DCoord({P.x, P.y, P.z + 2.f}, &Found);
            if (!Found)
            {
                continue;
            }
            Mode.ScriptCarsWaitingForCollision.Remove(Actor);
        }
        State.status = 3; // STATUS_PHYSICS
        const sa::CarAIControls Controls = SteerScriptCar(Pair.Key, Others);
        sa::VehicleFrameInput In;
        In.timeStep = Time.timeStep;
        In.rate = Mode.Rate;
        In.windDirection = Mode.GameWeather.State().windDir;
        In.timeInMilliseconds = Time.timeInMilliseconds;
        In.frameCounter = Time.frameCounter;
        In.wetRoads = Mode.GameWeather.State().wetRoads;
        In.notPlayerVehicle = true;
        In.missionVehicle = true; // created by a script: MISSION_VEHICLE
        In.perfectHandling = Mode.CheatActive(sa::cheat::PerfectHandling);
        In.allCarsHaveNitro = Mode.CheatActive(sa::cheat::AllCarsHaveNitro);
        In.aiDriven = true;
        In.aiSteerAngle = Controls.steerAngle;
        In.aiGasPedal = Controls.gasPedal;
        In.aiBrakePedal = Controls.brakePedal;
        In.aiHandbrake = Controls.handbrake;
        if (State.kind == sa::VehicleKind::Bike || State.kind == sa::VehicleKind::Bmx)
        {
            State.bike.hasRider = true;
        }
        if (Mode.PedPhysicsWorld)
        {
            Actor->PhysicsWorld()->objects = Mode.PedPhysicsWorld.Get();
        }
        // The script's car floats and sinks in the level's water too (VehicleBuoyancy.cpp); its
        // last step's splashes are drawn first.
        Mode.StepVehicleWater(*Actor, false);
        In.carsOnWater = Mode.CheatActive(sa::cheat::CarsOnWater);
        Actor->PhysicsWorld()->water = Mode.WaterLoaded ? &Mode.Water : nullptr;
        Actor->PhysicsWorld()->waves = {Time.timeInMilliseconds, 0, Mode.GameWeather.State().wavyness,
            Mode.GameWeather.State().sunGlare};
        if (bRecorded)
        {
            // PreRender (FinishStep) and the snapshot come after the recording's frame (Step).
            if (Actor->StepControl(In))
            {
                Mode.JointVehicles.Add({Actor, false});
            }
            Mode.RecordedCarsStepped.Add(Actor);
        }
        else if (Actor->StepControl(In))
        {
            Mode.JointVehicles.Add({Actor, true});
        }
        else
        {
            Actor->FinishStep();
        }
        // Finished and drawn with the parked bikes (FinishParkedScriptBikes, DrawParkedScriptBikes).
        if (!bRecorded)
        {
            Mode.ParkedBikesStepped.Add(Actor);
        }
        if (!Car.AiLogged)
        {
            Car.AiLogged = true;
            UE_LOG(LogSaCarMission, Display, TEXT("Car AI: car %d (%s) driven, mission %d, cruise %d, style %d, at %.2f %.2f %.2f."),
                Pair.Key, *Car.Name, Car.Pilot.mission, Car.Pilot.cruiseSpeed, static_cast<int32>(Car.Pilot.drivingStyle),
                State.matrix.position.x, State.matrix.position.y, State.matrix.position.z);
        }
    }
}

bool FSaScriptPedHost::RunCarDriveTask(FScriptEntities::FPed& Ped, const sa::ScriptPedTask& Task)
{
    // CTaskComplexCarDrive::CreateFirstSubTask: no car named is the ped's own.
    const std::int32_t Handle = Task.target >= 0 ? Task.target : Ped.Car;
    FScriptEntities::FCar* Car = Entities.Cars.Find(Handle);
    if (!Car || !Car->Actor || !Car->Alive || !Mode.Streamed)
    {
        LogOnce(TEXT("a driving task without a car the host drives (or without the streamed world) ends at once."));
        return true;
    }
    if (Ped.Car != Handle || Ped.Seat >= 0)
    {
        if (Ped.Car != -1)
        {
            // TASK_COMPLEX_LEAVE_ANY_CAR first, then into the task's car: not ported.
            LogOnce(TEXT("a driving task for a ped in another car (or a passenger seat) is not carried out: it ends."));
            return true;
        }
        // TASK_COMPLEX_ENTER_CAR_AS_DRIVER first: the getting in is not ported, the ped is put in
        // the driver's seat.
        LogOnce(TEXT("a ped given a driving task on foot is put in the driver's seat (getting in is not ported)."));
        Ped.Car = Handle;
        Ped.Seat = -1;
        Ped.Position = Car->Position;
        Despawn(Ped);
    }
    const sa::VehiclePhysicsState& State = Car->Actor->Physics();
    sa::CarAIState CarState;
    CarState.model = Car->Model;
    CarState.position = State.matrix.position;
    CarState.forward = State.matrix.forward;
    CarState.moveSpeed = State.moveSpeed;
    CarState.boxMin = State.collision.boxMin;
    CarState.boxMax = State.collision.boxMax;
    // CPedIntelligence's scan lists as IsTargetBlocked reads them: the vehicles and peds near the
    // driver (the exe keeps the 16 nearest of each within its scan range; the port takes those
    // within 30 m).
    std::vector<sa::CarDriveNearbyEntity> Nearby;
    const auto Near = [&](const sa::Vector3& At, float Radius) {
        const float Dx = At.x - CarState.position.x, Dy = At.y - CarState.position.y;
        if (Dx * Dx + Dy * Dy < 900.f)
        {
            Nearby.push_back({At, Radius});
        }
    };
    for (const TPair<std::int32_t, FScriptEntities::FCar>& Other : Entities.Cars)
    {
        if (Other.Key != Handle && Other.Value.Actor)
        {
            const sa::VehiclePhysicsState& O = Other.Value.Actor->Physics();
            Near(O.matrix.position, O.collision.sphereRadius);
        }
    }
    for (const ASaBootstrapGameMode::FTrafficCar& Entry : Mode.Streamed->TrafficCars)
    {
        if (const ASaVehicle* Actor = Entry.Actor.Get())
        {
            Near(Actor->Physics().matrix.position, Actor->Physics().collision.sphereRadius);
        }
    }
    sa::CarDriveContext Context;
    Context.paths = &Mode.Streamed->Paths;
    Context.car = &CarState;
    Context.pilot = &Car->Pilot;
    Context.timeInMs = Mode.Timer.State().timeInMilliseconds;
    Context.random = &Mode.Random;
    Context.driverPosition = CarState.position;
    Context.nearby = Nearby;
    Context.carBoundRadius = State.collision.sphereRadius;
    if (!Ped.HasCarTask)
    {
        // TASK_SIMPLE_CAR_DRIVE created: SetUpCar.
        Ped.CarTask = Task.kind == sa::ScriptTaskKind::CarMission
            ? sa::MakeCarDriveMission(Handle, Task.secondTarget, static_cast<std::uint8_t>(Task.carMission),
                  static_cast<sa::DrivingStyle>(Task.drivingStyle), Task.speed)
            : sa::MakeCarDriveToPoint(Handle, Task.point, Task.speed, Task.mode, static_cast<sa::DrivingStyle>(Task.drivingStyle));
        Ped.HasCarTask = true;
        sa::CarDriveTasks::SetUpCar(Ped.CarTask, Context);
        Car->AiDriven = true;
        Car->AiLogged = false; // the next step logs the car under this task's mission
        if (Task.kind == sa::ScriptTaskKind::CarDriveToCoord && Task.mode == 3)
        {
            LogOnce(TEXT("TASK_CAR_DRIVE_TO_COORD mode 3 (CCarAI::GetCarToGoToCoorsRacing) is not ported: the road route stands in."));
        }
        UE_LOG(LogSaCarMission, Display, TEXT("Car AI: %s for car %d: %s %.1f %.1f %.1f, speed %.1f, style %d."),
            Task.kind == sa::ScriptTaskKind::CarMission ? TEXT("TASK_CAR_MISSION") : TEXT("TASK_CAR_DRIVE_TO_COORD"), Handle,
            Task.kind == sa::ScriptTaskKind::CarMission ? *FString::Printf(TEXT("mission %d after car %d at"), Task.carMission, Task.secondTarget)
                                                        : *FString::Printf(TEXT("mode %d to"), Task.mode),
            Task.point.x, Task.point.y, Task.point.z, Task.speed, Task.drivingStyle);
    }
    sa::CarDriveTasks::Drive(Ped.CarTask, Context);
    return Ped.CarTask.finished;
}

void FSaScriptPedHost::EndCarDriveTask(FScriptEntities::FPed& Ped)
{
    if (!Ped.HasCarTask)
    {
        return;
    }
    Ped.HasCarTask = false;
    if (FScriptEntities::FCar* Car = Entities.Cars.Find(Ped.CarTask.car))
    {
        sa::CarDriveTasks::Restore(Ped.CarTask, Car->Pilot);
    }
}

void FSaScriptPedHost::StepPlayerDrive()
{
    if (!bPlayerDriving)
    {
        return;
    }
    const FScriptEntities::FCar* Car = Entities.Cars.Find(PlayerDriver.Car);
    if (!Car || !Car->Actor || !Mode.PlayerInVehicle || Mode.Vehicle.Get() != Car->Actor)
    {
        // CTaskSimpleCarDrive ends when the ped is no longer in its car.
        EndPlayerDrive();
        return;
    }
    if (RunCarDriveTask(PlayerDriver, PlayerDriveTask))
    {
        EndPlayerDrive();
    }
}

void FSaScriptPedHost::EndPlayerDrive()
{
    if (!bPlayerDriving)
    {
        return;
    }
    bPlayerDriving = false;
    EndCarDriveTask(PlayerDriver);
    if (FScriptEntities::FCar* Car = Entities.Cars.Find(PlayerDriver.Car))
    {
        Car->AiDriven = false;
    }
    UE_LOG(LogSaCarMission, Display, TEXT("Car AI: the player's driving task in car %d ends."), PlayerDriver.Car);
}

bool FSaScriptWorld::PlayerCarAIControls(sa::CarAIControls& Out)
{
    const std::int32_t Handle = PedHost ? PedHost->PlayerDriveCar() : -1;
    FScriptEntities::FCar* Car = Handle >= 0 ? Entities->Cars.Find(Handle) : nullptr;
    if (!Car || !Car->Actor || !Car->AiDriven || Car->Actor != Mode.Vehicle.Get() || !Mode.Streamed)
    {
        return false;
    }
    Out = SteerScriptCar(Handle, CarMissionOthers());
    return true;
}
