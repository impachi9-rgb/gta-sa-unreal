#pragma once

#include "PopulationGroups.h"
#include "TheZones.h"
#include <array>
#include <optional>

namespace sa {
struct PopCycleEntry {
    std::uint8_t maxPeds{}, maxCars{}, dealers{}, gangs{}, cops{}, other{};
    std::array<std::uint8_t, 18> groups{};
};

struct PopCycleInputs {
    Vector3 playerPosition{};
    std::uint32_t now{}, previous{};
    unsigned hour{}, weekday{}; // Original clock byte; 0/7 weekend, 1 until 20, 6 from 20.
    float rain{}, dayNightBalance{1.0f};
    bool riots{}, gangWarsActive{}, taxiMission{}, frenzy{};
    // taxiMission means on a mission, in a vehicle, model TAXI/CABBIE (420/438).
};

struct PopulationCounts {
    int dealers{}, cops{}, civilianMale{}, civilianFemale{};
    std::array<int, 10> gangs{};
};

struct PopCycleState {
    unsigned timeIndex{}, weekIndex{}, zoneType{};
    std::optional<unsigned> navigationZone, infoZone;
    float otherCars{}, copCars{}, gangCars{}, dealerCars{};
    float otherPeds{}, copPeds{}, gangPeds{}, dealerPeds{};
    float percOther{}, percCops{}, percGangs{}, percDealers{};
    float dodgyness{}, riotLighting{1.0f};
    bool gangArea{};
};

struct PedSelectionInputs {
    PopulationCounts counts;
    CivilianOccupationInputs civilian;
    unsigned worldZone{};
    std::array<bool, 10> gangPedOverride{};
    bool policeStation{}, onlyGangs{}, dontCreateGangs{}, dontCreateCops{};
    bool noGangs{}, noCops{}, gangWarActive{}, gangsControlStreets{};
};

struct PopulationSelection {
    bool success{};
    int type{-1}, model{-1}; // Police: model is COP_TYPE_CITYCOP (0).
};

struct CarSelectionInputs {
    PoliceCarInputs police;
    std::span<const int> loadedCars;
    std::array<std::span<const int>, 10> loadedGangCars;
    int forcedCivilianModel{-1};
    bool emptyStreets{}, gangsControlStreets{}, dontCreateGangs{}, dontCreateCops{};
    bool gangWarActive{};
};

class SA_CORE_API PopCycle {
public:
    bool Load(std::string_view bytes, std::string* error = nullptr);
    const PopCycleEntry* Entry(unsigned time, unsigned week, unsigned zone) const;
    const PopCycleState& State() const { return state_; }
    bool Update(TheZones& zones, const PopCycleInputs& inputs, CrtRandom& random);
    void UpdateDealerStrengths(TheZones& zones, const PopCycleInputs& inputs, CrtRandom& random);
    bool PlayerKilledADealer(TheZones& zones);
    int GetCurrentPercOtherPeds(const PopCycleInputs& inputs) const;
    int PickARandomGroupOfOtherPeds(const TheZones& zones, CrtRandom& random) const;
    int PickGangToCreateMembersOf(const TheZones& zones, const PopulationCounts& counts,
                                  bool gangsControlStreets, CrtRandom& random) const;
    bool IsRaceAllowedInCurrentZone(const TheZones& zones, unsigned race) const;
    bool PedIsAcceptableInCurrentZone(const PopulationModel& model, bool zoneStreamingAllowed,
                                      const TheZones& zones) const;
    bool IsPedAppropriateForCurrentZone(int model, unsigned worldZone,
                                        const PopulationGroups& groups,
                                        const TheZones& zones) const;
    PopulationSelection FindNewPedType(const TheZones& zones, const PopulationGroups& groups,
                                       const PedSelectionInputs& inputs, CrtRandom& random) const;
    PopulationSelection ChooseCarModel(const TheZones& zones, const PopulationGroups& groups,
                                       const CarSelectionInputs& inputs, CrtRandom& random) const;

private:
    void UpdatePercentages(const ZoneInfo& info, const PopCycleInputs& inputs);
    std::array<PopCycleEntry, 480> entries_{};
    PopCycleState state_;
};
}
