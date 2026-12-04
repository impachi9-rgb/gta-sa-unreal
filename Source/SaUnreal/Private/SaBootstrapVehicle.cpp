// The game mode's vehicle part: one automobile placed with -SaVehicle=<name>, the player in
// its driver's seat with -SaDrive, the PC keyboard as CPad while driving, an optional fixed
// route (-SaVehicleRoute=) and a per-frame log (-SaVehicleLog=). docs/notes/vehicle-ingame.ru.md.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaUserFiles.h"

#include "Engine/World.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Camera/PlayerCameraManager.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#include "SaVehicle.h"
#include "AnimManager.h"
#include "AnimManagerMoveAnims.h"
#include "CarEnterExit.h"
#include "CarLineUp.h"
#include "LeaveCar.h"
#include "PathFind.h"
#include "PedOutOfCollision.h"
#include "PedPhysics.h"
#include "PedVehicles.h"
#include "VehicleModel.h"
#include "VehiclePad.h"

#include <cmath>

namespace
{
// What CCamera::ImproveNearClip reads for the vehicle cameras: CalculateGroundHeight(0) over the
// collision world at TheCamera's matrix (the view of the last frame). The vehicle branch reads
// neither the water nor a ped's spheres.
class FSaVehicleNearClip final : public sa::NearClipEnvironment
{
public:
    FSaVehicleNearClip(sa::CollisionWorld& InWorld, sa::CameraGroundHeightState& InState, const sa::Vector3& InCamera)
        : World(InWorld), State(InState), Camera(InCamera) {}
    float GroundHeight() override { return sa::CalculateGroundHeight(State, World, Camera, 0); }

private:
    sa::CollisionWorld& World;
    sa::CameraGroundHeightState& State;
    sa::Vector3 Camera;
};
}

DEFINE_LOG_CATEGORY_STATIC(LogSaVehicleGame, Log, All);

bool SaParseRoute(const FString& Text, TArray<FSaRouteStep>& Steps, FString& Error)
{
    TArray<FString> Lines;
    Text.ParseIntoArrayLines(Lines);
    Steps.Reset();
    for (const FString& Raw : Lines)
    {
        FString Line = Raw;
        int32 Hash;
        if (Line.FindChar(TEXT('#'), Hash))
        {
            Line.LeftInline(Hash);
        }
        TArray<FString> Fields;
        Line.ParseIntoArrayWS(Fields);
        if (Fields.IsEmpty())
        {
            continue;
        }
        FSaRouteStep Step;
        Step.Time = static_cast<uint32>(FCString::Atoi(*Fields[0]));
        for (int32 I = 1; I < Fields.Num(); ++I)
        {
            const FString Key = Fields[I].ToUpper();
            if (Key == TEXT("W")) Step.Keys.accelerate = true;
            else if (Key == TEXT("S")) Step.Keys.brake = true;
            else if (Key == TEXT("A")) Step.Keys.steerLeft = true;
            else if (Key == TEXT("D")) Step.Keys.steerRight = true;
            else if (Key == TEXT("SPACE")) Step.Keys.handbrake = true;
            else if (Key == TEXT("CTRL")) Step.Keys.fireAlt = true;
            else if (Key == TEXT("UP")) Step.Keys.steerUp = true;
            else if (Key == TEXT("DOWN")) Step.Keys.steerDown = true;
            else if (Key == TEXT("LEFT")) Step.Keys.steerLeft = true;
            else if (Key == TEXT("RIGHT")) Step.Keys.steerRight = true;
            else if (Key == TEXT("G")) Step.Keys.landingGear = true;
            else if (Key == TEXT("Q")) Step.Keys.lookLeft = true;
            else if (Key == TEXT("E")) Step.Keys.lookRight = true;
            else if (Key != TEXT("-"))
            {
                Error = TEXT("unknown key ") + Fields[I];
                return false;
            }
        }
        if (!Steps.IsEmpty() && Step.Time < Steps.Last().Time)
        {
            Error = TEXT("route steps are not in time order");
            return false;
        }
        Steps.Add(Step);
    }
    return !Steps.IsEmpty() || (Error = TEXT("empty route"), false);
}

bool SaParseReplay(const FString& Text, TArray<FSaReplayFrame>& Frames, FString& Error)
{
    TArray<FString> Lines;
    Text.ParseIntoArrayLines(Lines);
    Frames.Reset();
    if (Lines.Num() < 2)
    {
        Error = TEXT("no frames");
        return false;
    }
    TArray<FString> Header;
    Lines[0].ParseIntoArray(Header, TEXT(","));
    const auto Column = [&Header](const TCHAR* Name) { return Header.IndexOfByKey(FString(Name)); };
    const int32 Tx = Column(TEXT("tx"));
    if (Tx == INDEX_NONE || Column(TEXT("x")) != 7)
    {
        Error = TEXT("not a vehicle_route.py recording with turn speeds");
        return false;
    }
    for (int32 L = 1; L < Lines.Num(); ++L)
    {
        TArray<FString> F;
        Lines[L].ParseIntoArray(F, TEXT(","));
        if (F.Num() < Header.Num())
        {
            continue;
        }
        const auto Num = [&F](int32 I) { return FCString::Atof(*F[I]); };
        FSaReplayFrame Frame;
        Frame.Frame = static_cast<uint32>(FCString::Atoi64(*F[0]));
        Frame.RouteMs = static_cast<uint32>(FCString::Atoi64(*F[1]));
        Frame.Step = Num(2);
        Frame.Pad.steerLeftRight = static_cast<std::int16_t>(FCString::Atoi(*F[3]));
        Frame.Pad.accelerate = static_cast<std::int16_t>(FCString::Atoi(*F[4]));
        Frame.Pad.brake = static_cast<std::int16_t>(FCString::Atoi(*F[5]));
        Frame.Pad.handbrake = FCString::Atoi(*F[6]) != 0;
        Frame.Position = {Num(7), Num(8), Num(9)};
        Frame.Forward = {Num(10), Num(11), Num(12)};
        Frame.Up = {Num(13), Num(14), Num(15)};
        Frame.MoveSpeed = {Num(16), Num(17), Num(18)};
        Frame.TurnSpeed = {Num(Tx), Num(Tx + 1), Num(Tx + 2)};
        Frames.Add(Frame);
    }
    return !Frames.IsEmpty() || (Error = TEXT("no frames"), false);
}

void ASaBootstrapGameMode::SpawnVehicle()
{
    const TCHAR* CommandLine = SaCommandLine();
    FString Name, ContentRoot;
    if (!FParse::Value(CommandLine, TEXT("SaVehicle="), Name))
    {
        return;
    }
    if (!FParse::Value(CommandLine, TEXT("SaContentRoot="), ContentRoot))
    {
        UE_LOG(LogSaVehicleGame, Error, TEXT("-SaVehicle needs -SaContentRoot."));
        return;
    }
    // -SaVehicleAt=x,y,heading[,z] (GTA metres, degrees): where the car stands; without it,
    // five metres north of the level origin, facing north. The centre goes to the ground plus
    // the collision box's depth below it.
    float X = GtaOrigin.x, Y = GtaOrigin.y + 5.f, Heading = 0.f, Z = 0.f;
    bool HasZ = false;
    FString At;
    if (FParse::Value(CommandLine, TEXT("SaVehicleAt="), At, false))
    {
        TArray<FString> Parts;
        At.ParseIntoArray(Parts, TEXT(","));
        if (Parts.Num() >= 3)
        {
            X = FCString::Atof(*Parts[0]);
            Y = FCString::Atof(*Parts[1]);
            Heading = FMath::DegreesToRadians(FCString::Atof(*Parts[2]));
        }
        if (Parts.Num() >= 4)
        {
            Z = FCString::Atof(*Parts[3]);
            HasZ = true;
        }
    }
    int32 Colours = -1;
    FParse::Value(CommandLine, TEXT("SaVehicleColours="), Colours);
    Vehicle = GetWorld()->SpawnActor<ASaVehicle>();
    FString Error;
    bool Found = false;
    const float Ground = Collision.FindGroundZFor3DCoord({X, Y, GtaOrigin.z + 50.f}, &Found);
    if (!HasZ)
    {
        Z = Found ? Ground : GtaOrigin.z;
        if (!Found)
        {
            UE_LOG(LogSaVehicleGame, Warning, TEXT("Vehicle %s: no ground at %.1f, %.1f yet (its collision is not streamed in); placed at %.1f, give -SaVehicleAt a height."),
                *Name, X, Y, Z);
        }
    }
    // Placed on the ground at rest, the suspension settles from here.
    if (!Vehicle->Load(ContentRoot, Name, {X, Y, Z}, Heading, Collision, GtaOrigin, Colours, Error))
    {
        UE_LOG(LogSaVehicleGame, Error, TEXT("Vehicle %s: %s"), *Name, *Error);
        Vehicle->Destroy();
        Vehicle = nullptr;
        return;
    }
    if (!HasZ && Vehicle->Physics().kind == sa::VehicleKind::Boat)
    {
        // A boat starts on the water when there is water under it.
        float Level = 0.f;
        if (Water.GetWaterLevelNoWaves({X, Y, GtaOrigin.z}, Level))
        {
            Vehicle->Physics().matrix.position.z = Level + 0.5f;
            Vehicle->UpdateVisual();
        }
    }
    else if (!HasZ)
    {
        // The car's base on the ground (CCarCtrl::GenerateOneRandomCar puts the centre at
        // ground - boxMin.z).
        sa::VehiclePhysicsState& State = Vehicle->Physics();
        State.matrix.position.z = Z - State.collision.boxMin.z;
        Vehicle->UpdateVisual();
    }
    if (FParse::Param(CommandLine, TEXT("SaVehicleUpsideDown")))
    {
        // A check of the crawl out (bug 193): the car turned over its length onto its roof, its
        // roof (the box's top) on the ground, and left to settle.
        sa::VehiclePhysicsState& State = Vehicle->Physics();
        State.matrix.right = {-State.matrix.right.x, -State.matrix.right.y, -State.matrix.right.z};
        State.matrix.up = {-State.matrix.up.x, -State.matrix.up.y, -State.matrix.up.z};
        // Z is the ground (or -SaVehicleAt's height, or the origin's when the collision there is
        // not in yet: give the height then).
        State.matrix.position.z = Z + State.collision.boxMax.z;
        Vehicle->UpdateVisual();
        UE_LOG(LogSaVehicleGame, Display, TEXT("Vehicle %s turned onto its roof at %.2f, %.2f, %.2f."), *Name,
            State.matrix.position.x, State.matrix.position.y, State.matrix.position.z);
    }
    if (FParse::Param(CommandLine, TEXT("SaVehicleDoorOpen")) && !Vehicle->Model().IsBike)
    {
        // A check of entering by an open door (bug 272): both front doors fully open, as a
        // ped who got out and walked away leaves one (CDoor::Open(1)).
        Vehicle->DoorOpenAngle[0] = sa::CarDoorAngle(1.f, false);
        Vehicle->DoorOpenAngle[2] = sa::CarDoorAngle(1.f, true);
        Vehicle->UpdateVisual();
        UE_LOG(LogSaVehicleGame, Display, TEXT("Vehicle %s: the front doors are open."), *Name);
    }
    VehicleSession = MakeUnique<FSaVehicleSession>();
    VehicleSession->RecordingCar.physics = &Vehicle->Physics();
    LoadCarRecordings(ContentRoot);
    // The level's CObjects (their state lives in the ped's world, which steps them).
    Vehicle->PhysicsWorld()->objects = PedPhysicsWorld.Get();
    PlayerInVehicle = FParse::Param(CommandLine, TEXT("SaDrive"));
    FString RoutePath, LogFile;
    if (FParse::Value(CommandLine, TEXT("SaVehicleRoute="), RoutePath))
    {
        FString Text;
        if (!FFileHelper::LoadFileToString(Text, *RoutePath) || !SaParseRoute(Text, VehicleSession->Route, Error))
        {
            UE_LOG(LogSaVehicleGame, Error, TEXT("Route %s: %s"), *RoutePath, Error.IsEmpty() ? TEXT("unreadable") : *Error);
        }
        else
        {
            // The route starts after one second of standing still (the suspension settles).
            VehicleSession->RouteWait = 50 * SimHz / 30; // 50 steps of 30 Hz at any step rate
            VehicleSession->RouteSpawn = Vehicle->Physics().matrix.position;
            PlayerInVehicle = true;
            UE_LOG(LogSaVehicleGame, Display, TEXT("Route %s: %d steps, %u ms."), *RoutePath, VehicleSession->Route.Num(),
                VehicleSession->Route.Last().Time);
        }
    }
    FString ReplayPath;
    if (FParse::Value(CommandLine, TEXT("SaVehicleReplay="), ReplayPath))
    {
        FString Text;
        if (!FFileHelper::LoadFileToString(Text, *ReplayPath) || !SaParseReplay(Text, VehicleSession->Replay, Error))
        {
            UE_LOG(LogSaVehicleGame, Error, TEXT("Replay %s: %s"), *ReplayPath, Error.IsEmpty() ? TEXT("unreadable") : *Error);
            VehicleSession->Replay.Reset();
        }
        else
        {
            // Start from the state at the end of the frame before the first input: the car is
            // put there as tools/vehicle_route.py put it in the original (MakeAutomobile's wheels).
            int32 First = 0;
            while (First < VehicleSession->Replay.Num() && VehicleSession->Replay[First].Pad.accelerate == 0 &&
                   VehicleSession->Replay[First].Pad.brake == 0 && VehicleSession->Replay[First].Pad.steerLeftRight == 0)
            {
                ++First;
            }
            const FSaReplayFrame& Start = VehicleSession->Replay[FMath::Max(First - 1, 0)];
            sa::VehiclePhysicsState& State = Vehicle->Physics();
            // The original's car was resting on its wheels when the tool put it there: settle
            // this one at the start pose for 200 frames of 50/30, then put it exactly where the
            // recording begins, keeping the settled suspension.
            const auto PlaceAtStart = [&State, &Start]()
            {
                State.matrix.forward = Start.Forward;
                State.matrix.up = Start.Up;
                const sa::Vector3& F = Start.Forward;
                const sa::Vector3& U = Start.Up;
                State.matrix.right = {F.y * U.z - F.z * U.y, F.z * U.x - F.x * U.z, F.x * U.y - F.y * U.x};
                State.matrix.position = Start.Position;
                State.moveSpeed = {};
                State.turnSpeed = {};
            };
            PlaceAtStart();
            for (int32 Settle = 0; Settle < 200; ++Settle)
            {
                sa::VehicleFrameInput Rest;
                Rest.timeStep = 50.f / 30.f;
                Vehicle->Step(Rest);
            }
            State.matrix.forward = Start.Forward;
            State.matrix.up = Start.Up;
            const sa::Vector3& F = Start.Forward;
            const sa::Vector3& U = Start.Up;
            State.matrix.right = {F.y * U.z - F.z * U.y, F.z * U.x - F.x * U.z, F.x * U.y - F.y * U.x};
            State.matrix.position = Start.Position;
            State.moveSpeed = Start.MoveSpeed;
            State.turnSpeed = Start.TurnSpeed;
            VehicleSession->ReplayNext = FMath::Max(First, 0);
            PlayerInVehicle = true;
            UE_LOG(LogSaVehicleGame, Display, TEXT("Replay %s: %d frames, starting at frame %u."), *ReplayPath,
                VehicleSession->Replay.Num(), VehicleSession->Replay[VehicleSession->ReplayNext].Frame);
        }
    }
    if (FParse::Value(CommandLine, TEXT("SaVehicleLog="), LogFile))
    {
        VehicleSession->Log.Reset(
            SaUserFiles::MayWrite(LogFile, TEXT("-SaVehicleLog")) ? IFileManager::Get().CreateFileWriter(*LogFile) : nullptr);
        if (VehicleSession->Log)
        {
            FString Header = TEXT("frame,route_ms,step,steer,accel,brake,handbrake,x,y,z,fx,fy,fz,ux,uy,uz,vx,vy,vz,gear,steer_angle,wheels");
            if (Vehicle->Model().Plane) Header+=TEXT(",plane_yaw,plane_pitch,plane_roll,plane_throttle,landing_gear,prop_speed,stall_ms");
            Header+=TEXT("\n");
            VehicleSession->Log->Serialize(TCHAR_TO_ANSI(*Header), Header.Len());
        }
    }
    InitDriveRoute();
    // The drawn frames start where the car now stands (not slid from where Load put it).
    Vehicle->UpdateVisual();
    if (PlayerInVehicle && PedPhysicsWorld)
    {
        // The driver is out of the world (CWorld::Remove in CTaskSimpleCarSetPedInAsDriver).
        PedPhysicsWorld->RemovePed();
    }
    if (PlayerInVehicle && PedActor)
    {
        // -SaDrive / a route: the player starts in the seat.
        VehicleSession->CarTask = ESaCarTask::Driving;
        StartVehicleSitting(1000.f);
    }
}

