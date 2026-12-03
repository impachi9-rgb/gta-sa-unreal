// CAccidentManager over the core's AccidentManager (proven by tests/accidents_comparison.cpp):
// CTaskSimpleDead::ProcessPed (0x630600, its first step at 0x63079F) reports the dead ped with
// GetAccidentManager()->ReportAccident; the injured ped's reference clears the slot when the ped
// is deleted. docs/notes/core-host-usage.ru.md, docs/notes/accidents-bridge.ru.md.
//
// What reads the accidents is not ported: CCarCtrl::GenerateEmergencyServicesCar (0x42F9C0) sends
// an ambulance once two accidents are free (GetNumberOfFreeAccidents 0x56CEE0, GetNearestFreeAccident
// 0x56D050), and CTaskComplexMedicTreatInjuredPed (0x65A020) has the medics revive the ped. The
// host logs that once and, with -SaAccidentLog, every accident and the nearest free one, so a
// check sees the table the ambulance would read.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaVehicle.h"

#include "PedPhysics.h"
#include "RemoveBodyPart.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaAccidents, Log, All);

namespace
{
// CPed::m_nCreatedBy of an ambient ped: PED_GAME (1), never PED_MISSION (2).
constexpr std::uint8_t kCreatedByGame = 1;
}

void ASaBootstrapGameMode::ReportAmbientAccident(int32 PopulationId)
{
    if (!Streamed || SaRunParam(TEXT("SaNoAccidents")))
    {
        return;
    }
    static TSaPerRunOnce<bool> LoggedConsumers;
    LoggedConsumers.Get([] {
        UE_LOG(LogSaAccidents, Display, TEXT("Accidents: not ported: CCarCtrl::GenerateEmergencyServicesCar (the ambulance "
            "for two free accidents) and CTaskComplexMedicTreatInjuredPed (the medics); the accidents are kept, nothing treats them."));
        return true;
    });
    // CAccidentManager::GetInstance (0x56CF20): made on the first use.
    sa::AccidentManager* Manager = sa::GetAccidentManager(AccidentInstance, [this] { return &AccidentStorage; });
    if (!Manager)
    {
        return;
    }
    // CPed::bAllowMedicsToReviveMe is set for every ped and cleared only by script commands on
    // their own peds; an ambient ped keeps it.
    Manager->ReportAccident(PopulationId, kCreatedByGame, true, [](std::int32_t, std::int32_t) {});
    ++AccidentsReported;
    if (SaRunParam(TEXT("SaAccidentLog")))
    {
        sa::AccidentPedQueries Queries;
        Queries.inWater = [this](std::int32_t Ped)
        {
            const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Ped);
            return Found && *Found && (*Found)->Physics &&
                   ((*Found)->Physics->State.physicalFlags & sa::PedPhysicalFlag::kSubmergedInWater) != 0;
        };
        Queries.headRemoved = [this](std::int32_t Ped)
        {
            const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Ped);
            return Found && *Found && (*Found)->Physics && sa::HeadRemoved((*Found)->Physics->State);
        };
        Queries.position = [this](std::int32_t Ped)
        {
            const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Ped);
            return Found && *Found && (*Found)->Physics ? (*Found)->Physics->State.matrix.position : sa::Vector3{};
        };
        const sa::Vector3 Player = Vehicle && PlayerInVehicle ? Vehicle->Physics().matrix.position : PedPhysics.matrix.position;
        const std::int32_t Nearest = Manager->GetNearestFreeAccident(Player, false, Queries);
        UE_LOG(LogSaAccidents, Display, TEXT("Accidents: ambient ped %d reported; %d free accidents, the nearest to the player is ped %d."),
            PopulationId, Manager->GetNumberOfFreeAccidents(Queries),
            Nearest >= 0 ? Manager->accidents[static_cast<std::size_t>(Nearest)].injuredPed : -1);
    }
}

void ASaBootstrapGameMode::ForgetAccidentPed(int32 PopulationId)
{
    if (!AccidentInstance)
    {
        return;
    }
    // CEntity::CleanUpOldReference on m_pInjuredPed: the slot is free again.
    for (sa::Accident& Entry : AccidentInstance->accidents)
    {
        if (Entry.injuredPed == PopulationId)
        {
            Entry.injuredPed = -1;
            ++AccidentsForgotten;
        }
    }
}

void ASaBootstrapGameMode::LogAccidentStats()
{
    if (!AccidentInstance)
    {
        return;
    }
    int32 InUse = 0;
    for (const sa::Accident& Entry : AccidentInstance->accidents)
    {
        InUse += Entry.injuredPed != -1;
    }
    UE_LOG(LogSaAccidents, Display, TEXT("Accidents: %d reported, %d cleared by the ped's removal, %d of %d slots in use."),
        AccidentsReported, AccidentsForgotten, InUse, sa::AccidentManager::kCapacity);
}
