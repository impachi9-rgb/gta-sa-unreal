// CTheScripts::StuckCars (CStuckCarCheck) for the mission scripts. The core keeps the 16 entries
// in ScriptVm::stuckCars (StuckCarCheck.h, proven by tests/stuck_car_comparison.cpp): the
// commands 0x03CC/0x03CD/0x03CE/0x06FC/0x072F fill and read them, CTheScripts::Process (0x46A000)
// runs CStuckCarCheck::Process (0x465680). This file is the world the core asks (ADR 0217): the
// script cars, their drivers and autopilot nodes, CUpsideDownCarCheck::IsCarUpsideDown, the drawn
// camera's frustum (TheCamera.IsSphereVisible), CWorld::FindMissionEntitiesIntersectingCube over
// the script cars, peds and objects, ThePaths and CCarCtrl::SetCoordsOfScriptCar.
// docs/notes/stuck-car-check.ru.md.
//
// -SaStuckCarAt=ms:x,y,heading[,warp] (a check, not in the executable) makes a mission GREENWOO
// with a random driver at that CTimer time and adds it to the check as ADD_STUCK_CAR_CHECK (2 m,
// 2000 ms) does, or as ADD_STUCK_CAR_CHECK_WITH_WARP (stuck flag, 3 nodes) with ",warp"; what
// IS_CAR_STUCK answers is logged when it changes.
#include "SaScriptStuckCars.h"

#include "SaBootstrapGameMode.h"
#include "SaBootstrapUpsideDownCars.h"
#include "SaCameraView.h"
#include "SaScenarioSequence.h"
#include "SaScriptEntities.h"
#include "SaScriptWorld.h"
#include "SaVehicle.h"

#include "PathFind.h"
#include "PedPhysicsWorld.h"
#include "ScriptVm.h"
#include "WorldRenderer.h"

#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaStuckCars, Log, All);

namespace
{
// CNodeAddress as the core's uint32 node: area in the high half, node in the low half.
std::uint32_t PackNode(const sa::PathNodeAddress& Address)
{
    return (static_cast<std::uint32_t>(Address.area) << 16) | Address.node;
}

sa::PathNodeAddress UnpackNode(std::uint32_t Node)
{
    return {static_cast<std::uint16_t>(Node >> 16), static_cast<std::uint16_t>(Node & 0xFFFFu)};
}
} // namespace

FSaScriptWorld::FStuckCars::FStuckCars(FSaScriptWorld& InWorld) : World(InWorld) {}

void FSaScriptWorld::FStuckCars::LogOnce(const TCHAR* What)
{
    if (!Logged.Contains(What))
    {
        Logged.Add(What);
        UE_LOG(LogSaStuckCars, Display, TEXT("Stuck cars: %s (logged once)."), What);
    }
}

sa::StuckCarVehicle* FSaScriptWorld::FStuckCars::ResolveVehicle(std::int32_t Handle)
{
    // CPools::GetVehiclePool().GetAt: the script handle's car, or none.
    const FScriptEntities::FCar* Found = World.Entities->Cars.Find(Handle);
    if (Found == nullptr)
    {
        return nullptr;
    }
    CurrentHandle = Handle;
    Current = {};
    Current.position = Found->Actor ? Found->Actor->Physics().matrix.position : Found->Position;
    // CVehicle::pDriver: a script ped sitting in the driver's seat, or the player driving it.
    bool Driver = World.Mode.PlayerInVehicle && Found->Actor && World.Mode.Vehicle.Get() == Found->Actor;
    for (const TPair<std::int32_t, FScriptEntities::FPed>& Pair : World.Entities->Peds)
    {
        Driver |= Pair.Value.Alive && Pair.Value.Car == Handle && Pair.Value.Seat == -1;
    }
    Current.hasDriver = Driver;
    // CPhysical::bIsInWater (m_nPhysicalFlags bit 8).
    Current.inWater = Found->Actor && (Found->Actor->Physics().physicalFlags & sa::VehiclePhysicalFlag::kSubmergedInWater) != 0;
    // CAutoPilot::OldNode / NewNode (+0x390 / +0x394).
    Current.oldNode = PackNode(Found->Pilot.currentNode);
    Current.newNode = PackNode(Found->Pilot.nextNode);
    return &Current;
}

