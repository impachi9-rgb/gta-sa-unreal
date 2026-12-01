#include "SaRouteDriver.h"

#include <cmath>

namespace
{
float Length2D(float X, float Y)
{
    return std::sqrt(X * X + Y * Y);
}
}

bool FSaRouteDriver::Parse(const FString& Text)
{
    Points.Reset();
    Along.Reset();
    TArray<FString> Items;
    Text.ParseIntoArray(Items, TEXT(";"));
    for (const FString& Item : Items)
    {
        TArray<FString> Parts;
        Item.ParseIntoArray(Parts, TEXT(","));
        if (Parts.Num() >= 3)
        {
            Points.Add({FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2])});
        }
    }
    float Total = 0.f;
    for (int32 Index = 0; Index < Points.Num(); ++Index)
    {
        if (Index > 0)
        {
            Total += Length2D(Points[Index].x - Points[Index - 1].x, Points[Index].y - Points[Index - 1].y);
        }
        Along.Add(Total);
    }
    Length = Total;
    return Points.Num() >= 2 && Length > 1.f;
}

float FSaRouteDriver::StartHeading() const
{
    sa::Vector3 Direction;
    PointAt(0.f, &Direction);
    return std::atan2(-Direction.x, Direction.y);
}

sa::Vector3 FSaRouteDriver::PointAt(float Distance, sa::Vector3* Direction) const
{
    Distance = FMath::Clamp(Distance, 0.f, Length);
    int32 Index = 0;
    while (Index + 2 < Points.Num() && Along[Index + 1] < Distance)
    {
        ++Index;
    }
    const sa::Vector3& A = Points[Index];
    const sa::Vector3& B = Points[Index + 1];
    const float Segment = FMath::Max(Along[Index + 1] - Along[Index], 0.001f);
    const float U = FMath::Clamp((Distance - Along[Index]) / Segment, 0.f, 1.f);
    if (Direction)
    {
        *Direction = {(B.x - A.x) / Segment, (B.y - A.y) / Segment, 0.f};
    }
    return {A.x + (B.x - A.x) * U, A.y + (B.y - A.y) * U, A.z + (B.z - A.z) * U};
}

void FSaRouteDriver::Project(const sa::Vector3& At, float& OutTravel, float& OutOffset)
{
    OutOffset = 1.0e9f;
    OutTravel = Travel;
    const int32 Last = FMath::Min(Leg + 6, Points.Num() - 2);
    for (int32 Index = Leg; Index <= Last; ++Index)
    {
        const sa::Vector3& A = Points[Index];
        const sa::Vector3& B = Points[Index + 1];
        const float Dx = B.x - A.x, Dy = B.y - A.y;
        const float Segment2 = FMath::Max(Dx * Dx + Dy * Dy, 0.0001f);
        const float U = FMath::Clamp(((At.x - A.x) * Dx + (At.y - A.y) * Dy) / Segment2, 0.f, 1.f);
        const float Offset = Length2D(A.x + Dx * U - At.x, A.y + Dy * U - At.y);
        if (Offset < OutOffset)
        {
            OutOffset = Offset;
            OutTravel = Along[Index] + (Along[Index + 1] - Along[Index]) * U;
            Leg = Index;
        }
    }
}

sa::ControllerState FSaRouteDriver::Step(const sa::VehiclePhysicsState& Car, float StepSeconds, bool bGround, FReset& OutReset)
{
    OutReset = {};
    sa::ControllerState Pad;
    if (!bStarted)
    {
        // One second standing on the ground (the suspension settles), held by the handbrake: the
        // brake button reverses a standing car.
        SettleSeconds += bGround ? StepSeconds : 0.f;
        bStarted = SettleSeconds >= 1.f;
        Pad.rightShoulder1 = 255;
        return Pad;
    }
    if (bFinished)
    {
        Pad.rightShoulder1 = 255;
        return Pad;
    }
    DrivenSeconds += StepSeconds;
    const sa::Vector3& Position = Car.matrix.position;
    const float Speed2D = Length2D(Car.moveSpeed.x, Car.moveSpeed.y) * 50.f; // m_vecMoveSpeed: metres per 1/50 s
    float Projected = 0.f, Offset = 0.f;
    Project(Position, Projected, Offset);
    Travel = FMath::Max(Travel, Projected);
    if (Travel >= Length - 8.f)
    {
        bFinished = true;
        Pad.rightShoulder1 = 255;
        return Pad;
    }
    StandSeconds = Speed2D < 1.5f ? StandSeconds + StepSeconds : 0.f;
    if (StandSeconds > 3.f || Offset > 12.f)
    {
        sa::Vector3 Direction;
        Travel = FMath::Min(Travel + 10.f, Length - 9.f);
        OutReset.bWanted = true;
        OutReset.Position = PointAt(Travel, &Direction);
        OutReset.Heading = std::atan2(-Direction.x, Direction.y);
        StandSeconds = 0.f;
        ++Resets;
        return Pad;
    }
    // Pure pursuit: aim at a point ahead on the route.
    const float Ahead = FMath::Clamp(Speed2D * 0.7f, 7.f, 30.f);
    const sa::Vector3 Target = PointAt(Travel + Ahead);
    float Dx = Target.x - Position.x, Dy = Target.y - Position.y;
    const float Distance = FMath::Max(Length2D(Dx, Dy), 0.01f);
    Dx /= Distance;
    Dy /= Distance;
    float Fx = Car.matrix.forward.x, Fy = Car.matrix.forward.y;
    const float ForwardLength = FMath::Max(Length2D(Fx, Fy), 0.01f);
    Fx /= ForwardLength;
    Fy /= ForwardLength;
    // Positive: the target is to the left (counter-clockwise); the stick's left is negative.
    const float Angle = std::atan2(Fx * Dy - Fy * Dx, Fx * Dx + Fy * Dy);
    const float Gain = 420.f / (1.f + Speed2D / 20.f);
    Pad.leftStickX = static_cast<std::int16_t>(FMath::Clamp(-Angle * Gain, -128.f, 128.f));
    // Slower before bends: the heading change over the next 40 m (more at speed).
    sa::Vector3 Here, There;
    PointAt(Travel, &Here);
    PointAt(Travel + FMath::Max(40.f, Speed2D * 2.f), &There);
    const float Bend = FMath::Abs(std::atan2(Here.x * There.y - Here.y * There.x, Here.x * There.x + Here.y * There.y));
    float Wanted = Speed * FMath::Clamp(1.f - Bend / 1.6f, 0.3f, 1.f);
    if (FMath::Abs(Angle) > 0.5f)
    {
        Wanted = FMath::Min(Wanted, 8.f);
    }
    const float Gap = Wanted - Speed2D;
    if (Gap > 0.f)
    {
        Pad.buttonCross = static_cast<std::int16_t>(FMath::Clamp(Gap * 40.f, 0.f, 255.f));
    }
    else if (Gap < -2.f)
    {
        Pad.buttonSquare = static_cast<std::int16_t>(FMath::Clamp(-Gap * 40.f, 0.f, 255.f));
    }
    return Pad;
}
