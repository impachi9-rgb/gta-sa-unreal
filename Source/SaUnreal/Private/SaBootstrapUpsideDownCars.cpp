// CTheScripts::UpsideDownCars (CUpsideDownCarCheck) for the mission scripts. The core keeps the
// six slots in ScriptVm::upsideDownCars: ADD/REMOVE_UPSIDEDOWN_CAR_CHECK (0x0190/0x0191) fill
// them, CTheScripts::Process (0x46A000) runs UpdateTimers (0x4655E0) first and
// IS_CAR_STUCK_ON_ROOF (0x018F) is true once a car has spent more than 2000 ms on its roof
// (VehicleCheckTransmission.h, proven by tests/vehicle_check_transmission_comparison.cpp). This
// file answers UpdateTimers' question from the script car's vehicle: the base type, up.z, the
// wheels on the ground and CVehicle::CanPedStepOutCar(false) (CarLineUp.h IsCarUpsideDown,
// VehicleOccupantShot.h CanPedStepOutCar). docs/notes/core-host-usage.ru.md.
//
// -SaNoUpsideDownCarCheck answers "upright" for every script car (IS_CAR_STUCK_ON_ROOF stays
// false, as before the commands were wired). -SaUpsideDownCarAt=ms:x,y,heading (a check, not in
// the executable) makes a mission GREENWOO at that CTimer time, turns it onto its roof and adds it
// to the check as ADD_UPSIDEDOWN_CAR_CHECK does.
#include "SaBootstrapUpsideDownCars.h"

#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaScriptEntities.h"
#include "SaScriptWorld.h"
#include "SaVehicle.h"

#include "CarLineUp.h"
#include "ScriptVm.h"
#include "VehicleOccupantShot.h"

#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaUpsideDownCars, Log, All);

std::optional<bool> SaScriptCarUpsideDown(const FScriptEntities& Entities, std::int32_t Car)
{
    // CPools::GetVehiclePool().GetAt: the script handle's car, or none.
    const FScriptEntities::FCar* Found = Entities.Cars.Find(Car);
    if (Found == nullptr)
    {
        return std::nullopt;
    }
    if (SaRunParam(TEXT("SaNoUpsideDownCarCheck")))
    {
        return false;
    }
    if (Found->Actor == nullptr || Found->Train != nullptr)
    {
        // A car of a class the host draws no actor for (logged by CREATE_CAR), or a mission
        // train (its matrix is the train core's): counted as upright.
        static TSaPerRun<bool> Warned(false);
        if (!Warned.Get())
        {
            Warned.Get() = true;
            UE_LOG(LogSaUpsideDownCars, Display,
                TEXT("Upside-down cars: car %d has no vehicle of its own in the host (%s); counted as upright (logged once)."), Car,
                Found->Train ? TEXT("a mission train") : TEXT("no actor"));
        }
        return false;
    }
    const sa::VehiclePhysicsState& State = Found->Actor->Physics();
    // CVehicle::GetBaseVehicleType (+0x590): bikes and BMXs are CBike (9), boats 5, the rest
    // (quads, helis, planes, monster trucks) derive from CAutomobile (0).
    const bool Bike = State.kind == sa::VehicleKind::Bike || State.kind == sa::VehicleKind::Bmx;
    const std::int32_t BaseType = Bike ? 9 : State.kind == sa::VehicleKind::Boat ? 5 : 0;
    sa::StepOutVehicle StepOut;
    StepOut.upZ = State.matrix.up.z;
    StepOut.moveSpeed = State.moveSpeed;
    StepOut.turnSpeed = State.turnSpeed;
    StepOut.boat = State.kind == sa::VehicleKind::Boat;
    return sa::IsCarUpsideDown(BaseType, State.matrix.up.z, State.numContactWheels, sa::CanPedStepOutCar(StepOut, false));
}