bool FSaScriptWorld::FStuckCars::IsUpsideDown(sa::StuckCarVehicle&)
{
    // CUpsideDownCarCheck::IsCarUpsideDown(CVehicle*) (0x463830), the same test as UpdateTimers'.
    return SaScriptCarUpsideDown(*World.Entities, CurrentHandle).value_or(false);
}

bool FSaScriptWorld::FStuckCars::CameraSees(const sa::Vector3& Centre, float Radius)
{
    sa::CameraFrustum Frustum;
    float Fov = 70.f;
    if (!SaCameraView(World.Mode.GetWorld(), World.Mode.DrawnCameraPosition, World.Mode.DrawnCameraForward,
            World.Mode.DrawnCameraUp, Frustum, Fov))
    {
        // No camera (an off-screen run before the first frame): counted as seen, so nothing warps
        // in front of a camera the host could not ask.
        LogOnce(TEXT("no drawn camera to test a sphere against: counted as visible"));
        return true;
    }
    return Frustum.IsSphereVisible(Centre, Radius);
}

bool FSaScriptWorld::FStuckCars::IsVehicleVisible(sa::StuckCarVehicle&)
{
    // TheCamera.IsSphereVisible(GetBoundCentre(), GetBoundRadius()).
    const FScriptEntities::FCar* Found = World.Entities->Cars.Find(CurrentHandle);
    if (Found == nullptr || Found->Actor == nullptr)
    {
        LogOnce(TEXT("a checked car without a vehicle of its own: its bounding sphere is a 0 m sphere at its position"));
        return CameraSees(Current.position, 0.f);
    }
    const sa::VehiclePhysicsState& State = Found->Actor->Physics();
    return CameraSees(sa::TransformPoint(State.matrix, State.collision.sphereCentre), State.collision.sphereRadius);
}

bool FSaScriptWorld::FStuckCars::MirrorActive() const
{
    // CCamera::m_bMirrorActive: the host draws no mirror.
    return false;
}

bool FSaScriptWorld::FStuckCars::IsSphereVisible(const sa::Vector3& Position, float Radius, bool bMirror)
{
    if (bMirror)
    {
        return false; // MirrorActive is false: never asked
    }
    return CameraSees(Position, Radius);
}

std::int16_t FSaScriptWorld::FStuckCars::MissionEntitiesInCube(const sa::Vector3& Minimum, const sa::Vector3& Maximum)
{
    // CWorld::FindMissionEntitiesIntersectingCube (vehicles, peds and objects, at most 2): a
    // mission entity counts when its position widened by its bound radius meets the cube
    // (FindMissionEntitiesIntersectingCubeSectorList, every sector list the cube touches).
    std::int16_t Count = 0;
    const auto Add = [&](const sa::Vector3& P, float R) {
        if (Count < 2 && P.x + R >= Minimum.x && P.x - R <= Maximum.x && P.y + R >= Minimum.y && P.y - R <= Maximum.y &&
            P.z + R >= Minimum.z && P.z - R <= Maximum.z)
        {
            ++Count;
        }
    };
    for (const TPair<std::int32_t, FScriptEntities::FCar>& Pair : World.Entities->Cars)
    {
        // MISSION_VEHICLE: CleanUpThisVehicle made a released car random (bug 270).
        if (Pair.Value.Released)
        {
            continue;
        }
        if (Pair.Value.Actor)
        {
            const sa::VehiclePhysicsState& State = Pair.Value.Actor->Physics();
            Add(State.matrix.position, State.collision.sphereRadius);
        }
        else
        {
            Add(Pair.Value.Position, 0.f);
        }
    }
    // MISSION_CHAR on foot: a ped in a car is in no sector list.
    static const sa::ColModel PedCol = sa::PedPhysicsWorld::MakePedColModel();
    for (const TPair<std::int32_t, FScriptEntities::FPed>& Pair : World.Entities->Peds)
    {
        if (Pair.Value.Car < 0)
        {
            Add(Pair.Value.Position, PedCol.sphereRadius);
        }
    }
    // MISSION_OBJECT: CREATE_OBJECT's objects. Their collision is not loaded by the host: a 0 m
    // radius at the position.
    if (World.Mode.ScriptObjectState)
    {
        for (const TPair<int32, FSaScriptObjectState::FObject>& Pair : World.Mode.ScriptObjectState->Objects)
        {
            Add(Pair.Value.Matrix.position, 0.f);
        }
    }
    return Count;
}

