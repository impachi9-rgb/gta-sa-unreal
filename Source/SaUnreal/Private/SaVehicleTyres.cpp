// A vehicle's tyres: the wheel spheres a shot's line is tested against and CAutomobile::BurstTyre
// (sa CarTyres.h, docs/notes/car-tyres.ru.md).
#include "SaVehicle.h"
#include "SaScenarioSequence.h"

#include "BmxLifecycle.h"
#include "CarTyres.h"
#include "Weather.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaVehicleTyres, Log, All);

bool ASaVehicle::WheelColModel(sa::ColModel& Out) const
{
    if (State.kind == sa::VehicleKind::Bmx)
    {
        return sa::SetUpBmxWheelColModel();
    }
    // CVehicle::SetUpWheelColModel answers false for every class but CAutomobile, CBike and
    // CMonsterTruck; the bike's (0x6B67E0) and the monster truck's (0x6C7D20) are not ported.
    // CPlane's (0x6C9140) and CHeli's (0x6C4320) overrides answer false.
    if (State.kind == sa::VehicleKind::Plane)
    {
        return sa::plane::SetUpWheelColModel();
    }
    if (State.kind == sa::VehicleKind::Heli)
    {
        return sa::heli::SetUpWheelColModel();
    }
    if (State.kind != sa::VehicleKind::Automobile || VehicleModel->Boat || VehicleModel->Train)
    {
        return false;
    }
    // The wheel frames as CAutomobile::PreRender left them (UpdateWheelMatrix): the dummy's x and
    // y, z the wheel's height; the middle wheels take the rear wheel of their side (0x6AAB34).
    const std::array<sa::Vector3, 4>& Dummy = VehicleModel->Setup.wheelPositions; // lf, lr, rf, rr
    const auto At = [&](int32 Index, const sa::Vector3& Frame)
    {
        return sa::Vector3{Frame.x, Frame.y, State.wheelPosition[static_cast<std::size_t>(Index)]};
    };
    sa::WheelColSetup Setup;
    Setup.modelId = State.modelId;
    Setup.leftFront = At(0, Dummy[0]);
    Setup.leftBack = At(1, Dummy[1]);
    Setup.rightFront = At(2, Dummy[2]);
    Setup.rightBack = At(3, Dummy[3]);
    Setup.hasMiddle = VehicleModel->bMiddleWheels;
    Setup.leftMiddle = At(1, VehicleModel->WheelLeftMiddle);
    Setup.rightMiddle = At(3, VehicleModel->WheelRightMiddle);
    Setup.wheelSizeFront = State.wheelSizeFront;
    Setup.wheelSizeRear = State.wheelSizeRear;
    return sa::SetUpWheelColModel(State.collisionWithoutLines, Setup, Out);
}

sa::TyreBurst ASaVehicle::BurstTyre(uint8 Piece, bool bPhysicalEffect, sa::CrtRandom& Random)
{
    // CPlane::BurstTyre (0x6C9150) and CHeli::BurstTyre (0x6C4330): no tyre bursts.
    if (State.kind == sa::VehicleKind::Plane)
    {
        sa::TyreBurst None;
        None.burst = sa::plane::BurstTyre();
        return None;
    }
    if (State.kind == sa::VehicleKind::Heli)
    {
        sa::TyreBurst None;
        None.burst = sa::heli::BurstTyre();
        return None;
    }
    if (State.kind == sa::VehicleKind::Bmx)
    {
        sa::TyreBurst Result;
        Result.burst = sa::BurstBmxTyre(Piece, bPhysicalEffect);
        return Result;
    }
    if (State.kind != sa::VehicleKind::Automobile)
    {
        // CBike::BurstTyre (0x6BEB20) is not ported.
        static TSaPerRun<bool> bLogged;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogSaVehicleTyres, Warning, TEXT("Tyres: BurstTyre of a vehicle that is no automobile (%s) is not ported."),
                *VehicleModel->Name);
        }
        return {};
    }
    const sa::TyreBurst Result = sa::BurstTyre(State, Piece, bPhysicalEffect, Random);
    if (!Result.burst)
    {
        static TSaPerRun<bool> bLoggedKept;
        if (!bLoggedKept)
        {
            bLoggedKept = true;
            UE_LOG(LogSaVehicleTyres, Display, TEXT("Tyres: %s piece %d did not burst; model %d, flags %08x/%08x, wheels %d %d %d %d."),
                *VehicleModel->Name, Piece, State.modelId, State.vehicleFlags, State.physicalFlags, State.wheelStatus[0],
                State.wheelStatus[1], State.wheelStatus[2], State.wheelStatus[3]);
        }
        return Result;
    }
    if (Result.switchToRealPhysics)
    {
        // STATUS_SIMPLE to STATUS_PHYSICS, which the host's cars keep as status 0
        // (docs/notes/vehicle-ingame.ru.md); the traffic step then switches the pilot.
        State.status = 0;
    }
    UE_LOG(LogSaVehicleTyres, Display, TEXT("Tyres: %s piece %d burst wheel %d%s; wheels %d %d %d %d."), *VehicleModel->Name,
        Piece, Result.wheel, Result.switchToRealPhysics ? TEXT(", off the rails") : TEXT(""), State.wheelStatus[0],
        State.wheelStatus[1], State.wheelStatus[2], State.wheelStatus[3]);
    return Result;
}