void ASaBootstrapGameMode::UpdateVehicle()
{
    if (!Vehicle || !VehicleSession)
    {
        return;
    }
    FSaVehicleSession& Session = *VehicleSession;
    const sa::TimerState& Time = Timer.State();
    // -SaEnterCarAt=s[,s...]: F pressed at the first step after these seconds of host time
    // (captures).
    FString PressText;
    if (FParse::Value(SaCommandLine(), TEXT("SaEnterCarAt="), PressText, false))
    {
        TArray<FString> Presses;
        PressText.ParseIntoArray(Presses, TEXT(","));
        if (Session.PressesDone < Presses.Num() &&
            ElapsedMilliseconds >= FCString::Atod(*Presses[Session.PressesDone]) * 1000.0)
        {
            ++Session.PressesDone;
            Session.EnterRequested = true;
        }
    }
    // -SaVehiclePushAt=s,v: after s seconds of host time the empty car is set rolling forwards at
    // v per step (captures and checks: a car that runs into the ped, docs/notes/car-hits-ped.ru.md).
    FString PushText;
    if (!Session.PushDone && FParse::Value(SaCommandLine(), TEXT("SaVehiclePushAt="), PushText, false))
    {
        TArray<FString> Parts;
        PushText.ParseIntoArray(Parts, TEXT(","));
        if (Parts.Num() == 2 && ElapsedMilliseconds >= FCString::Atod(*Parts[0]) * 1000.0)
        {
            Session.PushDone = true;
            // -SaVehiclePushDriven: the rolling car counts as driven by the player for the peds
            // it is about to run over (docs/notes/ped-reactions.ru.md).
            bPushedVehicleDriven = FParse::Param(SaCommandLine(), TEXT("SaVehiclePushDriven"));
            sa::VehiclePhysicsState& State = Vehicle->Physics();
            const float Speed = FCString::Atof(*Parts[1]);
            State.moveSpeed = {State.matrix.forward.x * Speed, State.matrix.forward.y * Speed,
                               State.matrix.forward.z * Speed};
            UE_LOG(LogSaVehicleGame, Display, TEXT("Vehicle pushed forwards at %.3f per step."), Speed);
        }
    }
    // A fixed route's keys (-SaVehicleRoute=); the player's own come through the action table.
    sa::DrivingKeys Keys;
    bool RadioScripted = false;
    if (PlayerInVehicle)
    {
        // -SaRadioNextAt=s[,s...]: the next-station button held for one step after these seconds
        // of host time (captures); CPad::NextStationJustUp sees it released on the step after.
        FString RadioText;
        if (FParse::Value(SaCommandLine(), TEXT("SaRadioNextAt="), RadioText, false))
        {
            TArray<FString> Presses;
            RadioText.ParseIntoArray(Presses, TEXT(","));
            if (Session.RadioPressesDone < Presses.Num() &&
                ElapsedMilliseconds >= FCString::Atod(*Presses[Session.RadioPressesDone]) * 1000.0)
            {
                ++Session.RadioPressesDone;
                RadioScripted = true;
            }
        }
    }
    // A fixed route replaces the keyboard's driving keys.
    uint32 RouteMs = 0;
    if (!Session.Route.IsEmpty())
    {
        if (!Session.RouteActive && !Session.RouteGroundSeen)
        {
            // Test harness, not the game: hold the car at its start until the collision under it
            // has streamed in; the settling steps count from then.
            bool Found = false;
            const sa::Vector3 At = Session.RouteSpawn;
            Collision.FindGroundZFor3DCoord({At.x, At.y, At.z + 5.f}, &Found);
            Session.RouteGroundSeen = Found;
            sa::VehiclePhysicsState& Held = Vehicle->Physics();
            Held.matrix.position = At;
            Held.moveSpeed = {};
            Held.turnSpeed = {};
            if (!Found)
            {
                Vehicle->UpdateVisual();
            }
            else
            {
                UE_LOG(LogSaVehicleGame, Display, TEXT("Route: ground under the car after %u ms; settling."), Time.timeInMilliseconds);
            }
        }
        if (!Session.RouteActive && Session.RouteGroundSeen && Session.RouteWait > 0 && --Session.RouteWait == 0)
        {
            Session.RouteActive = true;
            Session.RouteStart = Time.timeInMilliseconds;
            UE_LOG(LogSaVehicleGame, Display, TEXT("Route starts at %.3f, %.3f, %.3f."), Vehicle->Physics().matrix.position.x,
                Vehicle->Physics().matrix.position.y, Vehicle->Physics().matrix.position.z);
        }
        if (Session.RouteActive)
        {
            RouteMs = Time.timeInMilliseconds - Session.RouteStart;
            const FSaRouteStep* Current = &Session.Route[0];
            for (const FSaRouteStep& Step : Session.Route)
            {
                if (Step.Time <= RouteMs)
                {
                    Current = &Step;
                }
            }
            Keys = Current->Keys;
            if (RouteMs > Session.Route.Last().Time + 2000 && SmokeSeconds <= 0)
            {
                UE_LOG(LogSaVehicleGame, Display, TEXT("Route finished at %.3f, %.3f, %.3f."), Vehicle->Physics().matrix.position.x,
                    Vehicle->Physics().matrix.position.y, Vehicle->Physics().matrix.position.z);
                Session.Log.Reset();
                EndRun(TEXT("the route ended"));
            }
        }
    }
    // A recording of the original replaces the time step and the pad, one recorded frame per
    // step.
    const FSaReplayFrame* Replayed = nullptr;
    if (Session.ReplayNext != INDEX_NONE)
    {
        if (Session.ReplayNext >= Session.Replay.Num())
        {
            UE_LOG(LogSaVehicleGame, Display, TEXT("Replay finished at %.3f, %.3f, %.3f."), Vehicle->Physics().matrix.position.x,
                Vehicle->Physics().matrix.position.y, Vehicle->Physics().matrix.position.z);
            Session.ReplayNext = INDEX_NONE;
            Session.Log.Reset();
            EndRun(TEXT("the replay ended"));
            return;
        }
        Replayed = &Session.Replay[Session.ReplayNext++];
    }
    // CPad::Update: the driver's controller state through the action table (StepControls), or
    // -SaTraceInput's recorded state; a route replaces the driving keys and keeps the enter and
    // exit button.
    sa::ControllerState DriverState = PlayerInVehicle ? StepPadState : sa::ControllerState{};
    if (PlayerInVehicle && Session.RouteActive && !TraceRow)
    {
        const std::int16_t EnterExit = DriverState.buttonTriangle;
        DriverState = sa::DrivingControllerState(Keys);
        DriverState.buttonTriangle = EnterExit;
    }
    if (PlayerInVehicle && DriveRoute && !TraceRow)
    {
        StepDriveRoute(DriverState);
    }
    if (RadioScripted)
    {
        DriverState.dPadUp = 255;
    }
    Session.Pad.Update(DriverState);
    // The radio reads the pad once a 30 FPS frame (TickAudio on Rate.Tick): what the station
    // buttons held during any step of that frame, as the exe's pad over one frame (bug 85).
    // Bug 274: the wheel's notches on the station buttons are counted, each one a released
    // button of its own as at the exe's uncapped frame rate (sa::AudioRadioWorld::
    // stationWheelNotches); the step's wheel part of the pad is left out of the held state, so a
    // spin is not one long press. Which button the wheel is comes from the action table.
    bool bWheelUp = false, bWheelDown = false;
    if (PlayerInVehicle && StepWheelNotches != 0 && !TraceRow)
    {
        sa::ControllerConfig Table = PlayerControls; // AffectPadFromMouse keeps state; a copy
        sa::ControllerPadContext Context;
        Context.playerDriving = true;
        Context.cameraMode = PedCameraMode;
        Context.controlMethod = MenuSettings.controlMethod;
        sa::MouseButtons Turn;
        Turn.wheelUp = StepWheelNotches > 0;
        Turn.wheelDown = StepWheelNotches < 0;
        sa::ControllerState Wheel;
        Table.ClearSimButtonPressCheckers();
        Table.AffectPadFromMouse(Turn, Context, Wheel);
        bWheelUp = Wheel.dPadUp != 0;
        bWheelDown = Wheel.dPadDown != 0;
        const int32 Notches = FMath::Abs(StepWheelNotches);
        RadioFrameWheelNotches += bWheelUp ? Notches : bWheelDown ? -Notches : 0;
    }
    RadioFrameUp |= Session.Pad.newState.dPadUp != 0 && (!bWheelUp || RadioScripted);
    RadioFrameDown |= Session.Pad.newState.dPadDown != 0 && !bWheelDown;
    RadioFrameSkip |= Session.Pad.newState.radioTrackSkip != 0;
    if (PlayerInVehicle)
    {
        TracePad = Session.Pad.newState;
    }
    sa::VehicleFrameInput In;
    In.timeStep = Time.timeStep;
    In.rate = Rate;
    In.windDirection = GameWeather.State().windDir;
    In.timeInMilliseconds = Time.timeInMilliseconds;
    In.frameCounter = Time.frameCounter;
    In.drivingSkill = PlayerStats.GetFatAndMuscleModifier(14);
    In.percentageProgress = PlayerStats.GetPercentageProgress();
    for (std::size_t I=0; I<In.statModifiers.size(); ++I)
        In.statModifiers[I]=PlayerStats.GetFatAndMuscleModifier(static_cast<std::uint32_t>(I));
    In.hugeBunnyHop = CheatActive(sa::cheat::HugeBunnyHop);
    In.perfectHandling = CheatActive(sa::cheat::PerfectHandling);   // 0x96914C
    In.allCarsHaveNitro = CheatActive(sa::cheat::AllCarsHaveNitro); // 0x969165
    In.carsFly = CheatActive(sa::cheat::CarsFly); // 0x969160
    In.boatsFly = CheatActive(sa::cheat::BoatsFly); // 0x969153
    In.wetRoads = GameWeather.State().wetRoads;
    In.carsOnWater = CheatActive(sa::cheat::CarsOnWater); // 0x969152
    // Boats and cars float on the level's water (CWaterLevel) with the waves of the weather.
    Vehicle->PhysicsWorld()->water = WaterLoaded ? &Water : nullptr;
    Vehicle->PhysicsWorld()->waves = {Time.timeInMilliseconds, 0, GameWeather.State().wavyness, GameWeather.State().sunGlare};
    if (Replayed)
    {
        // The pad read with a recorded row is the one the game's next frame uses (measured:
        // the original's state lags the same pad by one frame), so frame k takes row k-1's pad.
        const int32 Index = Session.ReplayNext - 1;
        In.timeStep = Replayed->Step;
        In.pad = Index > 0 ? Session.Replay[Index - 1].Pad : sa::VehiclePadInput{};
        RouteMs = Replayed->RouteMs;
    }
    else if (PlayerInVehicle && (Session.CarTask == ESaCarTask::Driving || Session.CarTask == ESaCarTask::WaitToSlowDown
        || !PedActor))
    {
        // CAutomobile::ProcessControl reads the pad while the driver's ped state is not
        // PEDSTATE_EXIT_CAR: through CTaskSimpleCarWaitToSlowDown too.
        In.pad = sa::DriverPadInput(Session.Pad);
        if (Vehicle->Model().Heli)
        {
            // CHeli::ProcessControlInputs (0x6C4830) flies by mouse with CCamera::m_bUseMouse3rdPerson
            // and the menu's "Mouse flying controls" (CVehicle::m_bEnableMouseFlying): the step's
            // mouse, y as CPad::UpdateMouse gives it (the cameras take the same). Other vehicles get
            // no mouse yet (the quad bike's mouse steering in the air stays off).
            In.mouseX = StepMouseX;
            In.mouseY = -StepMouseY * (MenuSettings.invertMouseY ? -1.f : 1.f);
            In.useMouse3rdPerson = MenuSettings.controlMethod == 0;
            In.enableMouseFlying = MenuSettings.mouseFlying;
            static bool bLoggedHeliKeepClear = false;
            if (In.pad.disablePlayerControls && !bLoggedHeliKeepClear)
            {
                bLoggedHeliKeepClear = true;
                UE_LOG(LogSaVehicleGame, Display, TEXT("Heli: player controls off, the speed is capped at 0.28; "
                    "CPlayerPed::KeepAreaAroundPlayerClear (0x60C1E0) is not ported (docs/notes/heli.ru.md)."));
            }
        }
    }
    sa::CarAIControls ScriptAi;
    if (!Replayed && PlayerInVehicle && Session.CarTask == ESaCarTask::Driving && ScriptWorld &&
        ScriptWorld->PlayerCarAIControls(ScriptAi))
    {
        // The player's scripted driving task (TASK_CAR_DRIVE_TO_COORD / TASK_CAR_MISSION): his
        // car takes CCarCtrl::SteerAICarWithPhysics' controls, not the pad (STATUS_PHYSICS).
        In.pad = {};
        In.aiDriven = true;
        In.aiSteerAngle = ScriptAi.steerAngle;
        In.aiGasPedal = ScriptAi.gasPedal;
        In.aiBrakePedal = ScriptAi.brakePedal;
        In.aiHandbrake = ScriptAi.handbrake;
    }
    if (!PlayerInVehicle || Session.CarTask == ESaCarTask::GetOut || Session.CarTask == ESaCarTask::CloseOutside)
    {
        // No driver, or the driver getting out: the automatic handbrake and brake.
        In.driverLeaving = true;
    }
    else if (PedActor && !Vehicle->Model().IsBike && sa::LeaveCarAutomaticHandbrake(true,
        Session.CarTask == ESaCarTask::JumpOut, Session.Pad.GetExitVehicle(), false,
        Session.CarTask == ESaCarTask::WaitToSlowDown))
    {
        // CAutomobile::ProcessControlInputs (0x6AD6CB): the exit button held, or the driver waiting
        // for the car to slow down: the automatic handbrake and brake.
        In.driverLeaving = true;
    }
    // CWorld::Process: CVehicleRecording::SaveOrRetrieveDataForThisFrame after the animations and
    // before the entities' ProcessControl (0x5689DE).
    StepCarRecordings();
    // CAutomobile / CBike / CBmx::ProcessAI of the player's vehicle: CVehicle::DoDriveByShootings
    // before the physics (SaBootstrapDriveBy.cpp).
    StepDriverDriveBy(In);
    const sa::VehicleRecordingCar& Recorded = Session.RecordingCar;
    if (Recorded.recordingId >= 0 && !CarRecordings->PlaybackAt(Recorded.recordingId).useCarAI)
    {
        // A recorded car's own ProcessControl and collision between the restores are not ported:
        // it stands at the restored frame; CAutomobile::PreRender still turns its wheels.
        Vehicle->PhysicsWorld()->PreRender(Vehicle->Physics());
    }
    else
    {
        // A ridden bike steps whole here: its rider's animations hold the input across the
        // step (StepBikeRider), so its collision passes do not join the other vehicles'.
        // In the step the rider got on (bug 271) CTaskSimpleCarDrive has not run yet.
        if (PlayerInVehicle && PedActor && Vehicle->Model().IsBike && Session.CarTask == ESaCarTask::Driving &&
            !Session.SeatedThisStep && LoadBikeRiderAnimations()) StepBikeRider(In);
        else if (Vehicle->StepControl(In)) JointVehicles.Add({Vehicle.Get(), true});
        else Vehicle->FinishStep();
    }
    // The rest waits for the collision passes of every vehicle (StepVehiclesJointly).
    Session.bStepPending = true;
    Session.StepInput = In;
    Session.StepReplayed = Replayed ? static_cast<int32>(Replayed - Session.Replay.GetData()) : INDEX_NONE;
    Session.StepRouteMs = RouteMs;
}

void ASaBootstrapGameMode::FinishVehicleStep()
{
    if (!Vehicle || !VehicleSession || !VehicleSession->bStepPending)
    {
        return;
    }
    FSaVehicleSession& Session = *VehicleSession;
    Session.bStepPending = false;
    const sa::TimerState& Time = Timer.State();
    const sa::VehicleFrameInput& In = Session.StepInput;
    const FSaReplayFrame* Replayed = Session.Replay.IsValidIndex(Session.StepReplayed) ? &Session.Replay[Session.StepReplayed] : nullptr;
    const uint32 RouteMs = Session.StepRouteMs;
    // CAutomobile::ProcessBuoyancy's requests to the player inside and the splashes (bug 298, 299).
    StepVehicleWater(*Vehicle, PlayerInVehicle);
    if (Audio)
    {
        // CAEVehicleAudioEntity::Service runs in the vehicle's ProcessControl (one game step).
        Audio->Vehicle(Vehicle.Get(), Vehicle->Physics(), Vehicle->Handling().transmission,
            PlayerInVehicle && (Session.CarTask == ESaCarTask::Driving || Session.CarTask == ESaCarTask::WaitToSlowDown
                || !PedActor), In.pad, sa::GetHorn(Session.Pad));
    }
    // CVehicle::PreRender: the lighting of the wheels' surfaces (trains excepted), then the
    // frames of this step; DrawVisual draws between the last two.
    Vehicle->CalculateLightingFromCollision(DNBalance);
    Vehicle->SnapshotVisual();
    SetPedPositionInCarAfterStep();
    {
        // Bug 128: the bike the rider left falls over (scenario bike-abandon-falls).
        const sa::VehiclePhysicsState& Bike = Vehicle->Physics();
        if (!PlayerInVehicle && Vehicle->Model().IsBike && Bike.status == 4 && !Session.BikeFallLogged &&
            Session.BikeLeftSeconds >= 0.0 && std::fabs(Bike.matrix.up.z) < 0.5f)
        {
            Session.BikeFallLogged = true;
            UE_LOG(LogSaVehicleGame, Display, TEXT("Bike: the abandoned bike fell over %.1f s after the rider left (up.z %.2f)."),
                ElapsedMilliseconds / 1000.0 - Session.BikeLeftSeconds, Bike.matrix.up.z);
        }
    }
    if (Vehicle->Model().Heli && PlayerInVehicle)
    {
        // CHeli::ProcessFlyingCarStuff flies (CVehicle::FlyingControl, FLIGHTMODEL_HELI) once the
        // rotor passes 0.15: each 10 m of climb above that point is logged with the controls
        // CHeli::ProcessControlInputs gave (scenario heli-flight).
        const sa::VehiclePhysicsState& Heli = Vehicle->Physics();
        if (Session.HeliTakeOffZ < -1.0e8f && Heli.heli.rotorSpeed > 0.15f)
        {
            Session.HeliTakeOffZ = Heli.matrix.position.z;
            UE_LOG(LogSaVehicleGame, Display, TEXT("Heli: rotor %.3f flies at %.1f m (mouse flying %s)."),
                Heli.heli.rotorSpeed, Heli.matrix.position.z, In.enableMouseFlying && In.useMouse3rdPerson ? TEXT("on") : TEXT("off"));
        }
        const int32 Climb = Session.HeliTakeOffZ < -1.0e8f ? 0
            : static_cast<int32>((Heli.matrix.position.z - Session.HeliTakeOffZ) / 10.f);
        if (Climb > Session.HeliClimbLogged && Session.HeliClimbLogged < 20)
        {
            Session.HeliClimbLogged = Climb;
            UE_LOG(LogSaVehicleGame, Display, TEXT("Heli: %d m above take-off, climbing %.3f, controls throttle %.2f "
                "pitch %.2f roll %.2f yaw %.2f, rotor %.3f."), Climb * 10, Heli.moveSpeed.z, Heli.heli.throttle,
                Heli.heli.pitch, Heli.heli.roll, Heli.heli.lateral, Heli.heli.rotorSpeed);
        }
    }
    if (Session.BikeExitCheckSeconds >= 0.0 && ElapsedMilliseconds / 1000.0 >= Session.BikeExitCheckSeconds)
    {
        // Bug 317: CJ was pushed onto the roof of the wall the bike leaned on.
        Session.BikeExitCheckSeconds = -1.0;
        const sa::Vector3& P = PedPhysics.matrix.position;
        UE_LOG(LogSaVehicleGame, Display,
            TEXT("Bike exit check: 1 s after getting off CJ is at %.2f %.2f %.2f, %.2f m above the bike's centre at the exit."),
            P.x, P.y, P.z, P.z - Session.BikeExitBikeZ);
    }
    if (PedPhysicsWorld && PedPhysicsWorld->PedRemoved())
    {
        // CWorld::Process for the objects while the player drives: the ped is in no list.
        sa::PedPhysicsFrameInput Objects;
        Objects.timeStep = In.timeStep;
        Objects.rate = In.rate;
        Objects.timeInMilliseconds = In.timeInMilliseconds;
        PedPhysicsWorld->ProcessWorldFrame(PedPhysics, Objects, [](sa::PedPhysicsState&, sa::PedPhysicsFrameInput&) {});
        // CObject::ObjectDamage calls of this step (ObjectDamage ran in the collision code).
        HandleObjectDamage();
        PedPhysicsWorld->windowCollisions.clear();
        PedPhysicsWorld->objectEffects.clear();
        UpdateMovingObjects();
    }
    if (Session.Log && (Session.RouteActive || Session.Route.IsEmpty()) && (Session.Replay.IsEmpty() || Replayed))
    {
        const sa::VehiclePhysicsState& S = Vehicle->Physics();
        FString Line = FString::Printf(
            TEXT("%u,%u,%.6f,%d,%d,%d,%d,%.5f,%.5f,%.5f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%u,%.6f,%u\n"),
            Replayed ? Replayed->Frame : Time.frameCounter, RouteMs, In.timeStep, In.pad.steerLeftRight, In.pad.accelerate, In.pad.brake,
            In.pad.handbrake ? 1 : 0, S.matrix.position.x, S.matrix.position.y, S.matrix.position.z, S.matrix.forward.x,
            S.matrix.forward.y, S.matrix.forward.z, S.matrix.up.x, S.matrix.up.y, S.matrix.up.z, S.moveSpeed.x, S.moveSpeed.y,
            S.moveSpeed.z, static_cast<unsigned>(S.currentGear), S.steerAngle, static_cast<unsigned>(S.numContactWheels));
        if (Vehicle->Model().Plane) {
            Line.RemoveFromEnd(TEXT("\n"));
            Line+=FString::Printf(TEXT(",%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%u\n"),S.plane.lateral,
                S.plane.pitch,S.plane.roll,S.plane.throttle,S.plane.landingGear,S.plane.propSpeed,static_cast<unsigned>(S.plane.stallWarningTime));
        }
        Session.Log->Serialize(TCHAR_TO_ANSI(*Line), Line.Len());
    }
    ++Session.Frames;
}