const sa::PathFind* FSaScriptWorld::FStuckCars::Paths()
{
    if (!World.Mode.Streamed)
    {
        LogOnce(TEXT("no streamed world's paths: no node to warp a car to"));
        return nullptr;
    }
    return &World.Mode.Streamed->Paths;
}

sa::StuckCarPlacement FSaScriptWorld::FStuckCars::BetweenNodes(std::uint32_t OldNode, std::uint32_t NewNode)
{
    // ThePaths.FindNodeCoorsForScript(OldNode, NewNode, &heading, &found).
    const sa::PathFind* P = Paths();
    if (P == nullptr)
    {
        return {};
    }
    const sa::PathScriptResult R = P->FindNodeCoorsForScript(UnpackNode(OldNode), UnpackNode(NewNode));
    return {R.position, R.heading, R.found};
}

std::uint32_t FSaScriptWorld::FStuckCars::NthClosestNode(const sa::Vector3& Position, std::uint8_t Index)
{
    // FindNthNodeClosestToCoors(position, car nodes, PF_HUGE_DIST (0x497423FE), false, true, n,
    // false, false, NULL): switched-off nodes too, not only unmarked ones, not boats.
    if (!World.Mode.Streamed)
    {
        LogOnce(TEXT("no streamed world's paths: no node to warp a car to"));
        return 0xFFFFFFFFu;
    }
    sa::PathClosestOptions Options;
    Options.type = sa::PathType::Vehicle;
    Options.maxDistance = 999999.875f;
    Options.avoidSwitchedOff = false;
    Options.skipMarked = false;
    Options.boatsOnly = false;
    return PackNode(World.Mode.Streamed->Paths.FindNthNodeClosestToCoors(Position, Options, Index));
}

sa::StuckCarPlacement FSaScriptWorld::FStuckCars::NodeCoordinates(std::uint32_t Node)
{
    // ThePaths.FindNodeCoorsForScript(node, &found).
    const sa::PathFind* P = Paths();
    if (P == nullptr)
    {
        return {};
    }
    const sa::PathScriptResult R = P->FindNodeCoorsForScript(UnpackNode(Node));
    return {R.position, R.heading, R.found};
}

float FSaScriptWorld::FStuckCars::NodeHeading(std::uint32_t Node)
{
    const sa::PathFind* P = Paths();
    return P ? P->FindNodeOrientationForCarPlacement(UnpackNode(Node)) : 0.f;
}

void FSaScriptWorld::FStuckCars::SetCoordinates(sa::StuckCarVehicle& Vehicle, const sa::Vector3& Position)
{
    // CCarCtrl::SetCoordsOfScriptCar(car, x, y, z, true, true) (0x4342A0): the stuck flag of the
    // car is cleared (CStuckCarCheck::ClearStuckFlagForCar) before the car moves; the orientation
    // is cleared and the heading set right after by SetHeading.
    if (World.LaunchVm)
    {
        World.LaunchVm->stuckCars.ClearStuckFlagForCar(CurrentHandle);
    }
    World.Interfaces().vehicles->SetCoordinates(CurrentHandle, {Position.x, Position.y, Position.z});
    const FScriptEntities::FCar* Found = World.Entities->Cars.Find(CurrentHandle);
    Vehicle.position = Found && Found->Actor ? Found->Actor->Physics().matrix.position : Position;
    UE_LOG(LogSaStuckCars, Display, TEXT("Stuck cars: car %d warped to %.1f, %.1f, %.1f."), CurrentHandle, Vehicle.position.x,
        Vehicle.position.y, Vehicle.position.z);
}

