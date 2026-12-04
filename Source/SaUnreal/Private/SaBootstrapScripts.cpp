// The game mode's part the mission scripts drive through FSaScriptWorld (SaScriptWorld.cpp):
// placing the player, cars the scripts create, the cutscene commands and the drawn camera of a
// view. docs/notes/scm-vm.ru.md.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include "SaCutscene.h"
#include "SaVehicle.h"
#include "SaVehicleUpgrades.h"

#include "ScriptCarCommands.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaScriptGame, Log, All);

void ASaBootstrapGameMode::ScriptTeleportPed(const sa::Vector3& Position, bool OnGround, bool Offset)
{
    sa::Vector3 At = Position;
    if (OnGround)
    {
        // A z of -100 or less: CWorld::FindGroundZForCoord (CWorld::PutToGroundIfTooLow).
        bool Found = false;
        const float Ground = Collision.FindGroundZFor3DCoord({At.x, At.y, GtaOrigin.z + 50.f}, &Found);
        At.z = Found ? Ground : GtaOrigin.z;
    }
    // CREATE_PLAYER and SET_CHAR_COORDINATES (CRunningScript::SetCharCoordinates with its
    // offset) put the feet at the given height: the centre goes up by
    // GetDistanceFromCentreOfMassToBaseOfModel, -boxMin.z of the ped's colModel (1 m).
    if (Offset)
    {
        At.z += 1.0f;
    }
    PedPhysics.matrix.position = At;
    PedPhysics.moveSpeed = {};
    PedPhysics.turnSpeed = {};
    // The drawn ped and camera jump instead of sliding from the old place.
    PedPosePrevious.bValid = false;
    PedPoseCurrent.bValid = false;
    CameraPrevious.bValid = false;
    CameraCurrent.bValid = false;
    UE_LOG(LogSaScriptGame, Display, TEXT("Scripts: the player is placed at %.2f %.2f %.2f."), At.x, At.y, At.z);
}

void ASaBootstrapGameMode::ScriptSetPedHeading(float Heading)
{
    // CPed::SetHeading: m_fCurrentRotation, m_fAimingRotation and the matrix.
    sa::SetRotateZOnly(PedPhysics.matrix, Heading);
    PedPhysics.currentRotation = Heading;
    PedPhysics.aimingRotation = Heading;
    PedPlayer.State().currentRotation = Heading;
    PedPlayer.State().aimingRotation = Heading;
    PedHeading = Heading;
}

ASaVehicle* ASaBootstrapGameMode::ScriptSpawnCar(const FString& Name, const sa::Vector3& Position, bool OnGround)
{
    FString ContentRoot;
    if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), ContentRoot))
    {
        return nullptr;
    }
    ASaVehicle* Car = GetWorld()->SpawnActor<ASaVehicle>();
    FString Error;
    bool Found = false;
    const float Ground = Collision.FindGroundZFor3DCoord({Position.x, Position.y, GtaOrigin.z + 50.f}, &Found);
    const sa::Vector3 At{Position.x, Position.y, OnGround ? (Found ? Ground : GtaOrigin.z) : Position.z};
    if (!Car->Load(ContentRoot, Name, At, 0.f, Collision, GtaOrigin, -1, Error))
    {
        UE_LOG(LogSaScriptGame, Error, TEXT("Scripts: CREATE_CAR %s: %s"), *Name, *Error);
        Car->Destroy();
        return nullptr;
    }
    // The CAutomobile constructor's hydraulics roll (SaVehicleUpgrades.cpp).
    VehicleUpgradesService().OnAutomobileCreated(*Car);
    // CCarCtrl::CreateCarForScript (0x431F80): the given height (or the ground's) is the model's
    // base; the centre goes up by GetDistanceFromCentreOfMassToBaseOfModel (0x536BE0).
    {
        sa::VehiclePhysicsState& State = Car->Physics();
        State.matrix.position.z = At.z - State.collision.boxMin.z;
        // CreateCarForScript (0x432006..0x4320E0): SetStatus(STATUS_ABANDONED); with the mission
        // clean-up flag of CREATE_CAR no PlaceOnRoadProperly, and m_bIsStaticWaitingForCollision.
        // CBike's constructor (0x6BF430) clears m_nBikeFlags, but CCarCtrl::
        // GetNewVehicleDependingOnCarModel, which CreateCarForScript calls, then puts every new
        // CBike and CBmx on its side stand (0x42151B, 0x42155C: m_nBikeFlags |= 0x10). The bike
        // settles on its suspension and stands (bug 213); without the stand a riderless BMX falls
        // over (bug 239; frame of the original: build/original-frames/239).
        if (State.kind == sa::VehicleKind::Bike || State.kind == sa::VehicleKind::Bmx)
        {
            State.status = 4;
            State.bike.hasRider = false;
            State.bike.flags = static_cast<std::uint8_t>(State.bike.flags | 0x10);
            ScriptCarsWaitingForCollision.Add(Car);
        }
    }
    Car->UpdateVisual();
    ScriptCars.Add(Car);
    UE_LOG(LogSaScriptGame, Display, TEXT("Scripts: CREATE_CAR %s at %.2f %.2f %.2f (parked)."), *Name, At.x, At.y, At.z);
    return Car;
}