void FSaScriptWorld::StepUpsideDownCars()
{
    sa::scm::ScriptVm* Vm = LaunchVm;
    if (Vm == nullptr)
    {
        return;
    }
    // -SaUpsideDownCarAt=ms:x,y,heading: a mission car on its roof under the check.
    if (!bUpsideDownTestParsed)
    {
        bUpsideDownTestParsed = true;
        FString Option, At, Where;
        TArray<FString> Parts;
        if (FParse::Value(SaCommandLine(), TEXT("SaUpsideDownCarAt="), Option, false) && Option.Split(TEXT(":"), &At, &Where) &&
            Where.ParseIntoArray(Parts, TEXT(",")) >= 3)
        {
            bUpsideDownTestDone = false;
            UpsideDownTestAt = static_cast<uint32>(FCString::Atoi(*At));
            UpsideDownTestPosition = {FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), -100.f};
            UpsideDownTestHeading = FCString::Atof(*Parts[2]);
        }
    }
    if (!bUpsideDownTestDone && Mode.Timer.State().timeInMilliseconds >= UpsideDownTestAt)
    {
        bUpsideDownTestDone = true;
        constexpr int CarModel = 492; // GREENWOO, by number as main.scm passes it
        sa::scm::ScriptVehicles& Cars = *Interfaces().vehicles;
        const std::int32_t Car =
            Cars.Create(CarModel, {UpsideDownTestPosition.x, UpsideDownTestPosition.y, UpsideDownTestPosition.z}, true);
        Cars.SetHeading(Car, UpsideDownTestHeading);
        const FScriptEntities::FCar* Found = Entities->Cars.Find(Car);
        if (Found && Found->Actor)
        {
            // Turned over its length onto its roof, as -SaVehicleUpsideDown does.
            sa::VehiclePhysicsState& State = Found->Actor->Physics();
            State.matrix.right = {-State.matrix.right.x, -State.matrix.right.y, -State.matrix.right.z};
            State.matrix.up = {-State.matrix.up.x, -State.matrix.up.y, -State.matrix.up.z};
            State.matrix.position.z += State.collision.boxMin.z + State.collision.boxMax.z;
            Found->Actor->UpdateVisual();
        }
        // ADD_UPSIDEDOWN_CAR_CHECK (0x0190): CUpsideDownCarCheck::AddCarToCheck.
        sa::AddUpsideDownCar(Vm->upsideDownCars, Car);
        UE_LOG(LogSaUpsideDownCars, Display,
            TEXT("Upside-down cars: -SaUpsideDownCarAt: car %d on its roof at %.1f, %.1f (%s), added to the check."), Car,
            UpsideDownTestPosition.x, UpsideDownTestPosition.y, Found && Found->Actor ? TEXT("turned over") : TEXT("no actor"));
    }
    // What IS_CAR_STUCK_ON_ROOF would answer for each checked car: logged when it changes.
    for (int32 Slot = 0; Slot < static_cast<int32>(Vm->upsideDownCars.size()); ++Slot)
    {
        const sa::UpsideDownCarTimer& Timer = Vm->upsideDownCars[Slot];
        const bool Stuck = Timer.handle >= 0 && sa::HasCarBeenUpsideDown(Vm->upsideDownCars, Timer.handle);
        FUpsideDownSlot& Seen = UpsideDownSeen[Slot];
        if (Timer.handle != Seen.Handle)
        {
            if (Timer.handle >= 0)
            {
                UE_LOG(LogSaUpsideDownCars, Display, TEXT("Upside-down cars: slot %d checks car %d."), Slot, Timer.handle);
            }
            else
            {
                UE_LOG(LogSaUpsideDownCars, Display, TEXT("Upside-down cars: slot %d: car %d left the check."), Slot, Seen.Handle);
            }
            Seen.Handle = Timer.handle;
            Seen.bStuck = false;
        }
        if (Stuck != Seen.bStuck)
        {
            Seen.bStuck = Stuck;
            UE_LOG(LogSaUpsideDownCars, Display, TEXT("Upside-down cars: car %d %s (%u ms on its roof)."), Timer.handle,
                Stuck ? TEXT("is stuck on its roof") : TEXT("is back on its wheels"), Timer.elapsed);
        }
    }
}
