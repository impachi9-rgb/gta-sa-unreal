#pragma once

#include "SaCoreExport.h"
#include "Weather.h"
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sa {
class PopCycle;
class TheZones;

// Host-owned IDE/model/streaming properties. No original model pointers survive here.
struct PopulationModel {
    std::string name;
    std::string animGroupName; // the IDE's animation group (CFileLoader::LoadPedObject)
    int id{-1}, pedType{4}, pedStat{11}, animGroup{}, race{};
    std::int16_t references{}, frequency{1};
    std::int8_t vehicleClass{}, timesUsed{};
    bool loaded{}, onFootEligible{true}, suppressed{}, blocked{}, phasedOut{};
    // onFootEligible is the native carsCanDriveMask bit 0x1000.
    // Result of the host's script-specific attractor eligibility query.
    bool attractorAllowed{true};
    std::uint16_t carsCanDriveMask{}; // Full PEDS.IDE mask, including vehicle classes.
    bool hasRenderObject{};          // CBaseModelInfo::m_pRwObject (host model residency).
    std::uint8_t streamingState{};   // Nonzero also includes requested cab-driver models.
};

struct CivilianOccupationInputs {
    std::array<int, 8> loadedPeds{-1, -1, -1, -1, -1, -1, -1, -1};
    int currentArea{}, interiorPedBudget{40}, animGroup{-1}, excludedModel{-1};
    int compatibleStat{-1};
    float rain{};
    bool mustBeMale{}, mustBeFemale{}, onlyOnFoot{}, testUsedOccupations{true};
    bool atAttractor{}, zoneStreamingAllowed{true};
    // The attractor's script name (C2dEffect +0x38) that GeneratePedsAtAttractors passes:
    // with it CPopulation::PedMICanBeCreatedAtThisAttractor (0x6110E0) decides; without it the
    // model's attractorAllowed does (the population oracle's stand-in).
    bool hasAttractorScript{};
    std::string_view attractorScript;
};

struct PoliceCarInputs {
    unsigned currentLevel{};
    bool swatRequired{}, fbiRequired{}, armyRequired{}, copBikeLoaded{}, ignoreCopBike{};
};

template <std::size_t Capacity> struct PopulationGroup {
    std::array<std::uint16_t, Capacity> models{};
    std::uint16_t count{};
};

class SA_CORE_API PopulationGroups {
public:
    static constexpr unsigned PedGroupCount = 57;
    static constexpr unsigned CarGroupCount = 34;
    static constexpr std::uint16_t UnusedModel = 2000;
    PopulationGroups();
    bool SetModels(std::span<const PopulationModel> models, std::string* error = nullptr);
    bool LoadPedGroups(std::string_view bytes, std::string* error = nullptr);
    bool LoadCarGroups(std::string_view bytes, std::string* error = nullptr);
    const PopulationModel* Model(int id) const;
    PopulationModel* Model(int id);
    int FindModel(std::string_view name) const;
    bool IsLoaded(int id) const;
    const PopulationGroup<21>* PedGroup(unsigned index) const;
    const PopulationGroup<23>* CarGroup(unsigned index) const;
    static int TranslatePedGroup(unsigned abstractGroup, unsigned worldZone);
    bool IsPedInGroup(int model, unsigned abstractGroup) const;
    int ChooseCivilianOccupation(const CivilianOccupationInputs& inputs, const PopCycle& cycle,
                                 const TheZones& zones) const;
    int ChooseGangOccupation(unsigned gang, unsigned worldZone, bool pedOverride,
                             CrtRandom& random) const;
    int ChooseCarModelToLoad(unsigned group, CrtRandom& random) const;
    int ChooseGangCarModel(std::span<const int> loadedGangCars, CrtRandom& random) const;
    int ChoosePoliceCarModel(const PoliceCarInputs& inputs, CrtRandom& random) const;
    int GetDefaultCopCarModel(const PoliceCarInputs& inputs) const;
    static int ChoosePolicePedOccupation() { return 0; } // Cop type, NOT a model ID.
    static bool ArePedStatsCompatible(int first, int second);
    static bool IsSunbather(const PopulationModel& model);
    int PickRandomCar(std::span<const int> loadedCars, bool notTooMany, bool normalOnly,
                      CrtRandom& random) const;
    int PickLeastUsedCar(std::span<const int> loadedCars, int maxTimesUsed) const;

private:
    std::vector<PopulationModel> models_;
    std::array<PopulationGroup<21>, PedGroupCount> peds_{};
    std::array<PopulationGroup<23>, CarGroupCount> cars_{};
};
}