bool ASaBootstrapGameMode::StepVehicleCamera(const FCameraTick& Tick, const sa::PadInput& CyclePad)
{
    if (!Vehicle || !PlayerInVehicle)
    {
        return false;
    }
    APlayerController* Player = GetWorld()->GetFirstPlayerController();
    APawn* Pawn = Player ? Player->GetPawn() : nullptr;
    if (!Pawn)
    {
        return false;
    }
    // CCamera::Process in MODE_CAM_ON_A_STRING (CCam::Process_FollowCar_SA), after the world.
    FSaVehicleSession& Session = *VehicleSession;
    const sa::VehiclePhysicsState& Car = Vehicle->Physics();
    sa::FollowCarVehicle Target;
    // The car as this frame draws it (DrawVisual), or the step's in a trace replay.
    Target.matrix = Tick.bInterpolated ? Vehicle->DrawnMatrix(Tick.Alpha) : Car.matrix;
    Target.moveSpeed = Car.moveSpeed;
    Target.turnSpeed = Car.turnSpeed;
    Target.boxMin = Car.collision.boxMin;
    Target.boxMax = Car.collision.boxMax;
    for (const sa::ColSphere& Sphere : Car.collision.spheres)
    {
        Target.lowestSphereZ = FMath::Min(Target.lowestSphereZ, Sphere.centre.z - Sphere.radius);
    }
    Target.modelId = static_cast<std::int16_t>(Car.modelId);
    Target.status = Car.status;
    Target.numContactWheels = Car.numContactWheels;
    Target.handlingFlags = Car.handlingFlags;
    Target.heightAboveRoad = Car.frontHeightAboveRoad;
    // CVehicle::GetVehicleAppearance and m_nVehicleType for the zoom column and the views.
    const FSaVehicleModel& Model = Vehicle->Model();
    Target.appearance = Model.Heli ? sa::vehicle_appearance::Heli : Model.Plane ? sa::vehicle_appearance::Plane
        : Model.Boat ? sa::vehicle_appearance::Boat : Model.IsBike ? sa::vehicle_appearance::Bike
        : sa::vehicle_appearance::Automobile;
    // m_nVehicleType (+0x590) is the class: helicopters, planes and monster trucks are automobiles (0)
    // and m_nVehicleSubType (+0x594) tells them apart; Process_FollowCar_SA and CameraColDetAndReact
    // read both (every subtype but 0 sizes the collision sphere by the model's box).
    Target.vehicleType = Model.IsBike ? 9 : Model.Boat ? 5 : Model.Train ? 6 : 0;
    Target.vehicleSubType = Model.Heli ? 3 : Model.Plane ? 4 : Model.Boat ? 5 : Model.Train ? 6
        : Car.kind == sa::VehicleKind::Bmx ? 10 : Model.IsBike ? 9 : Model.MonsterTruck ? 1 : Model.Quad ? 2 : 0;
    // The Hydra's nozzle (+0x86C) is not ported; the Hydra keeps the plane camera.
    Target.towedEntity = -1; // trailers are not in the camera's collision world
    Target.firstPersonDummy = Model.FrontSeat;
    Target.hasDriver = true; // the player drives
    sa::FollowCarInputs In;
    In.timeStep = Tick.TimeStep;
    In.timeInMilliseconds = Tick.TimeInMilliseconds;
    // DirectInput counts of the frame, as for the ped camera.
    In.mouseX = Tick.MouseX;
    In.mouseY = -Tick.MouseY * (MenuSettings.invertMouseY ? -1.f : 1.f);
    In.mouseAccelHorizontal = MenuSettings.mouseAccelHorizontal;
    In.useMouse3rdPerson = MenuSettings.controlMethod == 0;
    // enableMouseSteering stays off: steering by mouse is not ported, and the option would only
    // take the mouse look away from the camera. The helicopter flies by mouse (CHeli::
    // ProcessControlInputs), so its camera reads m_bEnableMouseFlying as in the exe (0x525639);
    // planes do not fly by mouse yet and keep the mouse look.
    In.enableMouseFlying = Model.Heli && MenuSettings.mouseFlying;
    In.followRateFix = bCameraFollowRateFix;
    // CCamera::CamControl gives a train MODE_BEHINDCAR (3, 0x528148): Process_FollowCar_SA as
    // for a car, and LookBehind / LookRight as for a car from 15.5 and 9 m, each with its cast.
    In.mode = Model.Train ? sa::cam_mode::BehindCar : sa::cam_mode::CamOnAString;
    In.cameraMode = In.mode;
    if (Model.Train && !bLoggedTrainCameraTransition)
    {
        // The flight into and out of the train's camera still treats it as MODE_CAM_ON_A_STRING
        // (CCamera::StartTransition's MODE_BEHINDCAR branch and its CCam::Init are not ported).
        bLoggedTrainCameraTransition = true;
        UE_LOG(LogSaVehicleGame, Display, TEXT("Camera: the train runs MODE_BEHINDCAR; its camera transition is MODE_CAM_ON_A_STRING's (not ported)."));
    }
    // CamControl 0x5282F7: the garage camera runs before the car zoom (bug 294). A train, a boat
    // and a bike on cull zone stairs take other branches there (the stairs camera is not ported).
    const int16 GarageMode = Model.Train || Model.Boat ? sa::cam_mode::CamOnAString : StepGarageCamera(Target.matrix.position);
    const bool bInGarage = CameraPlayerIsInGarage();
    // CCamera::CamControl: the camera view button and the car zoom (a train's camera does not
    // cycle); zoom 0 is the first-person
    // view (MODE_1STPERSON), every other zoom MODE_CAM_ON_A_STRING, except while the player is in
    // a garage (after 0x528AC6). Bikes and boats have no ported first-person view.
    const bool bWantFirstPerson = !Model.Train
        && CameraZoomCar(CyclePad, Target.appearance, Tick.TimeStep, Session.Camera.State()) && !bInGarage;
    // CamControl 0x52A4FE: car zoom 5 turns the cinematic camera on; cars and bikes run 0x5267C0
    // (SaBootstrapObbeCamera.cpp), the heli, plane, boat and train ones (0x526AE0, 0x526C80,
    // 0x526E20, 0x526950) are not ported. A script camera (m_bLookingAtPlayer off) keeps it off.
    int16 ObbeMode = -1;
    // The cinematic camera check after the zooms: not in a garage, nor in the frame the player
    // came out of one (CamControl jumps there on m_bPlayerIsInGarage and m_bJustCameOutOfGarage).
    const bool bObbe = Session.Camera.State().carZoom == 5 && CameraZoomConditionsNow().lookingAtPlayer
        && !bInGarage && !bCameraJustCameOutOfGarage;
    if (bObbe && !Model.Train && !Model.Heli && !Model.Plane && !Model.Boat)
    {
        ObbeMode = StepObbeCamera(Tick, Target);
    }
    else
    {
        if (bObbe && !bLoggedObbeOtherVehicle)
        {
            bLoggedObbeOtherVehicle = true;
            UE_LOG(LogSaVehicleGame, Display, TEXT("Camera: the cinematic camera of a heli, plane, boat or train is not ported; the car camera is drawn."));
        }
        sa::DontProcessObbeCinemaCamera(ObbeCamera);
    }
    if (GarageMode == sa::cam_mode::Fixed)
    {
        // MODE_FIXED outside the garage: CamControl starts a transition to it from the car
        // camera (0x52A994: no jump cut from MODE_CAM_ON_A_STRING or the first-person view).
        if (ActiveCameraMode != sa::cam_mode::Fixed || !bGarageCameraDrawn)
        {
            BeginCameraMode(sa::cam_mode::Fixed, Session.Camera.State());
            UE_LOG(LogSaVehicleGame, Display, TEXT("Camera: garage fixed mode."));
        }
        bGarageCameraDrawn = true;
        DrawGarageCameraView(Target.matrix.position, Session.Camera.State());
        TraceCameraFrame(Tick, Session.Camera.State().alpha, Session.Camera.State().beta);
        return true;
    }
    if (ObbeMode >= 0 && DrawObbeCameraView(ObbeMode, Target.matrix.position))
    {
        bGarageCameraDrawn = false;
        TraceCameraFrame(Tick, Session.Camera.State().alpha, Session.Camera.State().beta);
        return true;
    }
    const bool bFirstPerson = (bWantFirstPerson || ObbeMode == sa::obbe_cam_mode::FirstPerson) && !Model.IsBike && !Model.Boat;
    const int16 Mode = bFirstPerson ? sa::cam_mode::FirstPerson : sa::cam_mode::CamOnAString;
    if (ActiveCameraMode != Mode)
    {
        // Leaving a cinematic view is a cut as well (not compared with the executable).
        // The garage's MODE_FIXED flies back (StartTransition with m_bJustCameOutOfGarage).
        const bool bFromObbe = (ActiveCameraMode == sa::obbe_cam_mode::Fixed && !bGarageCameraDrawn)
            || ActiveCameraMode == sa::obbe_cam_mode::DwHeliChase;
        bGarageCameraDrawn = false;
        if (Mode == sa::cam_mode::FirstPerson || ActiveCameraMode == sa::cam_mode::FirstPerson || bFromObbe)
        {
            // CamControl: a switch to MODE_1STPERSON, or from it, is a jump cut (no transition).
            ActiveCameraMode = Mode;
            CamTransition.State().transitionState = false;
            Session.Camera.State().resetStatics = true;
        }
        else
        {
            // Bug 21: the executable's car camera is the ped's CCam (0x515603: no CCam::Init
            // from MODE_FOLLOWPED; from the aim camera BeginCameraMode runs it).
            if (ActiveCameraMode == sa::cam_mode::FollowPed || ActiveCameraMode == sa::cam_mode::AimWeapon)
            {
                sa::CarryOverCam(PedCamera.State(), Session.Camera.State());
            }
            // The view flies there from the ped camera's.
            BeginCameraMode(Mode, Session.Camera.State());
        }
        UE_LOG(LogSaVehicleGame, Display, TEXT("Camera: vehicle mode %d (car zoom %d)."), Mode, Session.Camera.State().carZoom);
    }
    In.transitionState = CamTransition.State().transitionState;
    const sa::Vector3 FrontBefore = Session.Camera.State().front;
    if (!Session.CameraCollision)
    {
        Session.CameraCollision = MakeUnique<sa::CameraCollision>(Collision);
        Session.CameraCollision->camera = &Session.Camera;
    }
    // CCamera::ImproveNearClip after the car camera's cast (CameraNearClip.h).
    const sa::Vector3 LastView{static_cast<float>(CameraCurrent.Source.X), static_cast<float>(CameraCurrent.Source.Y),
        static_cast<float>(CameraCurrent.Source.Z)};
    FSaVehicleNearClip NearClip(Collision, Session.CameraGround, LastView);
    Session.Camera.nearClipEnvironment = &NearClip;
    const sa::FollowCameraOutputs Raw = bFirstPerson
        ? Session.Camera.ProcessCarFirstPersonFrame(Session.Pad, Target, In, Session.CameraCollision.Get())
        : Session.Camera.ProcessCarFrame(Session.Pad, Target, In, Session.CameraCollision.Get());
    Session.Camera.nearClipEnvironment = nullptr;
    LogUnportedCameraView(Raw, Model.IsBike, Model.Boat, bWantFirstPerson);
    if (!bFirstPerson)
    {
        // The CARCAM_SET row Process_FollowCar_SA used (0 car, 2 heli, 3 plane, ...), once per change.
        static int32 LoggedCameraType = -1;
        const int32 CameraType = sa::FollowCarCameraType(Target);
        if (CameraType != LoggedCameraType)
        {
            LoggedCameraType = CameraType;
            UE_LOG(LogSaVehicleGame, Display, TEXT("Camera: follow car type %d (model %d)"), CameraType, Target.modelId);
        }
    }
    const sa::FollowCameraOutputs Out = BlendCamera(Raw, Session.Camera.State(), FrontBefore, true, Target.matrix.position);
    PushCameraPose(Out, Target.matrix.position, 1);
    // CCamera::Process sets the near plane to 0.3 (0x52B899); the looks inside the car 0.05, the
    // car camera's CameraColDetAndReact and ImproveNearClip their own (0.05 near a wall, up to
    // gCurDistForCam from 10 m away).
    CameraCurrent.NearClip = Out.nearClipSet ? Out.nearClip : 0.3f;
    CheckVehicleCameraWall(Target.matrix.position, Out.source, Session.Camera.State().cameraDirection != 3,
        &Session.Camera.State(), Raw.source);
    TraceCameraFrame(Tick, Session.Camera.State().alpha, Session.Camera.State().beta);
    return true;
}

void ASaBootstrapGameMode::CheckVehicleCameraWall(const sa::Vector3& Target, const sa::Vector3& Source, bool bLooking,
    const sa::FollowCameraState* Camera, const sa::Vector3& RawSource)
{
    // -SaCameraWallCheck (bug 12, a check, not the executable): CWorld::ProcessLineOfSight over
    // the collision world from the vehicle's position to the drawn camera, the vehicle ignored.
    // A hit means a wall stands between the vehicle and the camera: the view shows the wall
    // from behind or its far side. The counts go to the log every 300 camera frames.
    if (!bCameraWallCheck)
    {
        return;
    }
    const std::int32_t Ignored = Collision.ignoreEntity;
    Collision.ignoreEntity = Vehicle ? Vehicle->PedWorldEntity : -1;
    sa::ColPoint Point;
    std::int32_t Hit = -1;
    const bool bBlocked = Collision.ProcessLineOfSight(Target, Source, Point, Hit);
    Collision.ignoreEntity = Ignored;
    ++CameraWallFrames;
    CameraWallLookFrames += bLooking ? 1 : 0;
    // The same line from the point the camera's own cone cast starts at (Process_FollowCar_SA's
    // target, LookBehind's look-at: 0xB6F018) to the camera the step computed: a hit there means
    // the camera's cast let the camera through a wall; a hit only from the vehicle's centre means
    // the wall stands between the centre and the look-at, which the executable does not test.
    bool bLookAtBlocked = false;
    if (Camera)
    {
        sa::ColPoint LookAtPoint;
        std::int32_t LookAtHit = -1;
        Collision.ignoreEntity = Vehicle ? Vehicle->PedWorldEntity : -1;
        bLookAtBlocked = Collision.ProcessLineOfSight(Camera->carLookAt, RawSource, LookAtPoint, LookAtHit);
        Collision.ignoreEntity = Ignored;
        CameraWallLookAtBlocked += bLookAtBlocked ? 1 : 0;
    }
    if (bBlocked)
    {
        ++CameraWallBlocked;
        CameraWallLookBlocked += bLooking ? 1 : 0;
        const float Dx = Source.x - Point.point.x, Dy = Source.y - Point.point.y, Dz = Source.z - Point.point.z;
        const float Depth = FMath::Sqrt(Dx * Dx + Dy * Dy + Dz * Dz);
        if (Depth > CameraWallDeepest)
        {
            CameraWallDeepest = Depth;
            CameraWallDeepestInfo = FString::Printf(
                TEXT("entity %d at %.2f %.2f %.2f, camera %.2f %.2f %.2f, look-at %.2f %.2f %.2f (blocked %d), cast distance %.3f, radius %.2f, col vars %d, looking %d"),
                Hit, Point.point.x, Point.point.y, Point.point.z, Source.x, Source.y, Source.z,
                Camera ? Camera->carLookAt.x : 0.f, Camera ? Camera->carLookAt.y : 0.f, Camera ? Camera->carLookAt.z : 0.f,
                bLookAtBlocked, Camera ? Camera->curDistForCam : 0.f, Camera ? Camera->lastCollisionRadius : 0.f,
                Camera ? Camera->colVarsIndex : -1, bLooking);
        }
    }
    if (CameraWallFrames % 300 == 0)
    {
        UE_LOG(LogSaVehicleGame, Display,
            TEXT("Camera wall check: %d frames, %d behind a wall (%d of %d looking behind or aside), deepest %.2f m past it; %d from the camera's look-at."),
            CameraWallFrames, CameraWallBlocked, CameraWallLookBlocked, CameraWallLookFrames, CameraWallDeepest,
            CameraWallLookAtBlocked);
        if (!CameraWallDeepestInfo.IsEmpty())
        {
            UE_LOG(LogSaVehicleGame, Display, TEXT("Camera wall check: deepest frame %s."), *CameraWallDeepestInfo);
        }
    }
}

namespace {

// The heading of a matrix (CPlaceable::GetHeading): atan2(-forward.x, forward.y).
float HeadingOf(const sa::Matrix& M)
{
    return std::atan2(-M.forward.x, M.forward.y);
}

// The anim with this id on the clump has played to its end (a non-looped car anim holds its
// last frame).
bool AnimDone(sa::AnimBlendClump& Clump, std::int32_t AnimId)
{
    const sa::AnimBlendAssociation* Anim = sa::RpAnimBlendClumpGetAssociation(Clump, AnimId);
    return !Anim || !Anim->hierarchy || Anim->currentTime >= Anim->hierarchy->totalTime;
}

float AnimTime(sa::AnimBlendClump& Clump, std::int32_t AnimId)
{
    const sa::AnimBlendAssociation* Anim = sa::RpAnimBlendClumpGetAssociation(Clump, AnimId);
    return Anim ? Anim->currentTime : 0.f;
}

// What CVehicle::CanPedStepOutCar and CanPedJumpOutCar read of the player's vehicle.
sa::JumpOutVehicle JumpOutVehicleOf(const sa::VehiclePhysicsState& Car)
{
    sa::JumpOutVehicle V;
    V.stepOut.upZ = Car.matrix.up.z;
    V.stepOut.moveSpeed = Car.moveSpeed;
    V.stepOut.turnSpeed = Car.turnSpeed;
    V.stepOut.boat = Car.kind == sa::VehicleKind::Boat;
    // m_nVehicleType (+0x590): a BMX is a CBike (9); its m_nVehicleSubType (+0x594) is 10.
    const bool bBike = Car.kind == sa::VehicleKind::Bike || Car.kind == sa::VehicleKind::Bmx;
    V.vehicleType = bBike ? 9 : Car.kind == sa::VehicleKind::Boat ? 5 : 0;
    V.vehicleSubType = Car.kind == sa::VehicleKind::Heli ? 3 : Car.kind == sa::VehicleKind::Plane ? 4
        : Car.kind == sa::VehicleKind::Boat ? 5 : Car.kind == sa::VehicleKind::Bmx ? 10 : bBike ? 9 : 0;
    V.lastCollisionTime = Car.lastCollisionTime;
    return V;
}

// CCarEnterExit::RemoveCarSitAnim (0x64F680): the secondary task anims (flag 0x1000) blend out at
// once and auto-remove; the ped's idle comes in at once.
// The rider leaves a bike: CTaskSimpleCarSetPedOut (0x647EF9) puts a bike that is nearly still
// (|x| and |y| speed under 0.1) on its side stand, and CVehicle::RemoveDriver (0x6D1950) makes it
// STATUS_ABANDONED with no driver, so CBike::ProcessAI no longer balances it (bug 128). The host
// keeps cars at STATUS_PLAYER (vehicle-ingame.ru.md); bikes alone take the exe's status here.
void LeaveBike(sa::VehiclePhysicsState& Bike)
{
    if (Bike.kind != sa::VehicleKind::Bike && Bike.kind != sa::VehicleKind::Bmx)
    {
        return;
    }
    if (static_cast<double>(std::fabs(Bike.moveSpeed.x)) < 0.1 && static_cast<double>(std::fabs(Bike.moveSpeed.y)) < 0.1)
    {
        Bike.bike.flags = static_cast<std::uint8_t>(Bike.bike.flags | 0x10);
    }
    Bike.status = 4;
    Bike.bike.hasRider = false;
}

void LogLeftBike(FSaVehicleSession& Session, const sa::VehiclePhysicsState& Bike)
{
    Session.BikeFallLogged = false;
    UE_LOG(LogSaVehicleGame, Display, TEXT("Bike left: STATUS_ABANDONED with no rider, side stand %d, speed %.3f."),
        (Bike.bike.flags & 0x10) != 0 ? 1 : 0,
        FMath::Sqrt(Bike.moveSpeed.x * Bike.moveSpeed.x + Bike.moveSpeed.y * Bike.moveSpeed.y));
}

// CTaskSimpleCarSetPedInAsDriver (0x64B950): the player drives the bike again.
void MountBike(sa::VehiclePhysicsState& Bike)
{
    if (Bike.kind != sa::VehicleKind::Bike && Bike.kind != sa::VehicleKind::Bmx)
    {
        return;
    }
    Bike.status = 0;
    Bike.bike.hasRider = true;
}

// CTaskSimpleCarShuffle::StartAnim (0x64B3E0) plays anim 0x174 (CAR_shuffle_RHS of the second
// set), not 0x173.
constexpr std::int32_t kCarShuffleAnim = 0x174;

// CCarEnterExit::RemoveGetInAnims (0x64F6E0), which CTaskSimpleCarSetPedInAsDriver::ProcessPed
// (0x64B950) calls before AddInCarAnim: every partial anim (the get-in, close-door and shuffle
// anims) goes at once (auto remove, blend delta -1000). Bug 271: left to fade at -4, CAR_shuffle's
// root kept carrying CJ from the passenger seat across for a quarter of a second after he was
// put in the driver's seat, 0.8 m out through the driver's door and back.
void RemoveGetInAnims(sa::AnimBlendClump& Clump)
{
    for (sa::AnimBlendAssociation& Association : Clump.associations)
    {
        if (Association.flags & sa::kAnimPartial)
        {
            Association.flags |= sa::kAnimBlendAutoRemove;
            Association.blendDelta = -1000.f;
        }
    }
}

void RemoveCarSitAnim(sa::AnimManager& Anims, sa::AnimBlendClump& Clump, std::int32_t AnimGroup)
{
    for (sa::AnimBlendAssociation& Association : Clump.associations)
    {
        if (Association.flags & 0x1000)
        {
            Association.flags |= sa::kAnimBlendAutoRemove;
            Association.blendDelta = -1000.f;
        }
    }
    Anims.BlendAnimation(Clump, AnimGroup, sa::move_anim::Idle, 1000.f);
}

}

