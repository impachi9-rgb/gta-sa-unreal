// The game mode's route driver (a measurement harness, docs/plan-streaming.ru.md stage 0 item 4,
// docs/notes/streaming.ru.md): -SaDriveRoute=x,y,z;... drives the player's car (-SaVehicle=,
// placed with -SaVehicleAt= at the route's start) along a road route of tools/road_route.py at
// -SaDriveSpeed= m/s (25), with the game's follow camera; tools/run_streaming_routes.ps1 -Routes
// drive-<route> runs it. FSaRouteDriver steers with the analogue pad; its resets are logged.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaDriveRoute, Log, All);

void ASaBootstrapGameMode::InitDriveRoute()
{
    FString Text;
    if (!Vehicle || !FParse::Value(SaCommandLine(), TEXT("SaDriveRoute="), Text, false))
    {
        return;
    }
    DriveRoute = MakeUnique<FSaRouteDriver>();
    if (!DriveRoute->Parse(Text))
    {
        UE_LOG(LogSaDriveRoute, Error, TEXT("-SaDriveRoute: needs at least two points x,y,z;x,y,z."));
        DriveRoute.Reset();
        return;
    }
    FParse::Value(SaCommandLine(), TEXT("SaDriveSpeed="), DriveRoute->Speed);
    PlayerInVehicle = true;
    UE_LOG(LogSaDriveRoute, Display, TEXT("Drive route: %d points, %.0f m at %.1f m/s; the car starts at %.1f, %.1f facing %.1f degrees."),
        DriveRoute->Points.Num(), DriveRoute->Length, DriveRoute->Speed, Vehicle->Physics().matrix.position.x,
        Vehicle->Physics().matrix.position.y, FMath::RadiansToDegrees(DriveRoute->StartHeading()));
}

void ASaBootstrapGameMode::StepDriveRoute(sa::ControllerState& DriverState)
{
    FSaRouteDriver& Driver = *DriveRoute;
    sa::VehiclePhysicsState& State = Vehicle->Physics();
    bool bGround = false;
    if (!Driver.bStarted)
    {
        const sa::Vector3& At = State.matrix.position;
        Collision.FindGroundZFor3DCoord({At.x, At.y, At.z + 5.f}, &bGround);
    }
    const bool bWasStarted = Driver.bStarted;
    const bool bWasFinished = Driver.bFinished;
    FSaRouteDriver::FReset Reset;
    // The step's length in seconds (CTimer::ms_fTimeStep is in 1/50 s).
    const sa::ControllerState Pad = Driver.Step(State, Timer.State().timeStep / 50.f, bGround, Reset);
    const std::int16_t EnterExit = DriverState.buttonTriangle;
    DriverState = Pad;
    DriverState.buttonTriangle = EnterExit;
    if (!bWasStarted && Driver.bStarted)
    {
        UE_LOG(LogSaDriveRoute, Display, TEXT("Drive route starts at %.1f, %.1f, %.1f after %.1f s."), State.matrix.position.x,
            State.matrix.position.y, State.matrix.position.z, ElapsedMilliseconds / 1000.0);
    }
    if (Reset.bWanted)
    {
        // Put back on the route, on the ground, facing along it, rolling at half the target speed.
        bool bFound = false;
        const float Ground = Collision.FindGroundZFor3DCoord({Reset.Position.x, Reset.Position.y, Reset.Position.z + 5.f}, &bFound);
        const sa::Vector3 Forward{-std::sin(Reset.Heading), std::cos(Reset.Heading), 0.f};
        State.matrix.forward = Forward;
        State.matrix.up = {0.f, 0.f, 1.f};
        State.matrix.right = {Forward.y, -Forward.x, 0.f};
        State.matrix.position = {Reset.Position.x, Reset.Position.y, (bFound ? Ground : Reset.Position.z) - State.collision.boxMin.z};
        const float Rolling = Driver.Speed * 0.5f / 50.f;
        State.moveSpeed = {Forward.x * Rolling, Forward.y * Rolling, 0.f};
        State.turnSpeed = {};
        Vehicle->UpdateVisual();
        UE_LOG(LogSaDriveRoute, Warning, TEXT("Drive route: reset %d at %.0f of %.0f m (%.1f, %.1f): the car stood still or left the route."),
            Driver.Resets, Driver.Travel, Driver.Length, Reset.Position.x, Reset.Position.y);
    }
    if (Driver.bStarted && !Driver.bFinished && Driver.DrivenSeconds >= Driver.NextLogSeconds)
    {
        Driver.NextLogSeconds += 10.0;
        UE_LOG(LogSaDriveRoute, Display, TEXT("Drive route: %.0f s, %.0f of %.0f m, %.1f m/s now, %d resets."), Driver.DrivenSeconds,
            Driver.Travel, Driver.Length, FMath::Sqrt(State.moveSpeed.x * State.moveSpeed.x + State.moveSpeed.y * State.moveSpeed.y) * 50.f,
            Driver.Resets);
    }
    if (!bWasFinished && Driver.bFinished)
    {
        UE_LOG(LogSaDriveRoute, Display, TEXT("Drive route finished: %.0f m in %.1f s (%.1f m/s), %d resets."), Driver.Length,
            Driver.DrivenSeconds, Driver.DrivenSeconds > 0.f ? Driver.Length / Driver.DrivenSeconds : 0.f, Driver.Resets);
        // The smoke summary (and the CSV capture) end two seconds later.
        const float EndSeconds = static_cast<float>(ElapsedMilliseconds / 1000.0) + 2.f;
        SmokeSeconds = SmokeSeconds > 0.f ? FMath::Min(SmokeSeconds, EndSeconds) : EndSeconds;
    }
}
