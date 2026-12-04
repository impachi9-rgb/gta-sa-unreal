// The player's wanted level: the core's CWanted (Wanted.h) fed from the game mode.
// docs/notes/wanted.ru.md.
#include "SaBootstrapGameMode.h"
#include "PoliceCars.h"

#include <vector>

DEFINE_LOG_CATEGORY_STATIC(LogSaWanted, Log, All);

namespace
{
FSaWantedState& EnsureWanted(TUniquePtr<FSaWantedState>& State)
{
    if (!State)
    {
        State = MakeUnique<FSaWantedState>();
        sa::WantedInitialise(State->Wanted);
    }
    return *State;
}
}

static sa::WantedWorld WantedWorldOf(const ASaBootstrapGameMode& Mode, uint32 TimeMs, uint16 Region)
{
    sa::WantedWorld World;
    World.timeInMs = TimeMs;
    World.weatherRegion = Region;
    World.doAsIPleaseCheat = Mode.CheatActive(sa::cheat::NotWanted); // 0x969171
    World.gangWarFighting = Mode.GangWarFightingGoingOn(); // 0x443AC0
    // Not fed yet (logged once by StepWanted): frenzies, CGame::currArea, the player's vehicle class and WorkOutPolicePresence (no police).
    return World;
}

void ASaBootstrapGameMode::StepWanted()
{
    FSaWantedState& State = EnsureWanted(WantedState);
    if (!State.bLoggedMissing)
    {
        State.bLoggedMissing = true;
        UE_LOG(LogSaWanted, Display, TEXT("Wanted: CWanted runs; police presence counts the traffic's police cars; "
            "not fed: CCrime::ReportCrime (the host reports no crimes yet), the cop pursuit list, interiors."));
    }
    sa::WantedWorld World = WantedWorldOf(*this, Timer.State().timeInMilliseconds,
        static_cast<uint16>(GameWeather.State().weatherRegion));
    // CWanted::WorkOutPolicePresence(player, 18) (0x5625F0) over the traffic's police cars and
    // their cops (the port's only law enforcers yet); the player's own vehicle does not count.
    if (Streamed)
    {
        std::vector<sa::PresencePed> Cops;
        std::vector<sa::PresenceVehicle> Cars;
        for (const FTrafficCar& Entry : Streamed->TrafficCars)
        {
            const ASaVehicle* Car = Entry.Actor.Get();
            if (!Car || !(Entry.Type == 13 || Entry.Type == 24))
            {
                continue;
            }
            const sa::Vector3& P = Car->Physics().matrix.position;
            sa::PresenceVehicle V;
            V.lawEnforcer = true;
            V.modelIndex = Entry.Model;
            V.isPlayerVehicle = Car == Vehicle.Get();
            V.status = 3;
            V.position[0] = P.x; V.position[1] = P.y; V.position[2] = P.z;
            Cars.push_back(V);
            const auto AddCop = [&](const std::optional<sa::InCarPed>& Ped)
            {
                if (Ped && Ped->pedType == 6)
                {
                    sa::PresencePed C;
                    C.pedType = 6;
                    C.position[0] = P.x; C.position[1] = P.y; C.position[2] = P.z;
                    Cops.push_back(C);
                }
            };
            AddCop(Entry.Crew.driver);
            for (const auto& Passenger : Entry.Crew.passengers)
            {
                AddCop(Passenger);
            }
        }
        // The road blocks' cars and their cops on foot (SaBootstrapRoadBlocks.cpp).
        if (RoadBlockState)
        {
            for (const FSaRoadBlockState::FCar& Block : RoadBlockState->Cars)
            {
                if (const ASaVehicle* Car = Block.Actor.Get())
                {
                    const sa::Vector3& P = Car->Physics().matrix.position;
                    sa::PresenceVehicle V;
                    V.lawEnforcer = sa::police::IsLawEnforcementVehicle(Block.Model);
                    V.modelIndex = Block.Model;
                    V.isPlayerVehicle = Car == Vehicle.Get();
                    V.status = 4; // STATUS_ABANDONED
                    V.position[0] = P.x; V.position[1] = P.y; V.position[2] = P.z;
                    Cars.push_back(V);
                }
            }
            for (const sa::PopulationPed& Ped : Streamed->PedPopulation.Peds())
            {
                if (RoadBlockState->CopIds.Contains(Ped.id))
                {
                    sa::PresencePed C;
                    C.pedType = 6;
                    C.position[0] = Ped.position.x; C.position[1] = Ped.position.y; C.position[2] = Ped.position.z;
                    Cops.push_back(C);
                }
            }
        }
        const sa::Vector3 Player = PlayerInVehicle && Vehicle ? Vehicle->Physics().matrix.position : PedPhysics.matrix.position;
        const float Coors[3] = {Player.x, Player.y, Player.z};
        World.policePresence = sa::WantedWorkOutPolicePresence(Coors, 18.0f, Cops.data(), Cops.size(), Cars.data(), Cars.size());
        // 0x562D8D: a law enforcement vehicle, a helicopter (subclass 3) or a plane (4).
        if (PlayerInVehicle && Vehicle)
        {
            const std::int32_t Model = Vehicle->Physics().modelId;
            const TSharedPtr<FSaVehicleModel>* Found = Streamed->CarModels.Find(Model);
            const bool Flies = Found && Found->IsValid() && ((*Found)->Heli || (*Found)->Plane);
            World.playerVehicleEludes = sa::police::IsLawEnforcementVehicle(Model) || Flies;
        }
    }
    sa::WantedUpdate(State.Wanted, State.Limits, World, State.Events);
    if (State.Wanted.wantedLevel != State.LoggedLevel)
    {
        State.LoggedLevel = State.Wanted.wantedLevel;
        UE_LOG(LogSaWanted, Display, TEXT("Wanted: level %d, chaos %d."), State.Wanted.wantedLevel,
            static_cast<int32>(State.Wanted.chaosLevel));
    }
}

void ASaBootstrapGameMode::CheatWantedLevel(int32 Level)
{
    FSaWantedState& State = EnsureWanted(WantedState);
    const sa::WantedWorld World = WantedWorldOf(*this, Timer.State().timeInMilliseconds,
        static_cast<uint16>(GameWeather.State().weatherRegion));
    sa::WantedCheatWantedLevel(State.Wanted, State.Limits, World, State.Events, Level);
    UE_LOG(LogSaWanted, Display, TEXT("Wanted: cheat, level %d."), State.Wanted.wantedLevel);
}

void ASaBootstrapGameMode::ClearWantedLevelAndGoOnParole()
{
    FSaWantedState& State = EnsureWanted(WantedState);
    const sa::WantedWorld World = WantedWorldOf(*this, Timer.State().timeInMilliseconds,
        static_cast<uint16>(GameWeather.State().weatherRegion));
    sa::WantedClearWantedLevelAndGoOnParole(State.Wanted, World, State.Events);
    UE_LOG(LogSaWanted, Display, TEXT("Wanted: cleared, on parole (level before %d)."), State.Wanted.wantedLevelBeforeParole);
}

int32 ASaBootstrapGameMode::PlayerWantedLevel() const
{
    return WantedState ? WantedState->Wanted.wantedLevel : 0;
}