// CEventKnockOffBike::SetPedOutCar (0x4AFF60): CTaskSimpleCarSetPedOut::ProcessPed for the
// driver's door with m_bKnockedOffBike and the engine left on (the bike is left as LeaveBike
// leaves it, 0x647EF9 / 0x6D1950), then CCarEnterExit::RemoveCarSitAnim (0x64F680). The ped keeps
// the place SetPedSafePosition gave it.
void ASaBootstrapGameMode::SetPlayerKnockedOffBike()
{
    FSaVehicleSession& Session = *VehicleSession;
    sa::VehiclePhysicsState& Car = Vehicle->Physics();
    RemoveCarSitAnim(PedAnims, PedClump, PedAnimGroup);
    PlayerInVehicle = false;
    PedWeaponsLeaveVehicle(TEXT("CTaskSimpleCarSetPedOut")); // 0x647FA2, knocked off the bike
    LeaveBike(Car);
    LogLeftBike(Session, Car);
    Session.BikeLeftSeconds = ElapsedMilliseconds / 1000.0;
    Session.CarTask = ESaCarTask::None;
    PedPhysics.entityFlags |= sa::PedEntityFlag::kUsesCollision;
    PedPhysics.pedState = 1;
    PedPhysics.turnSpeed = {};
    // m_pVehicle stays the bike; with bKnockedOffBike its collision with the ped is off
    // (CVehicle::SpecialEntityPreCollisionStuff, 0x6D666E), as after a jump out.
    PedPhysics.vehicle = Vehicle->PedWorldEntity;
    PedPhysics.entityIgnoredCollision = Vehicle->PedWorldEntity;
    if (PedPhysicsWorld)
    {
        PedPhysicsWorld->ReturnPed(PedPhysics);
    }
}

namespace {

// The world tests of CPed::PositionPedOutOfCollision for the player by the player's vehicle; the
// caller sets CWorld::pIgnoreEntity (CollisionWorld::ignoreEntity) to the vehicle.
struct FOutOfCollisionWorld final : sa::OutOfCollisionWorld
{
    FOutOfCollisionWorld(sa::PedPhysicsWorld& InPeds, sa::CollisionWorld& InCollision, const sa::CarDoorVehicle& InDoors,
        const sa::PathFind* InPaths, int32 InVehicle)
        : Peds(InPeds), Collision(InCollision), Doors(InDoors), Paths(InPaths), VehicleEntity(InVehicle) {}
    sa::PedPhysicsWorld& Peds;
    sa::CollisionWorld& Collision;
    const sa::CarDoorVehicle& Doors;
    const sa::PathFind* Paths;
    int32 VehicleEntity;
    int32 Tests{};
    bool bNoPaths{};

    bool CheckCollision(sa::PedPhysicsState& Ped) override
    {
        ++Tests;
        return sa::CheckPedCollision(Peds, Ped);
    }
    bool LineOfSightClear(const sa::Vector3& From, const sa::Vector3& To) override
    {
        sa::CollisionWorld::Query Query;
        Query.buildings = true;
        Query.objects = true;
        return Collision.GetIsLineOfSightClear(From, To, Query);
    }
    sa::Vector3 PositionToOpenCarDoor(std::int32_t Door) override { return sa::GetPositionToOpenCarDoor(Doors, Door); }
    std::int32_t TestSphereAgainstWorld(const sa::Vector3& Centre, float Radius) override
    {
        sa::CollisionWorld::Query Query;
        Query.buildings = true;
        Query.vehicles = true;
        return Collision.TestSphereAgainstWorld(Centre, Radius, VehicleEntity, Query);
    }
    bool ClosestPathNode(const sa::Vector3& Point, bool bPedNodes, sa::Vector3& Node) override
    {
        if (!Paths)
        {
            bNoPaths = true;
            return false;
        }
        sa::PathClosestOptions Options;
        Options.type = bPedNodes ? sa::PathType::Pedestrian : sa::PathType::Vehicle;
        Options.maxDistance = 999999.875f; // 0x497423FE
        Options.avoidSwitchedOff = false;
        const sa::PathNodeAddress Address = Paths->FindNodeClosestToCoors(Point, Options);
        const sa::PathNode* Found = Address.IsValid() ? Paths->GetPathNode(Address) : nullptr;
        if (!Found)
        {
            return false;
        }
        Node = Found->Position();
        return true;
    }
    void FindZCoorForPed(sa::Vector3& Point) override
    {
        // 0x5E10DC: CWorld::pIgnoreEntity is cleared before the path node fallback.
        const std::int32_t Ignored = Collision.ignoreEntity;
        Collision.ignoreEntity = -1;
        sa::FindZCoorForPed(Collision, Point);
        Collision.ignoreEntity = Ignored;
    }
};

}

bool ASaBootstrapGameMode::PositionPlayerOutOfVehicleCollision(int32 Door, const TCHAR* Source,
    sa::PedPhysicsState* KnockedOff, bool bFindClosestNode)
{
    if (!Vehicle || !VehicleSession || !PedPhysicsWorld)
    {
        return false;
    }
    SyncPedVehicles();
    sa::VehiclePhysicsState& Car = Vehicle->Physics();
    const sa::CarDoorVehicle Doors = CarDoorVehicleOf(*Vehicle, *VehicleSession);
    sa::OutOfCollisionVehicle V;
    V.matrix = Car.matrix;
    V.boxMin = Car.collision.boxMin; // CEntity::GetColModel: the vehicle model's collision
    V.boxMax = Car.collision.boxMax;
    V.vehicleType = Doors.vehicleType;
    V.onItsSide = sa::VehicleIsOnItsSide(Car.matrix);
    V.moveSpeed = Car.moveSpeed;
    V.turnSpeed = Car.turnSpeed;
    if (V.vehicleType == 5)
    {
        if (!bOutOfCollisionBoatWarned)
        {
            bOutOfCollisionBoatWarned = true;
            UE_LOG(LogSaVehicleGame, Display,
                TEXT("Car exit: CTaskSimpleCarSetPedOut::PositionPedOutOfCollision's boat branch (0x647A25, the ped stands on the boat) is not ported."));
        }
        if (!KnockedOff)
        {
            return false;
        }
    }
    const int32 CarId = Vehicle->PedWorldEntity;
    FOutOfCollisionWorld World(*PedPhysicsWorld, Collision, Doors, Streamed ? &Streamed->Paths : nullptr, CarId);
    sa::PedPhysicsState& Ped = KnockedOff ? *KnockedOff : PedPhysics;
    const sa::Vector3 Before = Ped.matrix.position;
    const std::int32_t Ignored = Collision.ignoreEntity;
    Collision.ignoreEntity = CarId; // CWorld::pIgnoreEntity (0x647BD2, 0x4B4C50)
    // CPed::ProcessControl clears bDonePositionOutOfCollision every step (0x5E8FDF); the port's
    // ped has no such pass, so it is cleared here, before the step's only call.
    Ped.pedFlags[2] &= ~sa::kPedDonePositionOutOfCollision;
    bool bPlaced = true;
    if (KnockedOff)
    {
        bPlaced = sa::PositionPedOutOfCollision(Ped, V, Door, bFindClosestNode, World);
    }
    else
    {
        // CTaskSimpleCarSetPedOut::ProcessPed (0x647D10): bInVehicle is already false.
        Ped.pedFlags[0] &= ~sa::PedFlag::kInVehicle;
        sa::CarSetPedOutPositionPedOutOfCollision(Ped, V, Door, World);
        PedHeading = Ped.currentRotation;
        PedPlayer.State().currentRotation = Ped.currentRotation;
        PedPlayer.State().aimingRotation = Ped.aimingRotation;
    }
    Collision.ignoreEntity = Ignored;
    Car.moveSpeed = V.moveSpeed;
    Car.turnSpeed = V.turnSpeed;
    const sa::Vector3& After = Ped.matrix.position;
    UE_LOG(LogSaVehicleGame, Display,
        TEXT("Car exit (%s): out of collision by door %d, %.2f %.2f %.2f -> %.2f %.2f %.2f (%d tests%s), vehicle at %.2f %.2f %.2f."),
        Source, Door, Before.x, Before.y, Before.z, After.x, After.y, After.z, World.Tests,
        World.bNoPaths ? TEXT(", no streamed paths for the node fallback") : TEXT(""),
        Car.matrix.position.x, Car.matrix.position.y, Car.matrix.position.z);
    return bPlaced;
}

// 0x63C670 with priority 2 (ABORT_PRIORITY_IMMEDIATE): when bInVehicle (+0x46C bit 0x100) and
// m_pVehicle, CCarEnterExit::ComputeTargetDoorToExit picks the door, a CTaskSimpleCarSetPedOut of
// that door (0x6478B0) runs its ProcessPed (0x647D10) at once. The ped stands at the door's
// CCarEnterExit::GetPositionToOpenCarDoor on the ground, then PositionPedOutOfCollision (bug 317).
bool ASaBootstrapGameMode::ScriptSetPlayerOutOfVehicle()
{
    if (!PlayerInVehicle || !Vehicle || !VehicleSession)
    {
        return false;
    }
    FSaVehicleSession& Session = *VehicleSession;
    sa::VehiclePhysicsState& Car = Vehicle->Physics();
    sa::CarDoorVehicle DoorVehicle = CarDoorVehicleOf(*Vehicle, Session);
    DoorVehicle.driver.present = true; // the player is its driver
    const std::int32_t Door = sa::ComputeTargetDoorToExit(DoorVehicle, -1);
    sa::Vector3 At = sa::GetPositionToOpenCarDoor(DoorVehicle, Door);
    bool Found = false;
    const float Ground = Collision.FindGroundZFor3DCoord({At.x, At.y, At.z + 2.f}, &Found);
    if (Found)
    {
        At.z = Ground + 1.f; // the ped's centre, 1 m over its feet
    }
    RemoveCarSitAnim(PedAnims, PedClump, PedAnimGroup);
    PlayerInVehicle = false;
    PedWeaponsLeaveVehicle(TEXT("CTaskSimpleCarSetPedOut")); // 0x647FA2
    LeaveBike(Car);
    if (Car.kind == sa::VehicleKind::Bike || Car.kind == sa::VehicleKind::Bmx)
    {
        LogLeftBike(Session, Car);
        Session.BikeLeftSeconds = ElapsedMilliseconds / 1000.0;
    }
    Session.CarTask = ESaCarTask::None;
    PedPhysics.matrix.position = At;
    PositionPlayerOutOfVehicleCollision(Door, TEXT("script")); // 0x647D65
    At = PedPhysics.matrix.position;
    PedPhysics.entityFlags |= sa::PedEntityFlag::kUsesCollision;
    PedPhysics.pedState = 1;
    PedPhysics.moveSpeed = {};
    PedPhysics.turnSpeed = {};
    if (PedPhysicsWorld)
    {
        PedPhysicsWorld->ReturnPed(PedPhysics);
    }
    PedPosePrevious.bValid = false;
    PedPoseCurrent.bValid = false;
    UE_LOG(LogSaVehicleGame, Display, TEXT("Scripts: CLEAR_CHAR_TASKS_IMMEDIATELY sets the player out of %s at door %d, %.2f %.2f %.2f."),
        *Vehicle->Model().Name, Door, At.x, At.y, At.z);
    return true;
}

bool ASaBootstrapGameMode::PedGoToCarDoor(const sa::PlayerControlInputs& In, sa::PlayerControlOutputs& Out)
{
    if (!VehicleSession || !Vehicle || VehicleSession->CarTask != ESaCarTask::GoToDoor || VehicleSession->GoToDoorFinished)
    {
        return false;
    }
    // CTaskSimpleGoToPoint::ProcessPed (0x66D710) for the player, in place of
    // CTaskSimplePlayerOnFoot: CTaskComplexEnterCar is the primary task while CJ goes to the door.
    // The move state is the enter task's (run, 0x63A220), sprint with the sprint button.
    FSaVehicleSession& Session = *VehicleSession;
    sa::GoToPointPed Ped;
    Ped.position = PedPhysics.matrix.position;
    Ped.moveSpeedX = PedPhysics.moveSpeed.x;
    Ped.moveSpeedY = PedPhysics.moveSpeed.y;
    sa::AnimManagerMoveAnims MoveAnims(PedAnims, PedClump, PedPlayer, In.statsHeadingChangeRate);
    if (sa::ProcessPlayerGoToPoint(PedPlayer, Session.GoToDoor, Ped, PedPad, In, MoveAnims, Out))
    {
        Session.GoToDoorFinished = true;
    }
    if (bCarDoorWalkLog)
    {
        UE_LOG(LogSaVehicleGame, Display,
            TEXT("Car door walk: step %u ped %.3f, %.3f, %.3f heading %.3f aim %.3f move %d ratio %.3f door %.3f, %.3f, %.3f%s"),
            Timer.State().frameCounter, Ped.position.x, Ped.position.y, Ped.position.z, PedPlayer.State().currentRotation,
            PedPlayer.State().aimingRotation, static_cast<int32>(PedPlayer.State().moveState), PedPlayer.State().moveBlendRatio,
            Session.GoToDoor.target.x, Session.GoToDoor.target.y, Session.GoToDoor.target.z,
            Session.GoToDoorFinished ? ((Session.GoToDoor.flags & 4) ? TEXT(" reached") : TEXT(" stopped")) : TEXT(""));
    }
    return true;
}

bool ASaBootstrapGameMode::PedCarRollOut(const sa::PlayerControlInputs& In, sa::PlayerControlOutputs& Out)
{
    if (VehicleSession && VehicleSession->CarTask == ESaCarTask::WaitPedOutCar)
    {
        // CTaskSimpleWaitUntilPedIsOutCar is CTaskComplexEnterCar's subtask on foot: the player's
        // controls do nothing until the pulled-out ped is out (SaBootstrapCarJack.cpp).
        return StepWaitPedOutCar();
    }
    if (!VehicleSession || (VehicleSession->CarTask != ESaCarTask::RollOut && VehicleSession->CarTask != ESaCarTask::GetUp))
    {
        return false;
    }
    // CTaskSimpleCarJumpOut, then CTaskComplexGetUpAndStandStill, are the primary task: the player's
    // controls do nothing; the ped's physics carries the car's speed (CPed::ProcessControl).
    FSaVehicleSession& Session = *VehicleSession;
    PedPlayer.State().moveState = sa::PedMoveState::Still;
    if (Session.CarTask == ESaCarTask::RollOut)
    {
        // CTaskSimpleCarJumpOut::ProcessPed (0x64DD60) out of the car: the decaying speed goes into
        // this step's anim shift (m_vecAnimMovingShiftLocal.y) until the anim ends.
        const std::int32_t Roll = sa::JumpOutAnim(Session.Door);
        const sa::AnimBlendAssociation* Anim = sa::RpAnimBlendClumpGetAssociation(PedClump, Roll);
        const sa::JumpOutVehicle Types = Vehicle ? JumpOutVehicleOf(Vehicle->Physics()) : sa::JumpOutVehicle{};
        if (Anim && !AnimDone(PedClump, Roll))
        {
            if (sa::JumpOutSpeedDecays(true, Anim->currentTime, Types.vehicleType, Types.vehicleSubType))
            {
                sa::JumpOutRollStep(Session.JumpOutSpeed, PedClump.movement.y, In.timeStep);
            }
            return true;
        }
        if (Types.vehicleType == 9 || Types.vehicleSubType == 2)
        {
            // CTaskComplexLeaveCar::CreateNextSubTask after CTaskSimpleCarJumpOut (0x641DB0): from a
            // bike or a quad the leave task ends here, with no CTaskComplexGetUpAndStandStill.
            PedPhysics.pedState = 1;
            PedPhysics.entityIgnoredCollision = -1;
            Session.CarTask = ESaCarTask::None;
            Session.CarTaskSeconds = 0.f;
            UE_LOG(LogSaVehicleGame, Display, TEXT("Car exit: rolled off the bike to %.2f, %.2f, %.2f; on foot."),
                PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z);
            return false;
        }
        // CTaskComplexLeaveCar::CreateNextSubTask (0x641DCC): not in the air, not drowning:
        // CTaskComplexGetUpAndStandStill. CTaskSimpleGetUp::StartAnim (0x67C770): GETUP_front when
        // an anim with the front flag (0x800) is on the clump, else GETUP, at once. Its
        // IsPositionClearOfCars / stuck-under-car part is not ported here.
        bool bFront = false;
        for (const sa::AnimBlendAssociation& Association : PedClump.associations)
        {
            bFront = bFront || (Association.flags & 0x800) != 0;
        }
        PedAnims.BlendAnimation(PedClump, 0, bFront ? 115 : 112, 1000.f);
        PedPhysics.pedState = 1;
        PedPhysics.entityIgnoredCollision = -1;
        Session.CarTask = ESaCarTask::GetUp;
        Session.CarTaskSeconds = 0.f;
        UE_LOG(LogSaVehicleGame, Display, TEXT("Car exit: rolled to %.2f, %.2f, %.2f; getting up (%s)."),
            PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z,
            bFront ? TEXT("GETUP_front") : TEXT("GETUP"));
        return true;
    }
    if (!AnimDone(PedClump, 112) || !AnimDone(PedClump, 115))
    {
        return true;
    }
    // CTaskSimpleGetUp is done; CTaskSimpleStandStill hands back to CTaskSimplePlayerOnFoot.
    Session.CarTask = ESaCarTask::None;
    Session.TryingToExit = false;
    UE_LOG(LogSaVehicleGame, Display, TEXT("Car exit: up at %.2f, %.2f, %.2f."),
        PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z);
    return true;
}

void ASaBootstrapGameMode::LightVehicle(ASaVehicle& Car, const sa::FrameLights& Frame)
{
    // CRenderer::SetupLightingForEntity: a scorched vehicle returns before the point lights;
    // the others get CPointLights::GenerateLightsAffectingObject's multiplier and extra
    // directional lights (SaBootstrapPointLights.cpp). The brake light added for this car
    // (affected entity: its unique id) skips the direction test.
    const sa::VehiclePhysicsState& State = Car.Physics();
    const bool bScorched = (State.physicalFlags & 0x20000000u) != 0;
    sa::EntityLights Extra;
    float Dynamic = 0.0f; // CPhysical::m_fDynamicLighting: GetLightingTotal's readers are not ported
    const float PointLights = bScorched ? 1.0f
        : PointLightsAffecting(State.matrix.position, static_cast<std::int32_t>(Car.GetUniqueID()), &Dynamic, Extra);
    sa::EntityLights Lit = sa::SetupLightingForEntity(sa::EntityLightingInputs(TimeCycle), Frame,
        State.contactSurfaceBrightness, PointLights, bScorched);
    Lit.extra = Extra.extra;
    Lit.extraAtD3dIndex1 = Extra.extraAtD3dIndex1;
    Car.SetLights(Lit);
    if (!bPointLightsConsumed)
    {
        PointLitVehicles.AddUnique(&Car); // lit again when the step's list is complete
    }
    // -SaVehicleLightLog: once a second the test car's lighting inputs, as FrameCapture's car scene
    // logs them for the original (docs/notes/lights.ru.md).
    const bool bLog = SaRunParam(TEXT("SaVehicleLightLog"));
    static TSaPerRun<double> LastLog;
    if (bLog && &Car == Vehicle.Get() && FPlatformTime::Seconds() - LastLog > 1.0)
    {
        LastLog = FPlatformTime::Seconds();
        const sa::EntityLightingTimeCycle In = sa::EntityLightingInputs(TimeCycle);
        UE_LOG(LogSaVehicleGame, Display, TEXT("Vehicle light: contact %.4f fromCol %.4f ambient %.4f %.4f %.4f "
            "directional %.4f envMult %.4f; ambient base %.4f %.4f %.4f added %.4f %.4f %.4f; colours %d %d; dirt %.3f; extra lights %d"),
            State.contactSurfaceBrightness, sa::GetLightingFromCol(In, State.contactSurfaceBrightness, true), Lit.ambientRed,
            Lit.ambientGreen, Lit.ambientBlue, Lit.directionalRed, Lit.fxEnvMapLightMult, Frame.ambientObjRed, Frame.ambientObjGreen,
            Frame.ambientObjBlue, In.brightnessAddedToAmbient.x, In.brightnessAddedToAmbient.y, In.brightnessAddedToAmbient.z,
            Car.PaintIndex(0), Car.PaintIndex(1), Car.Dirt(), Lit.extra.count);
    }
}

