#include "SaBootstrapGameMode.h"

#include "Cheat.h"
#include "GameLogic.h"
#include "PedCheats.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaPedCheats, Log, All);

// The ped cheats (docs/notes/cheats.ru.md, rows 14, 15, 16, 69): the core says what one ped
// gets (PedCheats.h); this file walks the ambient peds the way the exe walks the ped pool.

namespace
{
constexpr std::int32_t kThreatPlayer = 1; // the reactions' handle of the player's ped

void Once(const TCHAR* Key, const TCHAR* Text)
{
    static TSet<FString> Logged;
    if (!Logged.Contains(Key))
    {
        Logged.Add(Key);
        UE_LOG(LogSaPedCheats, Warning, TEXT("Ped cheats: %s"), Text);
    }
}
}

// CWorld::FindPlayerCoors with CGameLogic::LaRiotsActiveHere (0x441C10). The scripts' riots
// (0xB72958, SET_LA_RIOTS) are not kept by the port: false.
bool ASaBootstrapGameMode::LaRiotsActiveHere() const
{
    const sa::Vector3 Coors = PlayerInVehicle && Vehicle ? Vehicle->Physics().matrix.position : PedPhysics.matrix.position;
    return sa::LaRiotsActiveHere(Coors, CheatActive(sa::cheat::Riot), false);
}

// CCheat::EverybodyAttacksPlayerCheat (0x439C70) after its flag went on: every ped that is not a
// player hates the player and gets CEventAcquaintancePedHate(player) with task 1000.
void ASaBootstrapGameMode::CheatPedsAttackPlayer()
{
    if (!Streamed || !PedReactionsLoaded)
    {
        Once(TEXT("attack"), TEXT("EverybodyAttacksPlayer: no ambient peds or decision makers; nothing to do."));
        return;
    }
    PedReactions.paths = &Streamed->Paths;
    int32 Added = 0, Peds = 0;
    for (const TPair<int32, TUniquePtr<FStreamedState::FAmbientPed>>& Entry : Streamed->AmbientPeds)
    {
        FAmbientPedPhysics* Physics = Entry.Value->Physics.Get();
        if (!Physics || !Physics->Context)
        {
            continue;
        }
        ++Peds;
        Added += sa::CheatPedAttacksPlayer(Physics->Intelligence, *Physics->Context, {sa::PedThreat::Kind::Ped, kThreatPlayer});
    }
    UE_LOG(LogSaPedCheats, Display, TEXT("Ped cheats: EverybodyAttacksPlayer, %d of %d peds got the hate event."), Added, Peds);
}

// CCheat::MayhemCheat (0x439B20) after its flag went on: ped types 4..22 hate everyone, and every
// ped that is not a player hates them and gets the hate event against its scanner's closest ped.
void ASaBootstrapGameMode::CheatMayhem()
{
    sa::MayhemPedTypes(PedTypeTable);
    if (!Streamed || !PedReactionsLoaded)
    {
        Once(TEXT("mayhem"), TEXT("Mayhem: no ambient peds or decision makers; only the ped types changed."));
        return;
    }
    PedReactions.paths = &Streamed->Paths;
    int32 AgainstPlayer = 0, AgainstPeds = 0;
    for (const TPair<int32, TUniquePtr<FStreamedState::FAmbientPed>>& Entry : Streamed->AmbientPeds)
    {
        FAmbientPedPhysics* Physics = Entry.Value->Physics.Get();
        if (!Physics || !Physics->Context)
        {
            continue;
        }
        // CPedScanner::GetClosestPedInRange (0x5FFF20): the closest ped of the last scan within
        // max(hearing 15, seeing range), dead peds left out. The scan's period is not ported: the
        // closest ped is taken now.
        const sa::Vector3& P = Physics->State.matrix.position;
        const float Range = FMath::Max(15.0f, Physics->Intelligence.reaction.seeingRange);
        float Best = Range * Range;
        sa::PedThreat Closest;
        const auto Consider = [&](const sa::Vector3& Q, sa::PedThreat Threat) {
            const float Dx = Q.x - P.x, Dy = Q.y - P.y, Dz = Q.z - P.z;
            const float D = Dx * Dx + Dy * Dy + Dz * Dz;
            if (D < Best)
            {
                Best = D;
                Closest = Threat;
            }
        };
        if (PedActor)
        {
            Consider(PedPhysics.matrix.position, {sa::PedThreat::Kind::Ped, kThreatPlayer});
        }
        for (const TPair<int32, TUniquePtr<FStreamedState::FAmbientPed>>& Other : Streamed->AmbientPeds)
        {
            const FAmbientPedPhysics* O = Other.Value->Physics.Get();
            if (O && O != Physics && !O->bDead)
            {
                // An ambient ped is no threat the reactions can resolve (ResolvePedThreat): its
                // event does not join, see below.
                Consider(O->State.matrix.position, {sa::PedThreat::Kind::Ped, -2 - Other.Key});
            }
        }
        if (Closest.id == kThreatPlayer)
        {
            AgainstPlayer += sa::CheatPedMayhem(Physics->Intelligence, *Physics->Context, Closest);
        }
        else
        {
            sa::CheatPedMayhem(Physics->Intelligence, *Physics->Context, Closest);
            AgainstPeds += Closest ? 1 : 0;
        }
    }
    if (AgainstPeds > 0)
    {
        Once(TEXT("mayhem peds"), TEXT("Mayhem: a ped's closest ped is another ambient ped; peds fighting peds are not "
            "ported (the reactions resolve only the player's ped, the combat host fights only the player)."));
    }
    UE_LOG(LogSaPedCheats, Display, TEXT("Ped cheats: Mayhem, %d peds attack the player, %d would attack another ped."),
        AgainstPlayer, AgainstPeds);
}