void FSaScriptWorld::FStuckCars::SetHeading(sa::StuckCarVehicle&, float Radians)
{
    // CPlaceable::SetHeading: the script car's heading is kept in degrees.
    World.Interfaces().vehicles->SetHeading(CurrentHandle, FMath::RadiansToDegrees(Radians));
}

void FSaScriptWorld::StepStuckCars()
{
    sa::scm::ScriptVm* Vm = LaunchVm;
    if (Vm == nullptr)
    {
        return;
    }
    if (!bStuckTestParsed)
    {
        bStuckTestParsed = true;
        FString Option, At, Where;
        TArray<FString> Parts;
        if (FParse::Value(SaCommandLine(), TEXT("SaStuckCarAt="), Option, false) && Option.Split(TEXT(":"), &At, &Where) &&
            Where.ParseIntoArray(Parts, TEXT(",")) >= 3)
        {
            bStuckTestDone = false;
            StuckTestAt = static_cast<uint32>(FCString::Atoi(*At));
            StuckTestPosition = {FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), -100.f};
            StuckTestHeading = FCString::Atof(*Parts[2]);
            bStuckTestWarp = Parts.Num() >= 4 && Parts[3] == TEXT("warp");
        }
    }
    if (!bStuckTestDone && Mode.Timer.State().timeInMilliseconds >= StuckTestAt)
    {
        bStuckTestDone = true;
        constexpr int CarModel = 492; // GREENWOO, by number as main.scm passes it
        const sa::scm::ScriptWorld Ifs = Interfaces();
        const std::int32_t Car = Ifs.vehicles->Create(CarModel, {StuckTestPosition.x, StuckTestPosition.y, StuckTestPosition.z}, true);
        Ifs.vehicles->SetHeading(Car, StuckTestHeading);
        const std::int32_t Driver = Ifs.peds->CreateRandomAsDriver(Car, true);
        // ADD_STUCK_CAR_CHECK car 2.0 2000 (0x03CC) or ADD_STUCK_CAR_CHECK_WITH_WARP car 2.0 2000
        // 1 0 0 3 (0x072F), as the commands call AddCarToCheck.
        if (sa::StuckCarServices* Services = Ifs.vehicles->StuckCarWorld())
        {
            Vm->stuckCars.AddCarToCheck(Car, 2.f, 2000, bStuckTestWarp, bStuckTestWarp, false, false,
                bStuckTestWarp ? std::int8_t{3} : std::int8_t{0}, Mode.Timer.State().timeInMilliseconds, *Services);
        }
        UE_LOG(LogSaStuckCars, Display, TEXT("Stuck cars: -SaStuckCarAt: car %d with driver %d at %.1f, %.1f, %s (%s)."), Car,
            Driver, StuckTestPosition.x, StuckTestPosition.y,
            Vm->stuckCars.IsCarInStuckCarArray(Car) ? TEXT("added to the check") : TEXT("not added"),
            bStuckTestWarp ? TEXT("warp when stuck") : TEXT("no warp"));
    }
    // What IS_CAR_STUCK would answer for each checked car: logged when it changes.
    for (int32 Slot = 0; Slot < sa::StuckCarCheck::kCapacity; ++Slot)
    {
        const sa::StuckCarCheck::Entry& Entry = Vm->stuckCars.At(Slot);
        FStuckSlot& Seen = StuckSeen[Slot];
        if (Entry.handle != Seen.Handle)
        {
            if (Entry.handle >= 0)
            {
                UE_LOG(LogSaStuckCars, Display, TEXT("Stuck cars: slot %d checks car %d (%.1f m, %u ms)."), Slot, Entry.handle,
                    Entry.radius, Entry.checkTime);
            }
            else
            {
                UE_LOG(LogSaStuckCars, Display, TEXT("Stuck cars: slot %d: car %d left the check."), Slot, Seen.Handle);
            }
            Seen.Handle = Entry.handle;
            Seen.bStuck = false;
        }
        if (Entry.handle >= 0 && Entry.stuck != Seen.bStuck)
        {
            Seen.bStuck = Entry.stuck;
            UE_LOG(LogSaStuckCars, Display, TEXT("Stuck cars: car %d %s."), Entry.handle,
                Entry.stuck ? TEXT("is stuck") : TEXT("is moving again"));
        }
    }
}