bool ASaBootstrapGameMode::UpdatePedCarTask()
{
    // CPlayerInfo::Process (0x5702B6): the enter and exit button is CPad::ExitVehicleJustDown,
    // ignored while the target button is held (in a car that is the handbrake, right shoulder 1).
    SpawnCarJackTestCar();
    sa::PadInput EnterPad;
    EnterPad.newState = StepPadState;
    EnterPad.disablePlayerControls = PedPad.disablePlayerControls;
    const bool EnterHeld = EnterPad.GetExitVehicle();
    bool EnterJustDown = (EnterHeld && !bEnterButtonHeld && !EnterPad.GetTarget()) || ScriptPilotEnterPress;
    ScriptPilotEnterPress = false;
    bEnterButtonHeld = EnterHeld;
    CarEnterPad.Update(StepPadState);
    CarEnterPad.disablePlayerControls = PedPad.disablePlayerControls;
    ASaVehicle* Chosen = EnterJustDown ? ChoosePlayerVehicle() : nullptr;
    if (ASaVehicle* Scripted = ScriptPlayerEnterCar.Get();
        Scripted && !PlayerInVehicle && PedActor && (!VehicleSession || VehicleSession->CarTask == ESaCarTask::None))
    {
        // TASK_ENTER_CAR_AS_DRIVER (SaScriptPeds.cpp): the script's car instead of the closest.
        ScriptPlayerEnterCar.Reset();
        Chosen = Scripted;
        EnterJustDown = true;
    }
    if (Chosen && Chosen != Vehicle.Get() && PedPhysicsWorld)
    {
        // The chosen car becomes the player's vehicle: from then on it is stepped and entered
        // like the -SaVehicle one; the one before stays parked among the cars the player may take.
        if (Vehicle && !ScriptCars.Contains(Vehicle.Get()))
        {
            ScriptCars.Add(Vehicle.Get());
        }
        // The car left behind is a random vehicle unless a script still owns it (bug 270):
        // CCarCtrl removes it out of range once it is no longer of interest.
        if (Vehicle && !(ScriptWorld && ScriptWorld->IsMissionCar(Vehicle.Get())))
        {
            RandomParkedCars.FindOrAdd(Vehicle.Get());
        }
        const bool bTraffic = IsTrafficCar(Chosen);
        Vehicle = Chosen;
        VehicleSession = MakeUnique<FSaVehicleSession>();
        if (bTraffic)
        {
            TakeTrafficCar(Chosen, *VehicleSession);
        }
        VehicleSession->RecordingCar.physics = &Vehicle->Physics();
        Vehicle->PhysicsWorld()->objects = PedPhysicsWorld.Get();
        UE_LOG(LogSaVehicleGame, Display, TEXT("%s is the player's vehicle."), *Vehicle->Model().Name);
        // -SaVehicleLog= follows a vehicle taken this way too (checks of where it stands).
        FString LogFile;
        if (FParse::Value(SaCommandLine(), TEXT("SaVehicleLog="), LogFile))
        {
            VehicleSession->Log.Reset(SaUserFiles::MayWrite(LogFile, TEXT("-SaVehicleLog"))
                    ? IFileManager::Get().CreateFileWriter(*LogFile)
                    : nullptr);
            if (VehicleSession->Log)
            {
                const FString Header = TEXT("frame,route_ms,step,steer,accel,brake,handbrake,x,y,z,fx,fy,fz,ux,uy,uz,vx,vy,vz,gear,steer_angle,wheels\n");
                VehicleSession->Log->Serialize(TCHAR_TO_ANSI(*Header), Header.Len());
            }
        }
    }
    if (!VehicleSession || !Vehicle)
    {
        return false;
    }
    FSaVehicleSession& Session = *VehicleSession;
    Session.SeatedThisStep = false;
    const bool EnterPressed = EnterJustDown || Session.EnterRequested;
    Session.EnterRequested = false;
    sa::VehiclePhysicsState& Car = Vehicle->Physics();
    const FSaVehicleModel& Model = Vehicle->Model();
    // CVehicleAnimGroupData::m_vehicleAnimGroups[pHandling->AnimGroup] (SaBootstrapCarJack.cpp).
    const std::span<sa::VehicleAnimationGroup> AnimGroups = VehicleAnimGroupData(*Vehicle);
    const int32 AnimGroupIndex = VehicleAnimGroupIndex(*Vehicle);
    const sa::VehicleAnimationGroup& Group = AnimGroups[static_cast<std::size_t>(AnimGroupIndex)];
    // CVehicleAnimGroup::GetGroup: the anim group's first assoc group (stdcaramims).
    const std::int32_t CarGroup = Model.IsBike ? sa::BikeDoorAnimationGroup(Group, true) : Group.firstGroup;
    if (Model.IsBike && !LoadBikeRiderAnimations()) return false;
    if (!Model.IsBike)
    {
        // The anim group's block (a group outside "ped", e.g. the monster truck's).
        LoadVehicleEntryAnimations(CarGroup);
    }
    if (Vehicle->DoorOffset.x == 0.f && Vehicle->DoorOffset.y == 0.f && Vehicle->DoorOffset.z == 0.f)
    {
        // CVehicleAnimGroup::GetDoorOffset (0x6E3D10): the last root translation of CAR_getin_LHS.
        if (const sa::AnimStaticAssociation* GetIn = PedAnims.GetAnimAssociation(CarGroup, sa::car_anim::GetInLhs))
        {
            const auto& Sequences = GetIn->hierarchy->sequences;
            if (!Sequences.empty() && Sequences[0].hasTranslation && !Sequences[0].frames.empty())
            {
                Vehicle->DoorOffset = Sequences[0].frames.back().translation;
                UE_LOG(LogSaVehicleGame, Display, TEXT("Door offset %.3f, %.3f, %.3f (group %d %hs)."),
                    Vehicle->DoorOffset.x, Vehicle->DoorOffset.y, Vehicle->DoorOffset.z, CarGroup,
                    PedAnims.GetAnimGroupName(CarGroup));
            }
        }
    }
    // CCarEnterExit::GetPositionToOpenCarDoor of the chosen door (8 or 10; for a bike through
    // CBike::GetCorrectedWorldDoorPosition, either side: bug 214).
    sa::Vector3 Door = sa::GetPositionToOpenCarDoor(CarDoorVehicleOf(*Vehicle, Session), Session.Door);
    const bool bRightDoor = Session.Door == sa::car_door::RightFront;
    const int32 Side = bRightDoor ? 1 : 0; // the RHS anim follows each LHS one
    const float CarHeading = HeadingOf(Car.matrix);
    // The StartAnim blend deltas: CTaskSimpleCarAlign (0x64AC00), CTaskSimpleCarOpenDoorFromOutside
    // (0x64AD90) and CTaskSimpleCarGetIn (0x64B2D0) blend in at 4; CTaskSimpleCarSlowDragPedOut
    // (0x64C010), CTaskSimpleCarCloseDoorFromInside (0x64AFB0), CTaskSimpleCarShuffle (0x64B3E0)
    // and CTaskSimpleCarGetOut (0x64BDE0) replace the pose at once (1000); CAR_rollout at 8 (bug 107).
    const auto EnterExitBlendDelta = [](ESaCarTask Next)
    {
        switch (Next)
        {
        case ESaCarTask::PullOut:
        case ESaCarTask::CloseDoor:
        case ESaCarTask::Shuffle:
        case ESaCarTask::GetOut:
            return 1000.f;
        case ESaCarTask::JumpOut:
            return sa::car_jump_out::BlendDelta;
        default:
            return 4.f;
        }
    };
    const auto Begin = [&](ESaCarTask Next, std::int32_t AnimId)
    {
        Session.CarTask = Next;
        Session.CarTaskSeconds = 0.f;
        if (AnimId >= 0)
        {
            // CCarEnterExit::AddInCarAnim (0x64F720): CAR_sit (or BIKE_RIDE) comes in at once, 1000.
            if (Next == ESaCarTask::Driving) StartVehicleSitting(1000.f);
            else
            {
                if (Next == ESaCarTask::GetOut)
                {
                    // CTaskSimpleCarGetOut::StartAnim (0x64BDE0): CCarEnterExit::RemoveCarSitAnim
                    // takes CAR_sit (or the rider's clips) out at once, then CAR_getout comes in at
                    // once (blend 1000). Bug 95: blended in at 4, the sitting pose stayed for a
                    // quarter of a second on the ped already put at the door.
                    RemoveCarSitAnim(PedAnims, PedClump, PedAnimGroup);
                }
                // CVehicleAnimGroup::GetGroup: the first or second group by the anim's flag.
                // CTaskSimpleCarJumpOut::StartAnim (0x64BF00) blends CAR_rollout in at 8.
                PedAnims.BlendAnimation(PedClump,
                Model.IsBike && Next != ESaCarTask::JumpOut ? sa::BikeDoorAnimationGroup(Group, Next != ESaCarTask::GetOut)
                : Next == ESaCarTask::GetOut && Session.bGetOutUpsideDown ? 0
                             : sa::VehicleDataGroupForAnim(AnimGroups, AnimGroupIndex, AnimId),
                AnimId, EnterExitBlendDelta(Next));
            }
        }
        UE_LOG(LogSaVehicleGame, Display, TEXT("Car task %d at %.2f, %.2f, %.2f."), static_cast<int>(Next),
            PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z);
    };
    // CTaskComplexEnterCar::CreateNextSubTask at a bike's door (0x6400C8..0x640119): an abandoned
    // bike on its side (|right.z| >= 0.5 or up.z <= 0) is picked up first (TASK_SIMPLE_BIKE_PICK_UP;
    // CTaskSimplePickUpBike::StartAnim 0x64AE90: CAR_alignHI on the side the bike leans to, else
    // CAR_align, in CVehicleAnimGroup::GetGroup's group, CAnimManager::BlendAnimation's delta 8);
    // an upright one is marked bGettingPickedUp (m_nBikeFlags 0x08) and got on.
    const auto BikeEntryNext = [&]()
    {
        if (Car.status == 4)
        {
            const float RightZ = Car.matrix.right.z;
            if (RightZ >= 0.5f || RightZ <= -0.5f || Car.matrix.up.z <= 0.f)
            {
                Begin(ESaCarTask::PickUpBike, -1);
                Session.PickUpAnim = Side == 0 ? (RightZ <= 0.f ? 353 : sa::car_anim::AlignLhs)
                                               : (RightZ >= 0.f ? 354 : sa::car_anim::AlignRhs);
                PedAnims.BlendAnimation(PedClump, sa::VehicleDataGroupForAnim(AnimGroups, AnimGroupIndex, Session.PickUpAnim),
                    Session.PickUpAnim, 8.f);
                UE_LOG(LogSaVehicleGame, Display, TEXT("Bike pick-up: right.z %.3f up.z %.3f, anim %d."), RightZ,
                    Car.matrix.up.z, Session.PickUpAnim);
                return;
            }
            Car.bike.flags = static_cast<std::uint8_t>(Car.bike.flags | 0x08);
        }
        Begin(ESaCarTask::GetIn, sa::car_anim::GetInLhs + Side);
    };
    const auto SetDoor = [&](sa::CarDoorAnim Kind, std::int32_t AnimId)
    {
        // CBoat::ProcessOpenDoor (0x6F0190) overrides CVehicle's with nothing: no door, no sound.
        if (Vehicle->BoatProcessOpenDoor())
        {
            return;
        }
        const auto Apply = [&](float Ratio)
        {
            if (Ratio < 0.f)
            {
                return;
            }
            // CAutomobile::OpenDoor's sound (the door's angle is ratio * open, closed at 0);
            // CVehicle::ProcessOpenDoor asks for none only for CAR_open before its start.
            const int32 DoorEvent = sa::CarOpenDoorAudioEvent(bRightDoor ? 3 : 2, Session.DoorRatio == 0.f,
                Ratio == 0.f, Ratio, !(Kind == sa::CarDoorAnim::Open && Ratio == 0.f));
            Session.DoorRatio = Ratio;
            if (Audio && DoorEvent != 0)
            {
                Audio->VehicleAudioEvent(Vehicle.Get(), DoorEvent);
            }
        };
        // CVehicle::ProcessOpenDoor (0x6D56C0): CVehicleAnimGroupData::GetInOutTimings (0x645630)
        // of the car's anim group for the anim's DOOR_TIME_* pair.
        const sa::VehicleInOutTiming Timing =
            sa::VehicleDataInOutTiming(AnimGroups, AnimGroupIndex, sa::CarDoorAnimTimingIndex(Kind));
        Apply(sa::ProcessOpenDoorRatio(Timing, Kind, AnimTime(PedClump, AnimId), Session.DoorRatio));
        if (AnimDone(PedClump, AnimId))
        {
            // Bug 68: the anim's finish callback in the same anim update (0x646020, 0x646490)
            // runs ProcessOpenDoor once more at time 1.0 for the open and close-from-inside
            // anims; CAR_closedoor_RHS (0.4 s) otherwise leaves the passenger door a third open.
            Apply(sa::FinishedDoorAnimRatio(Timing, Kind, Session.DoorRatio));
        }
        Vehicle->DoorOpenAngle[bRightDoor ? 2 : 0] = sa::CarDoorAngle(Session.DoorRatio, bRightDoor);
    };
    const auto PlacePed = [&](const sa::Vector3& Position, float Heading)
    {
        sa::SetRotateZOnly(PedPhysics.matrix, Heading);
        PedPhysics.matrix.position = Position;
        PedPhysics.currentRotation = Heading;
        PedPlayer.State().currentRotation = Heading;
        PedPlayer.State().aimingRotation = Heading;
        PedHeading = Heading;
    };
    // CTaskUtilityLineUpPedWithCar::ProcessPed (0x651BFE..0x651D07) for a bike: before m_fTime the
    // offset scaled by (m_fTime - now) / 600 (0x865060) is taken off the door, and the current
    // rotation turns by (1 - that) of its way to the bike's heading, once a frame of the original
    // (30 FPS); after it the rotation is the heading.
    const auto LineUpBikePed = [&]()
    {
        const uint32 Now = Timer.State().timeInMilliseconds;
        float Heading = PedHeading;
        sa::Vector3 At = Door;
        if (Now < Session.LineUpEndMs)
        {
            const float Share = static_cast<float>(static_cast<int32>(Session.LineUpEndMs - Now)) * 0.0016666667f;
            At = {Door.x - Share * Session.LineUpOffset.x, Door.y - Share * Session.LineUpOffset.y, Door.z};
            if (Rate.Tick())
            {
                Heading = PedHeading - (1.f - Share) * FMath::FindDeltaAngleRadians(CarHeading, PedHeading);
            }
        }
        else
        {
            Heading = CarHeading;
        }
        PlacePed(At, Heading);
    };
    // CTaskUtilityLineUpPedWithCar::ProcessPed (CarLineUp.h) for a car: every enter and exit
    // subtask's SetPedPosition runs it with its anim (bug 107). The offset from where the ped stood
    // fades over 600 ms, the seat offset and the height follow the anim, the orientation is slerped
    // over CAR_getin and CAR_getout. The current rotation's turn towards the heading is the exe's
    // once a frame: made at the original's 30 frames a second (Rate.Tick).
    const auto LineUpVehicle = [&]()
    {
        const sa::CarDoorVehicle D = CarDoorVehicleOf(*Vehicle, Session);
        sa::LineUpVehicle V;
        V.matrix = D.matrix;
        V.vehicleType = D.vehicleType;
        V.vehicleSubType = D.vehicleSubType;
        V.modelIndex = D.modelIndex;
        V.isVan = (D.modelFlags & 1) != 0;   // CVehicle::bIsVan from the handling's IS_VAN
        V.submergedInWater = (Car.physicalFlags & sa::VehiclePhysicalFlag::kSubmergedInWater) != 0;
        V.frontSeat = D.frontSeat;
        V.backSeat = D.backSeat;
        V.seatOffsetDistance = D.seatOffsetDistance;
        V.animGroup = Group;
        V.doorOffsets = D.doorOffsets;
        V.heightAboveRoad = D.heightAboveRoad;
        return V;
    };
    const auto LineUpPed = [&](std::int32_t AnimId)
    {
        const sa::AnimBlendAssociation* Anim = AnimId >= 0 ? sa::RpAnimBlendClumpGetAssociation(PedClump, AnimId) : nullptr;
        sa::LineUpAnim LineAnim;
        if (Anim && Anim->hierarchy)
        {
            LineAnim.id = AnimId;
            LineAnim.currentTime = Anim->currentTime;
            LineAnim.totalTime = Anim->hierarchy->totalTime;
            LineAnim.blendAmount = Anim->blendAmount;
            if (!sa::LineUpAnimPorted(AnimId) && !bLineUpAnimWarned)
            {
                bLineUpAnimWarned = true;
                UE_LOG(LogSaVehicleGame, Display,
                    TEXT("Car line-up: CTaskUtilityLineUpPedWithCar::ProcessPed is not ported for anim %d (its door offset or the jump-in turn); the ped is lined up as for the car anims."),
                    AnimId);
            }
        }
        sa::LineUpPed Ped;
        Ped.matrix = PedPhysics.matrix;
        Ped.moveSpeed = PedPhysics.moveSpeed;
        Ped.currentRotation = PedPhysics.currentRotation;
        Ped.aimingRotation = PedPlayer.State().aimingRotation;
        sa::ProcessLineUpPedWithCar(Session.CarLineUp, Ped, LineUpVehicle(), LineAnim.id >= 0 ? &LineAnim : nullptr,
            Timer.State().timeInMilliseconds, Timer.State().timeStep,
            [this](sa::Vector3& Point) { sa::FindZCoorForPed(Collision, Point); }, Rate.Tick());
        PedPhysics.matrix = Ped.matrix;
        PedPhysics.moveSpeed = Ped.moveSpeed;
        PedPhysics.currentRotation = Ped.currentRotation;
        PedPlayer.State().currentRotation = Ped.currentRotation;
        PedPlayer.State().aimingRotation = Ped.aimingRotation;
        PedHeading = Ped.currentRotation;
    };
    // CTaskComplexGoToCarDoorAndStandStill::ComputeRouteToDoor and its CTaskComplexFollowPointRoute
    // (bug 35): round the car's box when its own spheres are in the way.
    const auto MakeDoorRoute = [&](const sa::Vector3& Target)
    {
        SyncPedVehicles();
        const int32 CarId = Vehicle->PedWorldEntity;
        if (CarId < 0)
        {
            return false;
        }
        sa::pedgeometry::Entity Entity;
        Entity.matrix = Car.matrix;
        Entity.model = &Collision.Model(Collision.BuildingAt(CarId).model);
        Session.DoorRoute = sa::ComputeRouteToDoor(PedPhysics.matrix.position, Entity, Target,
            [this, CarId](const sa::Vector3& Start, const sa::Vector3& End) { return PedLineOfSight(Start, End, CarId, &PedPhysics); });
        Session.DoorRoutePoint = 0;
        Session.DoorRouteTarget = Target;
        Session.bDoorRoute = Session.DoorRoute.count > 0;
        if (Session.bDoorRoute)
        {
            // CTaskComplexFollowPointRoute's CreateTask, CalcGoToTaskType and CalcBlendRatio are not
            // ported: each point is a CTaskSimpleGoToPoint at the task's move state and target radius.
            Session.GoToDoor = sa::GoToPointTask::Make(sa::PedMoveState::Run, Session.DoorRoute.points[0],
                sa::go_to_car_door::kRouteTargetRadius, false, false);
            Session.GoToDoorFinished = false;
        }
        UE_LOG(LogSaVehicleGame, Display, TEXT("Car door walk: route round the car to door %d, %d points."),
            Session.Door, Session.DoorRoute.count);
        if (!bDoorRouteWarned)
        {
            bDoorRouteWarned = true;
            UE_LOG(LogSaVehicleGame, Display,
                TEXT("Car door walk: CTaskComplexFollowPointRoute's own go-to tasks and slow-down (5 m) are not ported; each route point is walked with CTaskSimpleGoToPoint."));
        }
        return Session.bDoorRoute;
    };
    // CTaskSimpleCarSetPedOut: back in the world where the line-up left the ped, standing, out of
    // the walls (PositionPedOutOfCollision, 0x647D65; bug 317).
    const auto SetPedOut = [&]()
    {
        PlayerInVehicle = false;
        PositionPlayerOutOfVehicleCollision(Session.Door, TEXT("get out"));
        PedWeaponsLeaveVehicle(TEXT("CTaskSimpleCarSetPedOut")); // 0x647FA2
        Session.CarTask = ESaCarTask::None;
        PedPhysics.entityFlags |= sa::PedEntityFlag::kUsesCollision;
        PedPhysics.moveSpeed = {};
        PedPhysics.turnSpeed = {};
        if (PedPhysicsWorld)
        {
            PedPhysicsWorld->ReturnPed(PedPhysics);
        }
        PedAnims.BlendAnimation(PedClump, PedAnimGroup, sa::move_anim::Idle, 4.f);
        UE_LOG(LogSaVehicleGame, Display, TEXT("Car task done: the player is out at %.2f, %.2f, %.2f."),
            PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z);
    };
    // CTimer::ms_fTimeStep * 0.02: the step in seconds.
    const float StepSecondsGame = Timer.State().timeStep * 0.02f;
    Session.CarTaskSeconds += StepSecondsGame;
    // The occupants of a car taken from the traffic and the peds coming out of it.
    StepCarJack(StepSecondsGame);
    // CTaskComplexEnterCar ends: CJ is back on foot where he stands (TASK_FINISHED, 0x63E674);
    // CTaskComplexEnterCar::CreateSubTask's CTaskSimpleCarSetPedOut::PositionPedOutOfCollision
    // (0x63E6A0) is not called here.
    const auto QuitEnterCar = [&](const TCHAR* Why)
    {
        Session.CarTask = ESaCarTask::None;
        Session.QuitAfterOpeningDoor = Session.QuitAfterDraggingPedOut = false;
        PedPhysics.entityFlags |= sa::PedEntityFlag::kUsesCollision;
        PedPhysics.moveSpeed = {};
        PedAnims.BlendAnimation(PedClump, PedAnimGroup, sa::move_anim::Idle, 4.f);
        // CCarEnterExit::QuitEnteringCar (0x650256): a bike is no longer being picked up.
        if (Model.IsBike) Car.bike.flags = static_cast<std::uint8_t>(Car.bike.flags & ~0x08);
        UE_LOG(LogSaVehicleGame, Display, TEXT("Car task quit (%s) at %.2f, %.2f, %.2f."), Why,
            PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z);
    };
    // With the door open (after CAR_open, or found open after the align): the slow pull-out of
    // whoever sits behind it (SaBootstrapCarJack.cpp), then quit if asked (0x63F034), else
    // straight in.
    const auto AfterDoorOpen = [&]()
    {
        StartCarJack();
        if (Session.JackSeat != sa::kNoSeat)
        {
            Begin(ESaCarTask::PullOut, sa::SlowDragPedOutAnim(Session.Door));
            SayCarJackLines();
        }
        else if (Session.QuitAfterDraggingPedOut)
        {
            QuitEnterCar(TEXT("with the door open"));
        }
        else
        {
            Begin(ESaCarTask::GetIn, sa::car_anim::GetInLhs + Side);
        }
    };
    // CTaskComplexEnterCar::ControlSubTask (0x63A890): the player's input breaks off entering.
    // The subtask the host's car task plays, as eTaskType.
    const std::int32_t EnterSubTask = [&]() -> std::int32_t
    {
        switch (Session.CarTask)
        {
        case ESaCarTask::GoToDoor: return sa::enter_car_task::GoToCarDoorAndStandStill;
        case ESaCarTask::Align: return sa::enter_car_task::CarAlign;
        case ESaCarTask::OpenDoor: return sa::enter_car_task::CarOpenDoorFromOutside;
        case ESaCarTask::PullOut: return sa::enter_car_task::CarSlowDragPedOut;
        case ESaCarTask::GetIn: return sa::enter_car_task::CarGetIn;
        case ESaCarTask::CloseDoor: return sa::enter_car_task::CarCloseDoorFromInside;
        case ESaCarTask::Shuffle: return sa::enter_car_task::CarShuffle;
        case ESaCarTask::PickUpBike: return sa::enter_car_task::BikePickUp;
        case ESaCarTask::WaitPedOutCar: return sa::WaitPedOutCarTaskType(); // 0x33D
        default: return -1;
        }
    }();
    if (EnterSubTask >= 0 && !PlayerInVehicle)
    {
        if (!bCarQuitFireWarned)
        {
            bCarQuitFireWarned = true;
            UE_LOG(LogSaVehicleGame, Display,
                TEXT("Car task: IsPlayerToQuitCarEnter does not read CVehicle::m_pFire (a burning car does not make CJ quit)."));
        }
        sa::PlayerQuitCarEnterInputs Quit;
        Quit.vehicle = Car.matrix;
        Quit.pedPosition = PedPhysics.matrix.position;
        Quit.pedCurrentRotation = PedPhysics.currentRotation;
        Quit.subTaskType = EnterSubTask;
        Quit.timeInMs = static_cast<std::int32_t>(Timer.State().timeInMilliseconds);
        Quit.enterStartMs = Session.EnterStartMs;
        Quit.cameraOrientation = PedCameraOrientation;
        Quit.disablePlayerControls = CarEnterPad.disablePlayerControls;
        Quit.walkUpDown = CarEnterPad.GetPedWalkUpDown();
        Quit.walkLeftRight = CarEnterPad.GetPedWalkLeftRight();
        if (sa::PlayerQuitCarEnterReadsMelee(EnterSubTask))
        {
            Quit.meleeAttackJustDown = CarEnterPad.MeleeAttackJustDown(false);
        }
        // The query reads nothing it changes, so its two calls in ControlSubTask agree.
        const bool bQuit = sa::IsPlayerToQuitCarEnter(Quit);
        if (bQuit && !Session.QuitAfterDraggingPedOut)
        {
            // 0x63A9B0: the ped behind the door says "do not drag me out": quit after opening.
            const sa::CarDoorVehicle V = CarDoorVehicleOf(*Vehicle, Session);
            const std::int32_t Seat = Session.Door > 0 ? sa::ComputeSlowJackedSeat(V, Session.Door) : sa::kNoSeat;
            const sa::CarSeatOccupant* Behind = Seat == -1 ? &V.driver
                : Seat >= 0 && Seat < 8 ? &V.passengers[static_cast<std::size_t>(Seat)] : nullptr;
            if (Behind && Behind->present && Behind->dontDragMeOutCar)
            {
                Session.QuitAfterOpeningDoor = true;
            }
            else
            {
                Session.QuitAfterDraggingPedOut = true;
            }
            UE_LOG(LogSaVehicleGame, Display, TEXT("Car task: the player quits entering during subtask %d."), EnterSubTask);
        }
        if (bQuit && sa::enter_car_task::EndsAtOnceOnQuit(EnterSubTask))
        {
            QuitEnterCar(TEXT("on the way to the door"));
            return false;
        }
    }
    switch (Session.CarTask)
    {
    case ESaCarTask::RollOut:
    case ESaCarTask::GetUp:
    case ESaCarTask::WaitPedOutCar:
        // CTaskSimpleCarJumpOut's roll, the get-up and CTaskSimpleWaitUntilPedIsOutCar run on foot
        // (PedCarRollOut in UpdatePed).
        return false;
    case ESaCarTask::None:
    {
        // CPlayerPed: F next to a car starts CTaskComplexEnterCarAsDriver, whose
        // CTaskComplexGoToCarDoorAndStandStill takes the door GetNearestCarDoor chooses.
        if (!EnterPressed || PlayerInVehicle)
        {
            return false;
        }
        // A bike too: GetNearestCarDoor takes its nearer side (bug 214).
        Session.Door = sa::car_door::None;
        if (!ChoosePlayerCarDoor())
        {
            Session.Door = sa::car_door::LeftFront;
            return false;
        }
        Door = sa::GetPositionToOpenCarDoor(CarDoorVehicleOf(*Vehicle, Session), Session.Door);
        const sa::Vector3& P = PedPhysics.matrix.position;
        const float Distance = FMath::Sqrt(FMath::Square(Door.x - P.x) + FMath::Square(Door.y - P.y));
        if (Distance < 10.f && FMath::Abs(Door.z - P.z) < 3.f)
        {
            // CTaskComplexEnterCar::CreateFirstSubTask (0x643A60): m_EnterCarStartTime.
            Session.EnterStartMs = static_cast<int32>(Timer.State().timeInMilliseconds);
            Session.QuitAfterOpeningDoor = Session.QuitAfterDraggingPedOut = false;
            // CTaskComplexGoToCarDoorAndStandStill::CreateFirstSubTask (0x64D440): straight to the
            // door with CTaskSimpleGoToPoint (run, radius 0.5, "move towards the target"), or round
            // the car's box when the car's own spheres are in the way.
            Session.GoToDoor = sa::GoToPointTask::Make(sa::PedMoveState::Run, Door,
                sa::go_to_car_door::kTargetRadius, true, false);
            Session.GoToDoorFinished = false;
            bCarDoorWalkLog = FParse::Param(SaCommandLine(), TEXT("SaCarDoorWalkLog"));
            Session.bDoorRoute = false;
            if (!Model.IsBike && sa::IsPathToDoorBlockedByVehicleCollisionModel(P, Car.matrix, Car.modelId,
                    Car.collision.spheres, Door))
            {
                MakeDoorRoute(Door);
            }
            Begin(ESaCarTask::GoToDoor, -1);
        }
        return false;
    }
    case ESaCarTask::GoToDoor:
    {
        const sa::Vector3& P = PedPhysics.matrix.position;
        if (EnterPressed)
        {
            QuitEnterCar(TEXT("enter pressed again"));
            return false;
        }
        if (Session.bDoorRoute)
        {
            // ControlSubTask (0x64A9F6) for the route: out of range ends the walk; a clear way goes
            // straight to the door (900); a door that moved more than 0.01 makes the route again
            // (CreateFirstSubTask). CreateNextSubTask (0x64D3F8): the route done, straight to the door.
            if (!sa::IsVehicleInRange(Car.matrix.position, P, sa::go_to_car_door::kMaxSeekDistance))
            {
                QuitEnterCar(TEXT("the car is out of range"));
                return false;
            }
            const float Mx = Door.x - Session.DoorRouteTarget.x, My = Door.y - Session.DoorRouteTarget.y,
                Mz = Door.z - Session.DoorRouteTarget.z;
            bool bStraight = !sa::IsPathToDoorBlockedByVehicleCollisionModel(P, Car.matrix, Car.modelId,
                Car.collision.spheres, Door);
            if (!bStraight && std::sqrt(Mx * Mx + My * My + Mz * Mz) > sa::go_to_car_door::kRouteDoorMoved)
            {
                bStraight = !MakeDoorRoute(Door);
            }
            else if (!bStraight && Session.GoToDoorFinished)
            {
                ++Session.DoorRoutePoint;
                bStraight = Session.DoorRoutePoint >= Session.DoorRoute.count;
                if (!bStraight)
                {
                    Session.GoToDoor = sa::GoToPointTask::Make(sa::PedMoveState::Run,
                        Session.DoorRoute.points[static_cast<std::size_t>(Session.DoorRoutePoint)],
                        sa::go_to_car_door::kRouteTargetRadius, false, false);
                    Session.GoToDoorFinished = false;
                }
            }
            if (bStraight)
            {
                Session.bDoorRoute = false;
                Session.GoToDoor = sa::GoToPointTask::Make(sa::PedMoveState::Run, Door,
                    sa::go_to_car_door::kTargetRadius, true, false);
                Session.GoToDoorFinished = false;
                UE_LOG(LogSaVehicleGame, Display, TEXT("Car door walk: straight to the door from %.2f, %.2f."), P.x, P.y);
            }
            return false;
        }
        if (!Session.GoToDoorFinished)
        {
            // CTaskComplexGoToCarDoorAndStandStill::ControlSubTask (0x64A820) for CTaskSimpleGoToPoint:
            // out of range (IsVehicleInRange, 50 m) ends the walk; otherwise the nearest door again
            // (CTaskComplexEnterCarAsDriver has no target door) and CTaskSimpleGoToPoint::UpdatePoint.
            if (!sa::IsVehicleInRange(Car.matrix.position, P, sa::go_to_car_door::kMaxSeekDistance))
            {
                QuitEnterCar(TEXT("the car is out of range"));
                return false;
            }
            if (!ChoosePlayerCarDoor(false))
            {
                QuitEnterCar(TEXT("no door has room"));
                return false;
            }
            Door = sa::GetPositionToOpenCarDoor(CarDoorVehicleOf(*Vehicle, Session), Session.Door);
            Session.GoToDoor.UpdatePoint(Door, Session.GoToDoor.radius, false);
            return false;  // the ped walks in UpdatePed (PedGoToCarDoor)
        }
        // CreateNextSubTask (0x64D2B0): arrived when the target was reached within 3 m of height;
        // CTaskComplexEnterCar::CreateNextSubTask (0x63E990) ends the enter task otherwise.
        if ((Session.GoToDoor.flags & 4) == 0
            || !(FMath::Abs(Session.GoToDoor.target.z - P.z) < sa::go_to_car_door::kArrivedHeight))
        {
            QuitEnterCar(TEXT("the door was not reached"));
            return false;
        }
        // CTaskComplexEnterCar::PreparePedForVehicleEnter (0x63AC80): the ped stops colliding at
        // the door; TASK_FINISHED (0x63E67A) and CTaskSimpleCarSetPedOut turn it back on.
        PedPhysics.entityFlags &= ~sa::PedEntityFlag::kUsesCollision;
        // 0x63ACC0: the line-up takes the door minus where the ped stands and fades it out over
        // 600 ms (the car's align keeps its own interpolation above).
        Session.bLineUp = Model.IsBike;
        Session.LineUpOffset = {Door.x - P.x, Door.y - P.y, 0.f}; // ProcessPed zeroes the z (0x651C5B)
        Session.LineUpEndMs = Timer.State().timeInMilliseconds + 600;
        Session.CarLineUp = sa::LineUpPedWithCar::Make({Door.x - P.x, Door.y - P.y, Door.z - P.z},
            Timer.State().timeInMilliseconds, 600, 0, Session.Door);
        // 0x63ECxx: a bike skips the car align and door-open tasks: picked up first when it lies
        // on its side (CTaskSimplePickUpBike), else got on.
        if (Model.IsBike) BikeEntryNext();
        else Begin(ESaCarTask::Align, sa::car_anim::AlignLhs + Side);
        break;
    }
    default:
        break;
    }
    PedClump.Update(StepSecondsGame, true);
    switch (Session.CarTask)
    {
    case ESaCarTask::Align:
    {
        // CTaskSimpleCarAlign::SetPedPosition (0x645C70): the line-up with CAR_align. Bug 107: the
        // host used to slide the ped from where it stood to the door by the anim's progress.
        LineUpPed(sa::car_anim::AlignLhs + Side);
        if (AnimDone(PedClump, sa::car_anim::AlignLhs + Side))
        {
            // CTaskComplexEnterCar::CreateNextSubTask_AfterSimpleCarAlign (0x63F970): the door is
            // opened only when CCarEnterExit::CarHasDoorToOpen; a door already fully open (or
            // gone) goes straight on to the pull-out or the get-in, or ends the task when the
            // player asked to quit after opening (bug 272). The door's own angle, not the last
            // ratio of the session, which may belong to the other door.
            const float OpenAngle = sa::CarDoorAngle(1.f, bRightDoor);
            const float DoorAngle = Vehicle->DoorOpenAngle[bRightDoor ? 2 : 0];
            Session.DoorRatio = DoorAngle / OpenAngle; // CDoor::GetAngleOpenRatio 0x6F47E0
            const bool bDoorMissing = Vehicle->HasDamage() &&
                Vehicle->DamageState().manager.GetDoorStatus(
                    bRightDoor ? sa::CarDoorId::kRightFront : sa::CarDoorId::kLeftFront) == 4; // DAMSTATE_NOTPRESENT
            if (sa::CarHasDoorToOpen(DoorAngle, OpenAngle, bDoorMissing))
            {
                Begin(ESaCarTask::OpenDoor, sa::car_anim::OpenLhs + Side);
            }
            else
            {
                UE_LOG(LogSaVehicleGame, Display, TEXT("Car task: door %d is already open (%.3f rad%s); no CAR_open."),
                    Session.Door, DoorAngle, bDoorMissing ? TEXT(", missing") : TEXT(""));
                if (Session.QuitAfterOpeningDoor) QuitEnterCar(TEXT("the door was open"));
                else AfterDoorOpen();
            }
        }
        break;
    }
    case ESaCarTask::OpenDoor:
        LineUpPed(sa::car_anim::OpenLhs + Side); // CTaskSimpleCarOpenDoorFromOutside 0x645F80
        SetDoor(sa::CarDoorAnim::Open, sa::car_anim::OpenLhs + Side);
        if (AnimDone(PedClump, sa::car_anim::OpenLhs + Side))
        {
            // CTaskComplexEnterCar after the door is open (0x63EE4E): quit when the player asked
            // to before it.
            if (Session.QuitAfterOpeningDoor)
            {
                QuitEnterCar(TEXT("after opening the door"));
                break;
            }
            AfterDoorOpen();
        }
        break;
    case ESaCarTask::PickUpBike:
    {
        // CTaskSimplePickUpBike::SetPedPosition (0x6462D0): the line-up with the anim. ProcessPed
        // (0x64D910): past 0.4667 s (0x86F0DC) of CAR_align[HI] the bike is bGettingPickedUp,
        // which CBike::ProcessControl rights.
        LineUpBikePed();
        if ((Car.bike.flags & 0x08) == 0 && AnimTime(PedClump, Session.PickUpAnim) > 0.4667f)
        {
            Car.bike.flags = static_cast<std::uint8_t>(Car.bike.flags | 0x08);
            UE_LOG(LogSaVehicleGame, Display, TEXT("Bike pick-up: the bike is lifted (up.z %.3f)."), Car.matrix.up.z);
        }
        if (AnimDone(PedClump, Session.PickUpAnim))
        {
            // CTaskComplexEnterCar::CreateNextSubTask after TASK_SIMPLE_BIKE_PICK_UP (0x63EDAB): the
            // player gives up on a bike moving faster than 0.2 (2D); then as at the door.
            const float Speed2 = Car.moveSpeed.x * Car.moveSpeed.x + Car.moveSpeed.y * Car.moveSpeed.y;
            if (Speed2 > 0.2f * 0.2f) QuitEnterCar(TEXT("the bike moves"));
            else if (Session.QuitAfterOpeningDoor) QuitEnterCar(TEXT("after picking the bike up"));
            else BikeEntryNext();
        }
        break;
    }
    case ESaCarTask::PullOut:
        // CTaskSimpleCarSlowDragPedOut: CAR_pulloutL_LHS / _RHS at the door, then CTaskSimpleCarGetIn.
        LineUpPed(sa::SlowDragPedOutAnim(Session.Door)); // 0x6480E0
        if (AnimDone(PedClump, sa::SlowDragPedOutAnim(Session.Door)))
        {
            // 0x63F2ED: with a quit the player stays outside. CreateNextSubTask clears
            // m_bQuitAfterDraggingPedOut and, with m_pDraggedPed, waits until that ped is out of
            // the car (CTaskSimpleWaitUntilPedIsOutCar), else the enter task ends.
            if (Session.QuitAfterDraggingPedOut)
            {
                Session.QuitAfterDraggingPedOut = false;
                if (Session.JackVictimId != INDEX_NONE) StartWaitPedOutCar();
                else QuitEnterCar(TEXT("after pulling the ped out"));
            }
            else
            {
                Begin(ESaCarTask::GetIn, sa::car_anim::GetInLhs + Side);
            }
        }
        break;
    case ESaCarTask::GetIn:
        if (Model.IsBike && Session.bLineUp)
        {
            LineUpBikePed();
        }
        else
        {
            if (Model.IsBike) PlacePed(Door, CarHeading);
            else LineUpPed(sa::car_anim::GetInLhs + Side); // CTaskSimpleCarGetIn::SetPedPosition 0x6467A0
        }
        if (AnimDone(PedClump, sa::car_anim::GetInLhs + Side))
        {
            // CTaskSimpleCarGetIn's end (0x64DB4D).
            PedWeaponsEnterVehicle(TEXT("CTaskSimpleCarGetIn"));
            if (Model.IsBike)
            {
                PlayerInVehicle = true;
                MountBike(Car);
                Session.bLineUp = false;
                // The way off stays the left side (CCarEnterExit::ComputeTargetDoorToExit for a
                // bike is not ported; GetOut plays the LHS anim at the left door).
                Session.Door = sa::car_door::LeftFront;
                if (PedPhysicsWorld) PedPhysicsWorld->RemovePed();
                Session.Camera = sa::FollowCamera();
                Session.CameraCollision.Reset();
                Session.SeatedThisStep = true; // bug 271
                RemoveGetInAnims(PedClump);
                Begin(ESaCarTask::Driving, 194);
            }
            else
            {
                // CTaskSimpleCarGetIn's end: CCarEnterExit::MakeUndraggedPassengerPedsLeaveCar.
                StartPassengersLeaving();
                Begin(ESaCarTask::CloseDoor, sa::car_anim::CloseDoorLhs + Side);
            }
        }
        break;
    case ESaCarTask::CloseDoor:
        LineUpPed(sa::car_anim::CloseDoorLhs + Side); // CTaskSimpleCarCloseDoorFromInside 0x6463F0
        SetDoor(sa::CarDoorAnim::CloseDoorFromInside, sa::car_anim::CloseDoorLhs + Side);
        if (AnimDone(PedClump, sa::car_anim::CloseDoorLhs + Side) && bRightDoor &&
            (Car.handling.modelFlags & 0x200) == 0)
        {
            // Through the passenger door (0x63F69A): the driver is told to get out, the player
            // shuffles across (CTaskSimpleCarShuffle, CAR_shuffle_RHS) before taking the wheel.
            if (PedPhysicsWorld)
            {
                PedPhysicsWorld->RemovePed();
            }
            StartDriverLeaving();
            Begin(ESaCarTask::Shuffle, kCarShuffleAnim);
        }
        else if (AnimDone(PedClump, sa::car_anim::CloseDoorLhs + Side))
        {
            // CTaskSimpleCarSetPedInAsDriver: the ped leaves the world, the car takes the pad.
            PlayerInVehicle = true;
            PedWeaponsEnterVehicle(TEXT("CTaskSimpleCarSetPedInAsDriver")); // 0x64BCA3
            if (PedPhysicsWorld)
            {
                PedPhysicsWorld->RemovePed();
            }
            Session.Camera = sa::FollowCamera();
            Session.CameraCollision.Reset();
            Session.SeatedThisStep = true; // bug 271
            RemoveGetInAnims(PedClump);
            Begin(ESaCarTask::Driving, PedAnims.Group(0).GetAnimationId("CAR_sit"));
        }
        break;
    case ESaCarTask::Shuffle:
        // CTaskSimpleCarShuffle::SetPedPosition (0x646920): CPed::SetPedPositionInCar only for a
        // ped bInVehicle, which CTaskSimpleCarSetPedInAsDriver sets after the shuffle (0x64B950),
        // so the line-up with CAR_shuffle: at the door's line-up place, as while closing the door,
        // the anim's root carrying CJ from the passenger seat to the driver's. Bug 271: placed in
        // the passenger seat, CJ was drawn 0.95 m across at the shuffle's start and the end.
        LineUpPed(kCarShuffleAnim);
        if (AnimDone(PedClump, kCarShuffleAnim))
        {
            PlayerInVehicle = true;
            PedWeaponsEnterVehicle(TEXT("CTaskSimpleCarSetPedInAsDriver")); // 0x64BCA3
            Session.Camera = sa::FollowCamera();
            Session.CameraCollision.Reset();
            Session.SeatedThisStep = true; // bug 271
            RemoveGetInAnims(PedClump);
            Begin(ESaCarTask::Driving, PedAnims.Group(0).GetAnimationId("CAR_sit"));
        }
        break;
    case ESaCarTask::Driving:
    {
        // The driver gets out through the driver's door (ComputeTargetDoorToExit).
        Session.Door = sa::car_door::LeftFront;
        // CPed::SetPedPositionInCar: the driver at the front seat (mirrored to the left).
        const sa::Vector3 Seat{-Model.FrontSeat.x, Model.FrontSeat.y, Model.FrontSeat.z};
        if (Model.IsBike) PlaceBikeRider();
        else
        {
            // The ped takes the car's whole matrix (pitch and roll too). CWorld::Process sets it
            // again after the car's step (SetPedPositionInCarAfterStep).
            PlacePed(sa::TransformPoint(Car.matrix, Seat), CarHeading);
            PedPhysics.matrix = sa::PedPositionInCar(Car.matrix, Model.FrontSeat, Model.BackSeat, -1, Model.AnimGroup);
            if (!bDrivingAnimsWarned)
            {
                // CTaskSimpleCarDrive::ProcessPed -> CVehicle::ProcessDrivingAnims (0x6DF4A0) picks the
                // drive set: low car, boat, then CVehicleAnimGroupData::UsesKartDrivingAnims (0x6D09E0)
                // and UsesTruckDrivingAnims (0x639FE0), else by DRIVING_SKILL. The set's steering
                // blend is not ported: the driver keeps CAR_sit (docs/notes/vehicle-animation-group-data.ru.md).
                bDrivingAnimsWarned = true;
                const bool bKart = sa::VehicleDataUsesKartAnims(AnimGroups, AnimGroupIndex);
                const bool bTruck = sa::VehicleDataUsesTruckAnims(AnimGroups, AnimGroupIndex);
                UE_LOG(LogSaVehicleGame, Display,
                    TEXT("Car task: CVehicle::ProcessDrivingAnims is not ported; anim group %d would drive with the %s set, the driver keeps CAR_sit."),
                    AnimGroupIndex, (Car.handling.modelFlags & 4) != 0 ? TEXT("low") : bKart ? TEXT("kart") : bTruck ? TEXT("truck") : TEXT("skill"));
            }
        }
        if (!Model.IsBike && Car.kind != sa::VehicleKind::Automobile)
        {
            if (EnterPressed)
            {
                if (!bLeaveBySpeedWarned)
                {
                    bLeaveBySpeedWarned = true;
                    UE_LOG(LogSaVehicleGame, Display,
                        TEXT("Car task: the exit by speed (CanPedJumpOutCar, CTaskSimpleCarJumpOut) is ported for automobiles and bikes only; this vehicle is left at any speed."));
                }
                Session.GetOutAnim = sa::car_anim::GetOutLhs;
                Session.bGetOutUpsideDown = false;
                Session.CarLineUp = sa::LineUpPedWithCar::Make({}, Timer.State().timeInMilliseconds, 0, 0, Session.Door);
                Begin(ESaCarTask::GetOut, sa::car_anim::GetOutLhs);
            }
            break;
        }
        // CPlayerInfo::Process (0x5702B6): the exit button. Held while the car is too fast for either
        // exit, it keeps trying (and CAutomobile::ProcessControlInputs holds the handbrake).
        sa::PlayerExitInputs Exit;
        Exit.target = EnterPad.GetTarget();
        Exit.exitJustDown = EnterPressed;
        Exit.exitHeld = EnterHeld;
        Exit.trying = Session.TryingToExit;
        Exit.statusPlayer = Car.status == 0;
        Exit.timeMs = Timer.State().timeInMilliseconds;
        Exit.timeStep = Timer.State().timeStep;
        sa::JumpOutVehicle Speed = JumpOutVehicleOf(Car);
        const sa::PlayerExitDecision Decision = sa::DecidePlayerExit(Exit, Speed);
        Car.moveSpeed = Speed.stepOut.moveSpeed;
        Car.turnSpeed = Speed.stepOut.turnSpeed;
        if (Decision.trying != Session.TryingToExit || Decision.leave)
        {
            const float Ground = Car.moveSpeed.x * Car.moveSpeed.x + Car.moveSpeed.y * Car.moveSpeed.y;
            UE_LOG(LogSaVehicleGame, Display, TEXT("Car exit: %s at %.2f m/s (squared ground speed %.4f)."),
                Decision.leave ? TEXT("leave task") : Decision.trying ? TEXT("trying") : TEXT("not trying"),
                FMath::Sqrt(Ground) * 50.f, Ground);
        }
        Session.TryingToExit = Decision.trying;
        if (Decision.leave)
        {
            // CTaskComplexLeaveCar(vehicle, 0, 0, true, false): CTaskSimpleCarDriveTimed(0), then
            // CTaskSimpleCarWaitToSlowDown(SLOW_ENOUGH_TO_STEP_OR_JUMP) from the next step.
            Begin(ESaCarTask::WaitToSlowDown, -1);
        }
        break;
    }
    case ESaCarTask::WaitToSlowDown:
    case ESaCarTask::JumpOut:
    {
        // CTaskSimpleCarWaitToSlowDown / CTaskSimpleCarJumpOut::SetPedPosition: in the seat
        // (SetPedPositionInCarAfterStep puts the ped on the car's new matrix after its step).
        // The jump-out keeps the matrix its SetPedPosition left (the seat with the z pull).
        if (Session.CarTask == ESaCarTask::WaitToSlowDown)
        {
            if (Model.IsBike) PlaceBikeRider(); // CPed::SetPedPositionInCar's bike branch
            else
            {
                const sa::Vector3 Seat{-Model.FrontSeat.x, Model.FrontSeat.y, Model.FrontSeat.z};
                PlacePed(sa::TransformPoint(Car.matrix, Seat), CarHeading);
                PedPhysics.matrix = sa::PedPositionInCar(Car.matrix, Model.FrontSeat, Model.BackSeat, -1, Model.AnimGroup);
            }
            sa::JumpOutVehicle Speed = JumpOutVehicleOf(Car);
            const bool bDone = sa::WaitToSlowDownDone(sa::LeaveCarWaitType(false, false, true, true), Speed,
                Timer.State().timeInMilliseconds, Timer.State().timeStep);
            Car.moveSpeed = Speed.stepOut.moveSpeed;
            Car.turnSpeed = Speed.stepOut.turnSpeed;
            if (!bDone)
            {
                break;
            }
            // CTaskComplexLeaveCar::CreateNextSubTask (0x641B68). The door's room checks
            // (IsRoomForPedToLeaveCar) are not ported: the driver's door is always taken.
            const bool bStep = sa::LeaveCarAfterWait(Speed.stepOut) == sa::kTaskCarGetOut;
            UE_LOG(LogSaVehicleGame, Display, TEXT("Car exit: %s at %.2f m/s."), bStep ? TEXT("get out") : TEXT("jump out"),
                FMath::Sqrt(Car.moveSpeed.x * Car.moveSpeed.x + Car.moveSpeed.y * Car.moveSpeed.y) * 50.f);
            if (bStep && Model.IsBike)
            {
                // A bike slow enough to step off: CAR_getout_LHS of the bike's group, as before.
                Session.GetOutAnim = sa::car_anim::GetOutLhs;
                Session.bGetOutUpsideDown = false;
                Session.CarLineUp = sa::LineUpPedWithCar::Make({}, Timer.State().timeInMilliseconds, 0, 0, Session.Door);
                Begin(ESaCarTask::GetOut, sa::car_anim::GetOutLhs);
                break;
            }
            if (bStep)
            {
                // CTaskSimpleCarGetOut::ComputeAnimID (0x647330): a still car on its roof (or on the
                // side away from the door) is crawled out of, CAR_crawloutRHS of group 0 (bug 193).
                const sa::CarGetOutAnim OutAnim = sa::ComputeCarGetOutAnim(false, 0,
                    sa::IsCarUpsideDown(0, Car.matrix.up.z, Car.numContactWheels, sa::CanPedStepOutCar(Speed.stepOut, false)),
                    Car.matrix.right.z, Session.Door);
                Session.bGetOutUpsideDown = OutAnim.upsideDown;
                Session.GetOutAnim = OutAnim.anim;
                if (OutAnim.upsideDown)
                {
                    const int32 Crawl = PedAnims.Group(0).GetAnimationId(
                        OutAnim.anim == sa::line_up_anim::CrawlOutLhs ? "CAR_crawloutRHS" : "CAR_crawloutRHS2");
                    if (Crawl != OutAnim.anim && !bCrawlAnimWarned)
                    {
                        bCrawlAnimWarned = true;
                        UE_LOG(LogSaVehicleGame, Warning, TEXT("Car exit: the crawl anim is %d here, %d in the exe."),
                            Crawl, OutAnim.anim);
                    }
                    Session.GetOutAnim = Crawl;
                    UE_LOG(LogSaVehicleGame, Display, TEXT("Car exit: the car is upside down (up.z %.2f); crawl out."),
                        Car.matrix.up.z);
                }
                // CTaskComplexLeaveCar's line-up (0x63BAE0): no offset, mode 0.
                Session.CarLineUp = sa::LineUpPedWithCar::Make({}, Timer.State().timeInMilliseconds, 0, 0, Session.Door);
                Begin(ESaCarTask::GetOut, Session.GetOutAnim);
                break;
            }
            // CTaskSimpleCarJumpOut's constructor (0x64BE40): the car's speed, z, y, x squared.
            const sa::Vector3& M = Car.moveSpeed;
            Session.JumpOutSpeed = std::sqrt(M.z * M.z + M.y * M.y + M.x * M.x);
            Begin(ESaCarTask::JumpOut, sa::JumpOutAnim(Session.Door));
            break;
        }
        // CTaskSimpleCarJumpOut::ProcessPed (0x64DD60) in the seat.
        const float Time = AnimTime(PedClump, sa::JumpOutAnim(Session.Door));
        // 0x64DDDA: the decaying speed that ProcessPed adds to the anim's shift (in the seat the
        // shift moves nothing).
        const sa::JumpOutVehicle Types = JumpOutVehicleOf(Car);
        if (sa::JumpOutSpeedDecays(true, Time, Types.vehicleType, Types.vehicleSubType))
        {
            Session.JumpOutSpeed = sa::JumpOutSpeedDecay(Timer.State().timeStep) * Session.JumpOutSpeed;
        }
        if (!(Time > sa::JumpOutLeaveTime(Types.vehicleType, Types.vehicleSubType)))
        {
            // 0x64DEF8: CVehicle::ProcessOpenDoor only for m_nVehicleType 0.
            if (Types.vehicleType != 0) break;
            // CVehicle::ProcessOpenDoor (0x6D56C0) for CAR_rollout.
            const float Ratio = sa::RollOutDoorRatio(Time, Session.DoorRatio);
            if (Ratio >= 0.f)
            {
                Session.DoorRatio = Ratio;
            }
            Vehicle->DoorOpenAngle[bRightDoor ? 2 : 0] = sa::CarDoorAngle(Session.DoorRatio, bRightDoor);
            break;
        }
        // 0x64DE6E: the ped leaves the car: CTaskSimpleCarSetPedOut's part, RemoveCarSitAnim, the
        // heading, the car's speed, m_pEntityIgnoredCollision = the car, bKnockedOffBike.
        PositionPlayerOutOfVehicleCollision(Session.Door, TEXT("jump out")); // 0x64DEE0 -> 0x647D65
        RemoveCarSitAnim(PedAnims, PedClump, PedAnimGroup);
        PlacePed(PedPhysics.matrix.position, sa::JumpOutHeading(CarHeading, Car.matrix.up.z));
        PlayerInVehicle = false;
        PedWeaponsLeaveVehicle(TEXT("CTaskSimpleCarGetOut")); // 0x64DCDE
        LeaveBike(Car);
        if (Model.IsBike)
        {
            LogLeftBike(Session, Car);
            Session.BikeLeftSeconds = ElapsedMilliseconds / 1000.0;
        }
        PedPhysics.entityFlags |= sa::PedEntityFlag::kUsesCollision;
        PedPhysics.pedState = 1;
        PedPhysics.moveSpeed = Car.moveSpeed;
        PedPhysics.turnSpeed = {};
        PedPhysics.pedFlags[1] |= sa::PedFlag::kKnockedOffBike;
        // m_pVehicle stays the car: with bKnockedOffBike, CVehicle::SpecialEntityPreCollisionStuff
        // (0x6D666E) turns the car's collision with the ped off. The car must be in the peds'
        // world for that (a session that started in the car has not added it yet).
        SyncPedVehicles();
        PedPhysics.vehicle = Vehicle->PedWorldEntity;
        PedPhysics.entityIgnoredCollision = Vehicle->PedWorldEntity;
        if (PedPhysicsWorld)
        {
            PedPhysicsWorld->ReturnPed(PedPhysics);
        }
        if (!bJumpOutDoorWarned)
        {
            bJumpOutDoorWarned = true;
            UE_LOG(LogSaVehicleGame, Display,
                TEXT("Car task: the jump-out's door damage status (CDamageManager::SetDoorStatus, a swinging door) is not ported."));
        }
        Session.CarTask = ESaCarTask::RollOut;
        Session.CarTaskSeconds = 0.f;
        UE_LOG(LogSaVehicleGame, Display, TEXT("Car exit: out of the car at %.2f, %.2f, %.2f, roll speed %.2f m/s, anim time %.3f."),
            PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z,
            Session.JumpOutSpeed * 50.f, Time);
        break;
    }
    case ESaCarTask::GetOut:
    {
        const int32 OutAnim = Session.GetOutAnim >= 0 ? Session.GetOutAnim : sa::car_anim::GetOutLhs;
        if (Model.IsBike)
        {
            PlacePed(Door, CarHeading);
        }
        else
        {
            // CTaskSimpleCarGetOut::SetPedPosition (0x6472F0): in the seat while the anim has no
            // weight yet, then the line-up with it.
            const sa::AnimBlendAssociation* Out = sa::RpAnimBlendClumpGetAssociation(PedClump, OutAnim);
            if (!Out || Out->blendAmount == 0.f)
            {
                PedPhysics.matrix = sa::PedPositionInCar(Car.matrix, Model.FrontSeat, Model.BackSeat, -1, Model.AnimGroup);
            }
            else
            {
                LineUpPed(OutAnim);
            }
        }
        // CTaskSimpleCarGetOut::ProcessPed (0x64DC70): no door is opened when crawling out.
        if (!Model.IsBike && !Session.bGetOutUpsideDown) SetDoor(sa::CarDoorAnim::GetOut, OutAnim);
        if (AnimDone(PedClump, OutAnim))
        {
            if (!Model.IsBike)
            {
                // CTaskComplexLeaveCar::CreateNextSubTask after CTaskSimpleCarGetOut (0x641D5D): the
                // line-up keeps the ped where it is (mode 2); CCarEnterExit::CarHasDoorToClose (the
                // door is open) gives CTaskSimpleCarCloseDoorFromOutside, else CTaskSimpleCarSetPedOut.
                Session.CarLineUp.mode = 2;
                if (Session.DoorRatio != 0.f) Begin(ESaCarTask::CloseOutside, sa::car_anim::CloseLhs);
                else SetPedOut();
            }
            else
            {
                PlayerInVehicle = false;
                // CTaskSimpleCarSetPedOut::ProcessPed (0x647D65): out of the wall the bike leans
                // on (bug 317: the door's place inside a building pushed CJ onto its roof).
                PositionPlayerOutOfVehicleCollision(Session.Door, TEXT("bike"));
                PedWeaponsLeaveVehicle(TEXT("CTaskSimpleCarSetPedOut")); // 0x647FA2
                LeaveBike(Car);
                LogLeftBike(Session, Car);
                Session.BikeLeftSeconds = ElapsedMilliseconds / 1000.0;
                Session.CarTask = ESaCarTask::None;
                PedPhysics.entityFlags |= sa::PedEntityFlag::kUsesCollision; // CTaskSimpleCarSetPedOut
                PedPhysics.pedState = 1;
                PedPhysics.moveSpeed = {};
                PedPhysics.turnSpeed = {};
                if (PedPhysicsWorld) PedPhysicsWorld->ReturnPed(PedPhysics);
                PedAnims.BlendAnimation(PedClump, PedAnimGroup, sa::move_anim::Idle, 4.f);
                Session.BikeExitCheckSeconds = Session.BikeLeftSeconds + 1.0;
                Session.BikeExitBikeZ = Car.matrix.position.z;
                UE_LOG(LogSaVehicleGame, Display, TEXT("Bike rider out: %.3f %.3f %.3f (door %.3f %.3f %.3f), bike at %.3f %.3f %.3f."),
                    PedPhysics.matrix.position.x, PedPhysics.matrix.position.y, PedPhysics.matrix.position.z,
                    Door.x, Door.y, Door.z, Car.matrix.position.x, Car.matrix.position.y, Car.matrix.position.z);
            }
        }
        break;
    }
    case ESaCarTask::CloseOutside:
        LineUpPed(sa::car_anim::CloseLhs); // CTaskSimpleCarCloseDoorFromOutside::SetPedPosition 0x6465E0
        SetDoor(sa::CarDoorAnim::CloseFromOutside, sa::car_anim::CloseLhs);
        if (AnimDone(PedClump, sa::car_anim::CloseLhs))
        {
            SetPedOut();
        }
        break;
    default:
        break;
    }
    SnapshotPed();
    return true;
}