void ASaBootstrapGameMode::ScriptPlaceCar(ASaVehicle& Car, const sa::Vector3* Position, float Heading)
{
    // SET_CAR_HEADING turns the car where it stands; SET_CAR_COORDINATES
    // (CCarCtrl::SetCoordsOfScriptCar) gives the model's base, as CREATE_CAR does: the centre is
    // GetDistanceFromCentreOfMassToBaseOfModel above it. Its ground search for z <= -100 is not
    // ported.
    sa::VehiclePhysicsState& State = Car.Physics();
    const sa::Vector3 Centre = Position ? sa::Vector3{Position->x, Position->y, Position->z - State.collision.boxMin.z}
                                        : State.matrix.position;
    sa::SetRotateZOnly(State.matrix, Heading);
    State.matrix.position = Centre;
    Car.UpdateVisual();
}

void ASaBootstrapGameMode::ScriptSetCarCoordinates(ASaVehicle& Car, const sa::Vector3& Position)
{
    // CCarCtrl::SetCoordsOfScriptCar (0x4342A0, from the case 0x467DB5 with "base" set): a z of
    // -100 or less is CWorld::FindGroundZForCoord's; the centre goes
    // GetDistanceFromCentreOfMassToBaseOfModel above it; SetIsStatic(false); Teleport(centre,
    // false); an automobile (class 0, and 11) is laid on the road (CAutomobile::
    // PlaceOnRoadProperly), a bike by CBike::PlaceOnRoadProperly (0x6BEEB0, not ported: logged,
    // it keeps the given height and its turn); then ClearSpaceForMissionEntity and
    // JoinCarWithRoadAccordingToMission (not ported: logged).
    sa::VehiclePhysicsState& State = Car.Physics();
    sa::Vector3 Centre = Position;
    if (Centre.z <= -100.f)
    {
        bool Found = false;
        const float Ground = Collision.FindGroundZFor3DCoord({Centre.x, Centre.y, 1000.f}, &Found);
        Centre.z = Found ? Ground : Centre.z;
    }
    Centre.z = Centre.z - State.collision.boxMin.z;
    State.entityFlags &= ~sa::VehicleEntityFlag::kIsStatic;
    static TSaPerRun<bool> bLoggedBike, bLoggedJoin;
    if (State.kind == sa::VehicleKind::Bike || State.kind == sa::VehicleKind::Bmx)
    {
        // CBike::Teleport (0x6BCFC0) is the same as CAutomobile's for the speeds; its suspension
        // reset is CBike::ResetSuspension (0x6B6740), not ported.
        State.matrix.position = Centre;
        State.moveSpeed = {};
        State.turnSpeed = {};
        if (!bLoggedBike)
        {
            bLoggedBike = true;
            UE_LOG(LogSaScriptGame, Display, TEXT("Scripts: SET_CAR_COORDINATES of a bike: CBike::ResetSuspension and "
                "CBike::PlaceOnRoadProperly are not ported (the bike keeps the given height)."));
        }
    }
    else
    {
        sa::scriptcar::TeleportAutomobile(State, Centre);
        if (State.kind == sa::VehicleKind::Automobile)
        {
            sa::scriptcar::PlaceAutomobileOnRoadProperly(State,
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
        }
    }
    if (!bLoggedJoin)
    {
        bLoggedJoin = true;
        UE_LOG(LogSaScriptGame, Display, TEXT("Scripts: SET_CAR_COORDINATES: CTheScripts::ClearSpaceForMissionEntity and "
            "CCarCtrl::JoinCarWithRoadAccordingToMission are not ported."));
    }
    Car.UpdateVisual();
    UE_LOG(LogSaScriptGame, Display, TEXT("Scripts: SET_CAR_COORDINATES %s to %.2f %.2f %.2f: centre at %.2f %.2f %.2f."),
        *Car.Model().Name, Position.x, Position.y, Position.z, State.matrix.position.x, State.matrix.position.y,
        State.matrix.position.z);
}

void ASaBootstrapGameMode::ScriptLoadCutscene(const FString& Name)
{
    if (!CutscenePlayer)
    {
        UE_LOG(LogSaScriptGame, Error, TEXT("Scripts: LOAD_CUTSCENE %s without the cutscene player."), *Name);
        return;
    }
    FString Error;
    if (!CutscenePlayer->LoadCutscene(Name, Error))
    {
        UE_LOG(LogSaScriptGame, Error, TEXT("Scripts: LOAD_CUTSCENE %s: %s"), *Name, *Error);
        return;
    }
    CutsceneLoadScene();
    // LoadCutsceneData_preload (0x5B05A0, 0x5B0653) saves the densities and
    // LoadCutsceneData_postload (0x5AFBD4) sets both to 0: no peds or cars are made for the
    // cutscene and after it until DeleteCutsceneData puts them back.
    CutscenePrevPedDensity = PedDensityMultiplier;
    CutscenePrevCarDensity = CarDensityMultiplier;
    PedDensityMultiplier = 0.f;
    CarDensityMultiplier = 0.f;
    // LoadCutsceneData_preload (0x5B05A0): the extra colour is saved and the .cut file's own
    // started, or stopped.
    CutscenePrevExtraColour = TimeCycle.ExtraColour();
    CutscenePrevExtraColourOn = TimeCycle.ExtraColourOn();
    const std::int32_t Extra = CutscenePlayer->Core().File().extraColour;
    if (Extra >= 0)
    {
        TimeCycle.StartExtraColour(Extra, false);
    }
    else
    {
        TimeCycle.StopExtraColour(false);
    }
    UE_LOG(LogSaScriptGame, Display, TEXT("Scripts: LOAD_CUTSCENE %s."), *Name);
}

void ASaBootstrapGameMode::ScriptClearCutscene()
{
    if (!CutscenePlayer)
    {
        return;
    }
    UE_LOG(LogSaScriptGame, Display, TEXT("Scripts: CLEAR_CUTSCENE at %d ms%s."), CutscenePlayer->TimeInMilliseconds(),
        CutscenePlayer->WasSkipped() ? TEXT(" (skipped)") : TEXT(""));
    // DeleteCutsceneData_overlay (0x5AFEEE): with the camera data loaded, RestoreWithJumpCut.
    const bool bCameraData = CutscenePlayer->Core().HasCameraData();
    CutscenePlayer->Clear();
    if (bCameraData)
    {
        CameraRestoreWithJumpCut(TEXT("end of cutscene"));
    }
    // DeleteCutsceneData_overlay (0x5AFD83, 0x5AFD8F): the densities saved at the load.
    PedDensityMultiplier = CutscenePrevPedDensity;
    CarDensityMultiplier = CutscenePrevCarDensity;
    // DeleteCutsceneData_overlay (0x5AFD60): the extra colour saved at the load comes back.
    if (CutscenePrevExtraColourOn)
    {
        TimeCycle.StartExtraColour(CutscenePrevExtraColour, false);
    }
    else
    {
        TimeCycle.StopExtraColour(false);
    }
}

void ASaBootstrapGameMode::ApplyCameraView(const FVector& Location, const FRotator& Rotation, float Fov)
{
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    APawn* Pawn = Player ? Player->GetPawn() : nullptr;
    if (!Pawn)
    {
        return;
    }
    Pawn->SetActorLocation(Location);
    Player->SetControlRotation(Rotation);
    if (Player->PlayerCameraManager)
    {
        // CDraw::SetFOV: the camera's horizontal FOV.
        Player->PlayerCameraManager->SetFOV(Fov);
    }
    const FRotationMatrix Axes(Rotation);
    const FVector Forward = Axes.GetUnitAxis(EAxis::X), Up = Axes.GetUnitAxis(EAxis::Z);
    DrawnCameraPosition = {GtaOrigin.x + static_cast<float>(Location.X) / 100.0f,
        GtaOrigin.y - static_cast<float>(Location.Y) / 100.0f, GtaOrigin.z + static_cast<float>(Location.Z) / 100.0f};
    DrawnCameraForward = {static_cast<float>(Forward.X), -static_cast<float>(Forward.Y), static_cast<float>(Forward.Z)};
    DrawnCameraUp = {static_cast<float>(Up.X), -static_cast<float>(Up.Y), static_cast<float>(Up.Z)};
    DrawnCameraSet = true;
}

// CWorld::Process for the script's parked bikes (bug 213): each one's ProcessControl with no driver,
// then the collision passes with the other vehicles (StepVehiclesJointly) and PreRender. The
// player's vehicle and the traffic step elsewhere. Parked automobiles are still not stepped
// (logged once): their placement on the collision box's base is where they rest.
void ASaBootstrapGameMode::StepParkedScriptBikes()
{
    ParkedBikesStepped.Reset();
    RecordedCarsStepped.Reset();
    const sa::TimerState& Time = Timer.State();
    static TSaPerRun<bool> bLoggedCars;
    for (ASaVehicle* Car : ScriptCars)
    {
        if (!Car || Car == Vehicle.Get() || IsTrafficCar(Car) || !Car->PhysicsWorld() ||
            (ScriptWorld && ScriptWorld->IsCarDrivenByAI(Car)))
        {
            continue; // the AI drivers' cars step in FSaScriptWorld::StepCarMissions
        }
        sa::VehiclePhysicsState& State = Car->Physics();
        if (State.kind != sa::VehicleKind::Bike && State.kind != sa::VehicleKind::Bmx)
        {
            if (!bLoggedCars)
            {
                bLoggedCars = true;
                UE_LOG(LogSaScriptGame, Display, TEXT("Scripts: parked script automobiles are not stepped (%s): "
                    "they stand where CREATE_CAR put them."), *Car->Model().Name);
            }
            continue;
        }
        if (ScriptCarsWaitingForCollision.Contains(Car))
        {
            // m_bIsStaticWaitingForCollision: CColStore::HasCollisionLoaded stands for the ground
            // under the bike being in the collision world.
            bool Found = false;
            const sa::Vector3& P = State.matrix.position;
            Collision.FindGroundZFor3DCoord({P.x, P.y, P.z + 2.f}, &Found);
            if (!Found)
            {
                continue;
            }
            ScriptCarsWaitingForCollision.Remove(Car);
            UE_LOG(LogSaScriptGame, Display, TEXT("Scripts: parked %s at %.2f %.2f %.2f: collision in, physics runs."),
                *Car->Model().Name, P.x, P.y, P.z);
        }
        // CVehicle::m_pDriver: a script ped in the driver's seat keeps the bike's balance in
        // CBike::ProcessAI (bug 241); CREATE_CAR leaves none.
        State.bike.hasRider = ScriptWorld && ScriptWorld->CarHasScriptDriver(Car);
        const bool bRecorded = ScriptWorld && ScriptWorld->IsCarPlayingRecording(Car);
        sa::VehicleFrameInput In;
        In.timeStep = Time.timeStep;
        In.rate = Rate;
        In.windDirection = GameWeather.State().windDir;
        In.timeInMilliseconds = Time.timeInMilliseconds;
        In.frameCounter = Time.frameCounter;
        In.wetRoads = GameWeather.State().wetRoads;
        In.driverLeaving = true;
        In.notPlayerVehicle = true;
        In.missionVehicle = true; // created by a script: MISSION_VEHICLE
        In.perfectHandling = CheatActive(sa::cheat::PerfectHandling);
        In.allCarsHaveNitro = CheatActive(sa::cheat::AllCarsHaveNitro);
        In.carsFly = CheatActive(sa::cheat::CarsFly);
        In.boatsFly = CheatActive(sa::cheat::BoatsFly);
        if (PedPhysicsWorld)
        {
            Car->PhysicsWorld()->objects = PedPhysicsWorld.Get();
        }
        if (bRecorded)
        {
            // Played back without CarAI: PreRender and the snapshot follow the recording's frame
            // (FSaScriptWorld::Step), as for the driven cars in StepCarMissions.
            if (Car->StepControl(In))
            {
                JointVehicles.Add({Car, false});
            }
            RecordedCarsStepped.Add(Car);
            continue;
        }
        if (Car->StepControl(In))
        {
            JointVehicles.Add({Car, true});
        }
        else
        {
            Car->FinishStep();
        }
        ParkedBikesStepped.Add(Car);
    }
}

void ASaBootstrapGameMode::FinishParkedScriptBikes()
{
    for (const TWeakObjectPtr<ASaVehicle>& Weak : ParkedBikesStepped)
    {
        if (ASaVehicle* Car = Weak.Get())
        {
            Car->CalculateLightingFromCollision(DNBalance);
            Car->SnapshotVisual();
        }
    }
}

void ASaBootstrapGameMode::DrawParkedScriptBikes(float Alpha)
{
    for (const TWeakObjectPtr<ASaVehicle>& Weak : ParkedBikesStepped)
    {
        ASaVehicle* Car = Weak.Get();
        if (Car && Car != Vehicle.Get())
        {
            Car->DrawVisual(Alpha);
        }
    }
}
