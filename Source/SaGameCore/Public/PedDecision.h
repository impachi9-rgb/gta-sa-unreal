#pragma once

#include "SaCoreExport.h"
#include "Weather.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

// The decision makers of gta_sa.exe 1.0 US: CDecisionMakerTypes (0xC0AFF0 instance), CDecision,
// CDecisionSimple and the loader of data/decision/allowed/*.ped. Read in the disassembly
// (MakeDecision 0x606E70 / 0x6040D0 / 0x6007A0, CDecision::Set 0x600570, LoadEventIndices
// 0x600840); gta-reversed served as the map of names. docs/notes/ped-reactions.ru.md.
namespace sa {

// eEventType values the reactions use.
namespace ped_event {
inline constexpr std::int32_t Damage = 9, DeadPed = 11, PotentialGetRunOver = 12, ShotFired = 15, VehicleThreat = 30,
    GunAimedAt = 31, InAir = 33, AcquaintancePedHate = 36, ShotFiredWhizzedBy = 49, PotentialWalkIntoVehicle = 56, SoundLoud = 61,
    SoundQuiet = 62, SeenPanickedPed = 65, InWater = 66, Danger = 75, Total = 96;
}

// eTaskType values the decision files and the responses name.
namespace ped_task {
inline constexpr std::int32_t Invalid = -1, None = 200, Pause = 202, StandStill = 203, Tired = 219, Sequence = 244,
    LookAtEntityOrCoord = 300, ShakeFist = 302, DuckWhileShotsWhizzing = 311, Anim = 400, Cower = 412,
    HandsUp = 413, Duck = 415, DuckForever = 427, EvasiveStep = 501, ComplexEvasiveStep = 502, EvasiveDive = 503,
    EvasiveDiveAndGetUp = 504, ReactToGunAimedAt = 601, LeaveAnyCar = 714, CarDriveMissionFleeScene = 726,
    GoToPoint = 900, AchieveHeading = 902, GoToPointAndStandStill = 903, FleePoint = 908, FleeEntity = 909,
    SmartFleePoint = 910, SmartFleeEntity = 911, Wander = 912, FleeAnyMeans = 927, KillPedOnFoot = 1000,
    InformGroup = 1200, InformRespectedFriends = 1700;
}

// The event's source for a ped (CEventSource::ComputeEventSourceType 0x4ABAC0): the column of
// probabilities a decision reads.
enum class PedEventSource : std::int32_t { Neutral = 0, Player = 1, Friend = 2, Threat = 3 };

// CDecision (0x3C bytes): six choices, each a task, a probability per source and two flags
// (0 on foot, 1 in a vehicle).
struct PedDecision {
    std::array<std::int32_t, 6> tasks{-1, -1, -1, -1, -1, -1};
    std::array<std::array<std::uint8_t, 4>, 6> probabilities{};
    std::array<std::array<bool, 2>, 6> allowed{};
};

// CDecisionMaker: 41 decisions.
struct PedDecisionMaker {
    static constexpr std::size_t kDecisions = 41;
    std::array<PedDecision, kDecisions> decisions{};
};

// CDecisionSimple::MakeDecision (0x6007A0): `seek` if it is among the tasks, else the first task
// whose cumulative chance is not below rand() / 32767; 200 when none is.
SA_CORE_API std::int32_t MakeSimpleDecision(const std::array<std::int32_t, 6>& tasks, const std::array<float, 6>& chances,
                                            std::int32_t seek, CrtRandom& random, std::int32_t* index = nullptr);

// CDecision::MakeDecision (0x6040D0).
SA_CORE_API std::int32_t MakeDecision(const PedDecision& decision, PedEventSource source, bool inVehicle,
                                      std::int32_t avoid1, std::int32_t avoid2, std::int32_t avoid3, std::int32_t seek,
                                      CrtRandom& random);

class SA_CORE_API PedDecisionMakers {
public:
    // CPedIntelligence::m_nDecisionMakerType values that name no slot.
    static constexpr std::int32_t kDefault = -1;
    static constexpr std::int32_t kPlayer = -2;
    static constexpr std::size_t kTypes = 20;

    // CDecisionMakerTypes::LoadEventIndices (0x600840): data/decision/PedEvent.txt, one
    // "NAME id" line per event, numbered in file order.
    bool LoadEventIndices(std::string_view text, std::string* error = nullptr);
    // CDecisionMakerTypesFileLoader::LoadDecisionMaker (0x6076B0) for one file's text.
    bool LoadDecisionMaker(std::string_view text, PedDecisionMaker& out, std::string* error = nullptr) const;
    // CDecisionMakerTypesFileLoader::LoadDefaultDecisionMaker (0x5BF400): the three default ped
    // decision makers and the eight ped slots (GangMbr, Cop, R_Norm, R_Tough, R_Weak, Fireman,
    // m_empty, Indoors). `read` returns the text of data/decision/allowed/<name>, false when
    // the file is missing (the slot stays empty, as in the exe). The group files are not read.
    bool LoadDefaults(const std::function<bool(std::string_view name, std::string& text)>& read,
                      std::string* error = nullptr);

    // CDecisionMakerTypes::MakeDecision for a ped (0x606E70): the decision maker by the ped's
    // type (kPlayer: m_plyr; kDefault: m_norm for a mission ped, RANDOM for the others; else a
    // slot), then the decision of the event. Returns the task type, 200 for none.
    std::int32_t MakeDecision(std::int32_t decisionMakerType, bool createdByMission, std::int32_t eventType,
                              PedEventSource source, bool inVehicle, std::int32_t avoid1, std::int32_t avoid2,
                              std::int32_t avoid3, std::int32_t seek, CrtRandom& random) const;

    std::array<std::int32_t, ped_event::Total> eventIndices{};
    std::array<PedDecisionMaker, kTypes> makers{};
    PedDecisionMaker defaultRandom, defaultMission, defaultPlayer;
    bool loaded{};
};

}