void ASaBootstrapGameMode::SetPedPositionInCarAfterStep()
{
    // CWorld::Process (0x5684A0) calls CPedIntelligence::ProcessAfterProcCol (0x568A26) after the
    // entities' ProcessControl and collision; CTaskSimpleCarDrive::SetPedPosition (0x63C770) and
    // CTaskSimpleCarShuffle::SetPedPosition (0x646920) then run CPed::SetPedPositionInCar
    // (0x5DF910): the ped's matrix is the car's matrix of this step with the seat's offset.
    // UpdatePedCarTask runs before the car's step, so without this the seated ped is drawn on
    // the car's previous matrix, a step behind (at 30 m/s, a metre back into the body).
    if (!PedActor || !Vehicle || !VehicleSession || !PedPoseCurrent.bValid) return;
    const FSaVehicleSession& Session = *VehicleSession;
    const FSaVehicleModel& Model = Vehicle->Model();
    if (Model.IsBike)
    {
        // StepBikeRider places a riding rider after the bike's step. CTaskSimpleCarWaitToSlowDown and
        // CTaskSimpleCarJumpOut (bug 332) run CPed::SetPedPositionInCar without the rider's anims;
        // the jump-out pulls the rider to the ground over the rollout's first 0.27 s (0x647590).
        if (!PlayerInVehicle || Session.SeatedThisStep ||
            (Session.CarTask != ESaCarTask::WaitToSlowDown && Session.CarTask != ESaCarTask::JumpOut)) return;
        PlaceBikeRider();
        if (Session.CarTask == ESaCarTask::JumpOut)
            if (const sa::AnimBlendAssociation* Roll = sa::RpAnimBlendClumpGetAssociation(PedClump, sa::JumpOutAnim(Session.Door)))
            {
                const sa::JumpOutVehicle Types = JumpOutVehicleOf(Vehicle->Physics());
                sa::Vector3 Found = PedPhysics.matrix.position;
                const std::int32_t Ignored = Collision.ignoreEntity;
                Collision.ignoreEntity = Vehicle->PedWorldEntity;
                sa::FindZCoorForPed(Collision, Found);
                Collision.ignoreEntity = Ignored;
                PedPhysics.matrix.position.z = sa::JumpOutPulledZ(PedPhysics.matrix.position.z, Found.z, Roll->currentTime,
                    Types.vehicleType, Types.vehicleSubType);
            }
        // As below for a seated driver: only the ped's frame moves to the bike's new matrix.
        const sa::Matrix& R = PedPhysics.matrix;
        PedPoseCurrent.Position = FVector(R.position.x, R.position.y, R.position.z);
        FMatrix RiderAxes = FMatrix::Identity;
        const FVector RRight(R.right.x, R.right.y, R.right.z), RForward(R.forward.x, R.forward.y, R.forward.z),
            RUp(R.up.x, R.up.y, R.up.z);
        RiderAxes.SetAxes(&RRight, &RForward, &RUp);
        PedPoseCurrent.Rotation = FTransform(RiderAxes).GetRotation();
        return;
    }
    // CTaskSimpleCarWaitToSlowDown::SetPedPosition (0x646AB0) and CTaskSimpleCarJumpOut's in the
    // seat (0x647590) run CPed::SetPedPositionInCar as the drive task does.
    const bool bDriving = PlayerInVehicle && (Session.CarTask == ESaCarTask::Driving ||
        Session.CarTask == ESaCarTask::WaitToSlowDown || Session.CarTask == ESaCarTask::JumpOut);
    // CTaskSimpleCarShuffle lines the ped up with the car instead (UpdatePedCarTask).
    if (!bDriving) return;
    if (Session.SeatedThisStep) return; // bug 271: CTaskSimpleCarDrive::SetPedPosition from the next step
    const sa::Matrix& Car = Vehicle->Physics().matrix;
    // The shuffle runs in the passenger seat (seat 0) while the anim carries the ped across.
    PedPhysics.matrix = sa::PedPositionInCar(Car, Model.FrontSeat, Model.BackSeat, bDriving ? -1 : 0, Model.AnimGroup);
    if (Session.CarTask == ESaCarTask::JumpOut)
    {
        // CTaskSimpleCarJumpOut::SetPedPosition (0x647590): the z FindZCoorForPed finds (the car
        // is CWorld::pIgnoreEntity) pulls the ped up over the rollout's first 0.07 s.
        const sa::AnimBlendAssociation* Roll = sa::RpAnimBlendClumpGetAssociation(PedClump, sa::JumpOutAnim(Session.Door));
        if (Roll)
        {
            sa::Vector3 Found = PedPhysics.matrix.position;
            const std::int32_t Ignored = Collision.ignoreEntity;
            Collision.ignoreEntity = Vehicle->PedWorldEntity;
            sa::FindZCoorForPed(Collision, Found);
            Collision.ignoreEntity = Ignored;
            PedPhysics.matrix.position.z = sa::JumpOutPulledZ(PedPhysics.matrix.position.z, Found.z, Roll->currentTime, 0, 0);
        }
    }
    const float Heading = HeadingOf(Car);
    PedPhysics.currentRotation = Heading;
    PedPlayer.State().currentRotation = Heading;
    PedPlayer.State().aimingRotation = Heading;
    PedHeading = Heading;
    // The step's pose keeps its frames; only the ped's frame moves to the car's new matrix.
    const sa::Vector3& P = PedPhysics.matrix.position;
    PedPoseCurrent.Position = FVector(P.x, P.y, P.z);
    // As SnapshotPed draws a seated driver: the rotation of the ped's matrix (GTA axes).
    const sa::Matrix& M = PedPhysics.matrix;
    FMatrix Axes = FMatrix::Identity;
    const FVector Right(M.right.x, M.right.y, M.right.z), Forward(M.forward.x, M.forward.y, M.forward.z),
        Up(M.up.x, M.up.y, M.up.z);
    Axes.SetAxes(&Right, &Forward, &Up);
    PedPoseCurrent.Rotation = bDriving ? FTransform(Axes).GetRotation() : FQuat(FVector::ZAxisVector, Heading);
}