// A ped CPopulation::AddPed (0x612716) creates while a ped cheat is on: the CPed constructor's
// EverybodyAttacksPlayer branch (0x5E857C), the civilians' weapon of EveryoneArmed and Mayhem
// (0x612779) and Mayhem's event against the closest ped of the whole pool (0x612B5E).
void ASaBootstrapGameMode::CheatNewAmbientPed(FAmbientPedPhysics& Physics, const sa::PopulationPed& Ped)
{
    if (!Physics.Context || !PedReactionsLoaded || !PedReactions.random)
    {
        return;
    }
    if (CheatActive(sa::cheat::EverybodyAttacksPlayer) && Ped.pedType != 0 && Ped.pedType != 1)
    {
        sa::CheatPedAttacksPlayer(Physics.Intelligence, *Physics.Context, {sa::PedThreat::Kind::Ped, kThreatPlayer});
    }
    const bool bMayhem = CheatActive(sa::cheat::Mayhem);
    if (const std::int32_t Weapon = sa::CheatCivilianWeapon(Ped.pedType, CheatActive(sa::cheat::EveryoneArmed), bMayhem,
            *PedReactions.random))
    {
        Once(TEXT("armed"), *FString::Printf(TEXT("EveryoneArmed/Mayhem: a civilian's weapon (%d, GiveDelayedWeapon "
            "with 25001 rounds) is chosen but not given: the ambient peds hold no weapons in the port, and the armed "
            "attack (CTaskComplexKillPedOnFootArmed) is not ported."), Weapon));
    }
    if (!bMayhem)
    {
        return;
    }
    // 0x612B5E: every other ped of the pool, the player's included, no range.
    const sa::Vector3& P = Ped.position;
    float Best = 0.0f;
    sa::PedThreat Closest;
    const auto Consider = [&](const sa::Vector3& Q, sa::PedThreat Threat) {
        const float Dx = P.x - Q.x, Dy = P.y - Q.y, Dz = P.z - Q.z;
        const float D = Dz * Dz + Dy * Dy + Dx * Dx;
        if (!Closest || D < Best)
        {
            Best = D;
            Closest = Threat;
        }
    };
    if (PedActor)
    {
        Consider(PedPhysics.matrix.position, {sa::PedThreat::Kind::Ped, kThreatPlayer});
    }
    for (const TPair<int32, TUniquePtr<FStreamedState::FAmbientPed>>& Other : Streamed->AmbientPeds)
    {
        const FAmbientPedPhysics* O = Other.Value->Physics.Get();
        if (O && O != &Physics)
        {
            Consider(O->State.matrix.position, {sa::PedThreat::Kind::Ped, -2 - Other.Key});
        }
    }
    if (Closest)
    {
        sa::AddCheatHateEvent(Physics.Intelligence, *Physics.Context, Closest);
    }
}
