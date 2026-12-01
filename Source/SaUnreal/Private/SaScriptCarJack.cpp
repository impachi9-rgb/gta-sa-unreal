// The script peds in a script car's seats as CCarEnterExit sees them when the player takes the
// car, and their hand-over to the car jack (SaBootstrapCarJack.cpp). Bug 309: before this the
// door code saw a script car as empty and CJ sat down through its occupants.
// docs/notes/carjack.ru.md.
#include "SaScriptWorld.h"
#include "SaBootstrapGameMode.h"
#include "SaScriptEntities.h"
#include "ScriptWorldMission.h"

TArray<FSaScriptWorld::FCarOccupant> FSaScriptWorld::CarOccupants(const ASaVehicle* Car) const
{
    TArray<FCarOccupant> Out;
    if (!Car)
    {
        return Out;
    }
    std::int32_t CarHandle = -1;
    for (const TPair<std::int32_t, FScriptEntities::FCar>& Pair : Entities->Cars)
    {
        if (Pair.Value.Actor == Car)
        {
            CarHandle = Pair.Key;
            break;
        }
    }
    if (CarHandle == -1)
    {
        return Out;
    }
    const sa::scm::ScriptMissionSystems* Groups = MissionSystems();
    const int PlayerGroup = Groups ? Groups->groups.GroupOf(kPlayerPed) : -1;
    for (const TPair<std::int32_t, FScriptEntities::FPed>& Pair : Entities->Peds)
    {
        const FScriptEntities::FPed& Ped = Pair.Value;
        // A dead ped stays in its seat in the exe too (m_pDriver / m_apPassengers keep it until
        // it is pulled out); the port's dead script peds are not drawn, so they are left out.
        if (!Ped.Alive || Ped.Car != CarHandle || Ped.HeldByCarJack || Ped.Seat < -1 || Ped.Seat >= 8)
        {
            continue;
        }
        FCarOccupant& Occupant = Out.AddDefaulted_GetRef();
        Occupant.Handle = Pair.Key;
        Occupant.Seat = Ped.Seat;
        Occupant.DrawId = Ped.DrawId;
        Occupant.DrawModel = Ped.DrawModel;
        Occupant.Model = Ped.Model;
        Occupant.PedType = Ped.PedType;
        Occupant.Health = Ped.Health;
        Occupant.bDontDragMeOutCar = Ped.DontDragMeOutCar;
        Occupant.bStayInCarOnJack = Ped.StayInCarOnJack;
        Occupant.bScriptDecisionMaker = Ped.ScriptDecisionMaker;
        // CPedGroups::AreInSameGroup (0x5F7F40) with the player.
        Occupant.bInPlayersGroup = PlayerGroup >= 0 && Groups->groups.GroupOf(Pair.Key) == PlayerGroup;
    }
    return Out;
}

void FSaScriptWorld::HoldForCarJack(std::int32_t Handle, bool bClearTasks)
{
    FScriptEntities::FPed* Ped = Entities->Peds.Find(Handle);
    if (!Ped)
    {
        return;
    }
    if (bClearTasks && PedHost)
    {
        PedHost->ClearTasks(Handle);
    }
    Ped->HeldByCarJack = true;
}

void FSaScriptWorld::PutOutOfCarForCarJack(std::int32_t Handle, const sa::Vector3& Centre, float HeadingRadians)
{
    if (PedHost)
    {
        PedHost->PutOutOfCar(Handle, Centre, FMath::RadiansToDegrees(HeadingRadians));
    }
}

void FSaScriptWorld::ReleaseFromCarJack(std::int32_t Handle, bool bHoldPose)
{
    if (FScriptEntities::FPed* Ped = Entities->Peds.Find(Handle))
    {
        Ped->HeldByCarJack = false;
        // -2: FSaScriptPedHost::Step blends no move clip; -1: its idle or move clip comes in again.
        Ped->MoveAnim = bHoldPose ? -2 : -1;
    }
}

bool FSaScriptWorld::IsScriptPed(std::int32_t Handle) const
{
    const FScriptEntities::FPed* Ped = Entities->Peds.Find(Handle);
    return Ped && Ped->Alive;
}