void ASaBootstrapGameMode::LogDrawnSeat(float Alpha)
{
    const bool bSeatLog = SaRunParam(TEXT("SaSeatLog"));
    static TSaPerRun<double> NextLog;
    if (!bSeatLog || !Vehicle || !VehicleSession || !PlayerInVehicle || VehicleSession->CarTask != ESaCarTask::Driving ||
        Vehicle->Model().IsBike || FPlatformTime::Seconds() < NextLog)
    {
        return;
    }
    NextLog = FPlatformTime::Seconds() + 1.0;
    // The drawn ped (DrawPed) in the frame of the drawn car (DrawVisual): CPed::SetPedPositionInCar
    // puts it at the front seat with x mirrored, whatever the speed.
    const sa::Matrix Car = Vehicle->DrawnMatrix(Alpha);
    const sa::Vector3 Local = sa::TransformPoint(sa::Invert(Car), DrawnPedPosition);
    const sa::Vector3& Seat = Vehicle->Model().FrontSeat;
    const sa::Vector3& V = Vehicle->Physics().moveSpeed;
    UE_LOG(LogSaVehicleGame, Display, TEXT("Seat: speed %.2f m/s, the drawn driver at %.3f, %.3f, %.3f in the drawn car (seat %.3f, %.3f, %.3f)."),
        std::sqrt(V.x * V.x + V.y * V.y + V.z * V.z) * 50.f, Local.x, Local.y, Local.z, -Seat.x, Seat.y, Seat.z);
}

