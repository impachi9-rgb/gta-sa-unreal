#pragma once

// CTheScripts::StuckCars' world in the host (SaScriptStuckCars.cpp): the StuckCarServices the
// core's CStuckCarCheck asks about the script cars, the camera and the paths.
#include "CoreMinimal.h"
#include "SaScriptWorld.h"

#include "PathFind.h"
#include "StuckCarCheck.h"

class FSaScriptWorld::FStuckCars final : public sa::StuckCarServices
{
public:
    explicit FStuckCars(FSaScriptWorld& InWorld);

    sa::StuckCarVehicle* ResolveVehicle(std::int32_t Handle) override;
    bool IsUpsideDown(sa::StuckCarVehicle& Vehicle) override;
    bool IsVehicleVisible(sa::StuckCarVehicle& Vehicle) override;
    bool MirrorActive() const override;
    bool IsSphereVisible(const sa::Vector3& Position, float Radius, bool bMirror) override;
    std::int16_t MissionEntitiesInCube(const sa::Vector3& Minimum, const sa::Vector3& Maximum) override;
    sa::StuckCarPlacement BetweenNodes(std::uint32_t OldNode, std::uint32_t NewNode) override;
    std::uint32_t NthClosestNode(const sa::Vector3& Position, std::uint8_t Index) override;
    sa::StuckCarPlacement NodeCoordinates(std::uint32_t Node) override;
    float NodeHeading(std::uint32_t Node) override;
    void SetCoordinates(sa::StuckCarVehicle& Vehicle, const sa::Vector3& Position) override;
    void SetHeading(sa::StuckCarVehicle& Vehicle, float Radians) override;

private:
    bool CameraSees(const sa::Vector3& Centre, float Radius);
    const sa::PathFind* Paths();
    void LogOnce(const TCHAR* What);

    FSaScriptWorld& World;
    // The vehicle ResolveVehicle answered last: Process asks about one entry at a time.
    sa::StuckCarVehicle Current;
    std::int32_t CurrentHandle{-1};
    TSet<FString> Logged;
};
