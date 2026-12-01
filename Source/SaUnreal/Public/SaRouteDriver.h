#pragma once

#include "CoreMinimal.h"

#include "PlayerControl.h"
#include "VehiclePhysics.h"

// A test harness, not the game (docs/plan-streaming.ru.md stage 0, item 4): drives the player's
// car along a road route (-SaDriveRoute=x,y,z;x,y,z;... from tools/road_route.py) with the
// analogue pad, as a player with a gamepad would, so that the streaming measurement sees the real
// car, its speed and the follow camera (CCam::Process_FollowCar: distance and FOV change with the
// speed) instead of the -SaFlythrough camera.
//
// Steering: towards a point a speed-dependent distance ahead on the route (pure pursuit), the
// left stick proportional to the angle. Speed: the accelerate and brake buttons proportional to
// the gap to the target speed, which drops before bends (the heading change over the next 40 m).
// When the car stands still for 3 s or leaves the route by more than 12 m (a crash, a car in the
// way), it is put back on the route 10 m further on, facing along it, at half the target speed:
// that is counted and logged, never hidden.
struct FSaRouteDriver
{
    TArray<sa::Vector3> Points;
    TArray<float> Along;     // metres along the route at each point (2D)
    float Speed{25.f};       // target m/s on the straight
    float Travel{};          // metres along the route reached (the projection, never backwards)
    float Length{};          // the route's length, metres
    int32 Leg{};             // the segment the car is on
    float StandSeconds{};    // since the car last moved faster than 1.5 m/s
    float DrivenSeconds{};
    float SettleSeconds{};   // standing still on the ground before the start
    int32 Resets{};
    bool bStarted{};
    bool bFinished{};
    double NextLogSeconds{10.0};

    // Parses "x,y,z;x,y,z;..." (GTA metres); false when fewer than two points.
    bool Parse(const FString& Text);
    // The heading (radians, GTA: forward = (-sin, cos)) of the route at its start.
    float StartHeading() const;

    struct FReset
    {
        bool bWanted{};
        sa::Vector3 Position;
        float Heading{};
    };
    // One game step of StepSeconds: the pad state for the driver. Before the start (bGround false:
    // no collision under the car yet) and after the end the car is held with the brake.
    sa::ControllerState Step(const sa::VehiclePhysicsState& Car, float StepSeconds, bool bGround, FReset& OutReset);

private:
    // The point and the route direction (unit, 2D) Distance metres along the route.
    sa::Vector3 PointAt(float Distance, sa::Vector3* Direction = nullptr) const;
    void Project(const sa::Vector3& At, float& OutTravel, float& OutOffset);
};