void ASaBootstrapGameMode::LogDrawnLeaveCar(float Alpha)
{
    // -SaLeaveCarLog: every drawn frame from the exit button to CJ standing on foot: the car task,
    // the drawn ped (DrawnPedPosition, also in the drawn car's frame), the car's speed and the
    // clips on the ped's clump with their blend amounts and times (docs/notes/leave-car.ru.md).
    // -SaEnterCarLog: the same lines from the walk's end (the align) until ten frames after CJ
    // sits, for cars and bikes (bugs 271, 272), with the root bone in the drawn car's frame.
    const bool bLog = SaRunParam(TEXT("SaLeaveCarLog"));
    const bool bEnterLog = SaRunParam(TEXT("SaEnterCarLog"));
    if ((!bLog && !bEnterLog) || !Vehicle || !VehicleSession || (Vehicle->Model().IsBike && !bEnterLog))
    {
        return;
    }
    const ESaCarTask Task = VehicleSession->CarTask;
    const bool bEntering = Task == ESaCarTask::Align || Task == ESaCarTask::OpenDoor || Task == ESaCarTask::PickUpBike ||
        Task == ESaCarTask::PullOut || Task == ESaCarTask::GetIn || Task == ESaCarTask::CloseDoor ||
        Task == ESaCarTask::Shuffle || Task == ESaCarTask::WaitPedOutCar;
    const bool bLeaving = bEnterLog ? bEntering : Task == ESaCarTask::WaitToSlowDown || Task == ESaCarTask::GetOut ||
        Task == ESaCarTask::JumpOut || Task == ESaCarTask::RollOut || Task == ESaCarTask::GetUp ||
        Task == ESaCarTask::CloseOutside || (Task == ESaCarTask::Driving && VehicleSession->TryingToExit);
    static TSaPerRun<int32> Trailing;
    if (bLeaving)
    {
        Trailing = bEnterLog ? 120 : 10; // and ten frames after (a few steps after sitting down)
    }
    else if (Trailing <= 0)
    {
        return;
    }
    else
    {
        --Trailing;
    }
    // In the drawn car's frame while seated (DrawnMatrix's quaternion wants an orthonormal matrix,
    // which a tumbling car's interpolation does not always give).
    sa::Vector3 Local{}, RootLocal{};
    if (PlayerInVehicle || bEnterLog)
    {
        const sa::Matrix InvCar = sa::Invert(Vehicle->DrawnMatrix(Alpha));
        Local = sa::TransformPoint(InvCar, DrawnPedPosition);
        RootLocal = sa::TransformPoint(InvCar, DrawnPedRootBone);
    }
    const sa::Vector3& V = Vehicle->Physics().moveSpeed;
    FString Clips;
    for (const sa::AnimBlendAssociation& A : PedClump.associations)
    {
        if (A.blendAmount > 0.f || A.blendDelta > 0.f)
        {
            Clips += FString::Printf(TEXT(" %d:%.3f/%+.0f@%.3f"), A.animId, A.blendAmount, A.blendDelta, A.currentTime);
        }
    }
    UE_LOG(LogSaVehicleGame, Display,
        TEXT("%s car frame: t %.4f alpha %.2f task %d in %d ped %.3f, %.3f, %.3f heading %.3f local %.3f, %.3f, %.3f root %.3f, %.3f, %.3f car %.2f m/s door %.2f clips%s"),
        bEnterLog ? TEXT("Enter") : TEXT("Leave"), FPlatformTime::Seconds(), Alpha, static_cast<int32>(Task), PlayerInVehicle ? 1 : 0,
        DrawnPedPosition.x, DrawnPedPosition.y, DrawnPedPosition.z, PedHeading, Local.x, Local.y, Local.z, RootLocal.x,
        RootLocal.y, RootLocal.z, std::sqrt(V.x * V.x + V.y * V.y) * 50.f, VehicleSession->DoorRatio, *Clips);
}

void ASaBootstrapGameMode::LoadCarRecordings(const FString& ContentRoot)
{
    // CStreaming::LoadCdDirectory registers every carrecNNN.rrr of carrec.img; the converter
    // writes them to content/recordings. They are registered by number (the image's order is
    // not kept by the converter; it only matters for which file an unknown number names).
    // Read once: the scripts' cars may play on it already.
    if (CarRecordings)
    {
        return;
    }
    CarRecordings = MakeUnique<sa::VehicleRecording>();
    CarRecordings->Init();
    CarRecordingFiles.Reset();
    TArray<FString> Names;
    const FString Dir = FPaths::Combine(ContentRoot, TEXT("recordings"));
    IFileManager::Get().FindFiles(Names, *FPaths::Combine(Dir, TEXT("carrec*.rrr")), true, false);
    Names.Sort([](const FString& A, const FString& B) { return FCString::Atoi(*A.Mid(6)) < FCString::Atoi(*B.Mid(6)); });
    for (const FString& Name : Names)
    {
        if (CarRecordings->RegisterRecordingFile(TCHAR_TO_UTF8(*FPaths::GetBaseFilename(Name))) < 0)
        {
            break;
        }
        CarRecordingFiles.Add(FPaths::Combine(Dir, Name));
    }
    UE_LOG(LogSaVehicleGame, Display, TEXT("Car recordings: %d files in %s."), CarRecordings->NumPlayBackFiles(), *Dir);
    FString Test;
    if (FParse::Value(SaCommandLine(), TEXT("SaCarRecording="), Test, false))
    {
        TArray<FString> Parts;
        Test.ParseIntoArray(Parts, TEXT(","));
        TestCarRecording = Parts.IsEmpty() ? -1 : FCString::Atoi(*Parts[0]);
        bTestCarRecordingLooped = Parts.Contains(TEXT("looped"));
        bTestCarRecordingAI = Parts.Contains(TEXT("ai"));
        // REQUEST_CAR_RECORDING, as a mission script does before it waits for the file.
        CarRecordings->RequestRecordingFile(TestCarRecording);
    }
}

void ASaBootstrapGameMode::StepCarRecordings()
{
    // Once a step: from UpdateVehicle with the test car, else from SimulationStep (the scripts'
    // cars, docs/notes/script-entities.ru.md).
    if (!CarRecordings || CarRecordingsStep == SimSteps)
    {
        return;
    }
    CarRecordingsStep = SimSteps;
    // CStreaming: a requested file is read on the next step (the game streams it in some frames
    // later; scripts wait on HAS_CAR_RECORDING_BEEN_LOADED either way).
    for (const int32 Id : CarRecordings->TakeRequests())
    {
        if (CarRecordings->PathAt(Id).loaded || !CarRecordingFiles.IsValidIndex(Id))
        {
            continue;
        }
        TArray<uint8> Bytes;
        if (FFileHelper::LoadFileToArray(Bytes, *CarRecordingFiles[Id]))
        {
            CarRecordings->Load(Id, std::vector<std::uint8_t>(Bytes.GetData(), Bytes.GetData() + Bytes.Num()));
            UE_LOG(LogSaVehicleGame, Display, TEXT("Car recording %d loaded: %d frames, %u ms."), CarRecordings->PathAt(Id).number,
                static_cast<int32>(CarRecordings->PathAt(Id).frames.size()),
                CarRecordings->PathAt(Id).frames.empty() ? 0u : CarRecordings->PathAt(Id).frames.back().time);
        }
    }
    if (!VehicleSession)
    {
        const sa::TimerState& Time = Timer.State();
        CarRecordings->SaveOrRetrieveDataForThisFrame(Time.timeInMilliseconds, Time.pppPreviousTimeInMilliseconds);
        CarRecordings->TakeRemovedModels();
        return;
    }
    sa::VehicleRecordingCar& Car = VehicleSession->RecordingCar;
    Car.renderScorched = (Car.physics->physicalFlags & 0x20000000u) != 0;
    if (TestCarRecording >= 0 && !bTestCarRecordingStarted && CarRecordings->HasRecordingFileBeenLoaded(TestCarRecording))
    {
        bTestCarRecordingStarted = true;
        CarRecordings->StartPlaybackRecordedCar(&Car, TestCarRecording, bTestCarRecordingAI, bTestCarRecordingLooped);
        UE_LOG(LogSaVehicleGame, Display, TEXT("Car recording %d plays on the car (looped %d, AI %d)."), TestCarRecording,
            bTestCarRecordingLooped ? 1 : 0, bTestCarRecordingAI ? 1 : 0);
    }
    const bool Before = Car.recordingId >= 0;
    const sa::TimerState& Time = Timer.State();
    CarRecordings->SaveOrRetrieveDataForThisFrame(Time.timeInMilliseconds, Time.pppPreviousTimeInMilliseconds);
    if (Before && Car.recordingId < 0)
    {
        UE_LOG(LogSaVehicleGame, Display, TEXT("Car recording ended at %.2f, %.2f, %.2f."), Car.physics->matrix.position.x,
            Car.physics->matrix.position.y, Car.physics->matrix.position.z);
    }
    for (const int32 Model : CarRecordings->TakeRemovedModels())
    {
        UE_LOG(LogSaVehicleGame, Display, TEXT("Car recording model %d removed."), Model);
    }
}

void ASaBootstrapGameMode::SyncPedVehicles()
{
    if (!PedPhysicsWorld)
    {
        return;
    }
    // CWorld::Remove of the cars that are gone (traffic removed, actors destroyed): their
    // entities leave the sector lists and wait for the next car.
    for (auto It = PedVehicleEntities.CreateIterator(); It; ++It)
    {
        if (!It.Value().IsValid())
        {
            Collision.RemoveEntity(It.Key());
            // The entity may be taken by another car: the ped no longer ignores it.
            if (PedPhysics.entityIgnoredCollision == It.Key())
            {
                PedPhysics.entityIgnoredCollision = -1;
            }
            FreePedVehicleEntities.Add(It.Key());
            It.RemoveCurrent();
        }
    }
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
        // CWorld::Process runs every ProcessControl (which takes the entity out of its safe
        // position) before the first collision pass: a car that has not stepped yet this frame
        // is not moved back by CPhysical::UnsetIsInSafePosition when another one hits it.
        if (Car->LastStepFrame != Timer.State().frameCounter)
        {
            Car->Physics().entityFlags &= ~sa::VehicleEntityFlag::kIsInSafePosition;
        }
        const sa::VehiclePhysicsState& State = Car->Physics();
        if (Car->PedWorldEntity == INDEX_NONE)
        {
            // CPhysical::Add with the model's CColModel (one per vehicle model, as the model info
            // holds it; MakeAutomobile's suspension lines are in it as SetupSuspensionLines leaves them).
            int32& Model = PedVehicleModels.FindOrAdd(Car->Model().Name, INDEX_NONE);
            if (Model == INDEX_NONE)
            {
                Model = Collision.AddModel(State.collision);
            }
            const sa::CollisionWorld::Building Placed{Model, State.matrix, true};
            if (!FreePedVehicleEntities.IsEmpty())
            {
                Car->PedWorldEntity = FreePedVehicleEntities.Pop();
                Collision.ReplaceVehicle(Car->PedWorldEntity, Placed);
            }
            else
            {
                Car->PedWorldEntity = Collision.AddVehicle(Placed);
            }
            PedVehicleEntities.Add(Car->PedWorldEntity, Car);
            PedPhysicsWorld->SetVehicle(Car->PedWorldEntity, {});
        }
        SyncVehiclePed(Car);
        // CPhysical::RemoveAndAdd after the car's last step, then its CPhysical state.
        Collision.MutableMatrix(Car->PedWorldEntity) = State.matrix;
        Collision.RemoveAndAddVehicle(Car->PedWorldEntity);
        sa::PedPhysicsVehicle& Mirror = PedPhysicsWorld->Vehicle(Car->PedWorldEntity);
        sa::SyncPedPhysicsVehicle(State, Mirror);
        // The host keeps every car at STATUS_PLAYER (docs/notes/vehicle-ingame.ru.md); the peds'
        // collision reads the status the exe would have (the player's mass factor against an
        // abandoned car): the player's car while it is driven, STATUS_ABANDONED once the driver
        // is out (CVehicle::RemoveDriver 0x6D1950) and for a script's parked car (CREATE_CAR),
        // for the traffic STATUS_SIMPLE while CCarCtrl keeps it on rails and STATUS_PHYSICS once
        // it drives with real physics.
        const bool Driven = Car == Vehicle.Get() && PlayerInVehicle;
        const bool Traffic = !ScriptCars.Contains(Car) && Car != Vehicle.Get();
        Mirror.status = Driven ? 0 : Traffic ? (Car->bOnRails ? 2 : 3) : 4;
        Car->GameStatus = Mirror.status;
        Car->bHasDriver = Driven || Traffic;
    }
}

void ASaBootstrapGameMode::ApplyPedVehicles()
{
    if (!PedPhysicsWorld)
    {
        return;
    }
    for (const TPair<int32, TWeakObjectPtr<ASaVehicle>>& Pair : PedVehicleEntities)
    {
        if (ASaVehicle* Car = Pair.Value.Get())
        {
            // The car keeps the host's own status (see SyncPedVehicles).
            const std::uint8_t Status = Car->Physics().status;
            sa::ApplyPedPhysicsVehicle(PedPhysicsWorld->Vehicle(Pair.Key), Car->Physics());
            Car->Physics().status = Status;
        }
    }
    for (const std::int32_t Entity : PedPhysicsWorld->vehiclesToRealPhysics)
    {
        // CCarCtrl::SwitchVehicleToRealPhysics (0x54C91B): a ped ran into a car on rails. The
        // traffic's next step sees the status and takes the car off the rails (UpdateTraffic).
        const TWeakObjectPtr<ASaVehicle>* Found = PedVehicleEntities.Find(Entity);
        if (ASaVehicle* Car = Found ? Found->Get() : nullptr; Car && Car->bOnRails)
        {
            Car->Physics().status = 3;
        }
        UE_LOG(LogSaVehicleGame, Verbose, TEXT("Vehicle entity %d: STATUS_SIMPLE -> STATUS_PHYSICS."), Entity);
    }
    PedPhysicsWorld->vehiclesToRealPhysics.clear();
    for (std::uint8_t I = 0; I < PedPhysics.numEntitiesCollided && I < PedPhysics.collidedEntities.size(); ++I)
    {
        const std::int32_t Hit = PedPhysics.collidedEntities[I];
        if (Hit >= 0 && Collision.KindAt(Hit) == sa::CollisionWorld::EntityKind::Vehicle && !PedVehiclesTouched.Contains(Hit))
        {
            PedVehiclesTouched.Add(Hit);
            const sa::PedPhysicsVehicle& Car = PedPhysicsWorld->Vehicle(Hit);
            UE_LOG(LogSaVehicleGame, Display,
                TEXT("Ped: touched vehicle %d (status %u, speed %.3f %.3f) at %.2f, %.2f, %.2f; standing on %d."), Hit,
                static_cast<unsigned>(Car.status), Car.moveSpeed.x, Car.moveSpeed.y, PedPhysics.matrix.position.x,
                PedPhysics.matrix.position.y, PedPhysics.matrix.position.z, PedPhysics.standingOnEntity);
        }
    }
}
