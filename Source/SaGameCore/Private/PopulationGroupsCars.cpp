#include "PopulationGroups.h"
#include <array>
#include <vector>

namespace sa {
int PopulationGroups::ChooseGangCarModel(std::span<const int> loadedGangCars,
                                         CrtRandom& random) const {
    return PickRandomCar(loadedGangCars, false, false, random);
}

int PopulationGroups::ChooseCarModelToLoad(unsigned index, CrtRandom& random) const {
    const auto* group = CarGroup(index);
    if (!group || !group->count) return -1;
    for (int attempt = 0; attempt < 16; ++attempt) {
        const int slot =
            static_cast<int>((float(random.Next()) * (1.0f / 32768.0f)) * float(group->count));
        const int model = group->models[slot];
        if (!IsLoaded(model)) return model;
    }
    return -1;
}

int PopulationGroups::GetDefaultCopCarModel(const PoliceCarInputs& in) const {
    constexpr std::array cars{599, 596, 597, 598, 523};
    constexpr std::array peds{283, 280, 281, 282, 284};
    if (in.copBikeLoaded && !in.ignoreCopBike && IsLoaded(284) && IsLoaded(523)) return 523;
    if (in.currentLevel < 4 && IsLoaded(peds[in.currentLevel]) && IsLoaded(cars[in.currentLevel]))
        return cars[in.currentLevel];
    for (unsigned i = 0; i < (in.ignoreCopBike ? 4u : 5u); ++i)
        if (IsLoaded(peds[i]) && IsLoaded(cars[i])) return cars[i];
    return -1;
}
int PopulationGroups::ChoosePoliceCarModel(const PoliceCarInputs& in, CrtRandom& random) const {
    if (in.swatRequired && IsLoaded(427) && IsLoaded(285)) {
        if (static_cast<int>((float(random.Next()) * (1.0f / 32768.0f)) * 3.0f) == 2) return 427;
    } else if (in.fbiRequired && IsLoaded(490) && IsLoaded(286)) {
        return 490;
    } else if (in.armyRequired && IsLoaded(432) && IsLoaded(433) && IsLoaded(287)) {
        return random.Next() < 0x3fff ? 433 : 432;
    }
    return GetDefaultCopCarModel(in);
}

int PopulationGroups::PickRandomCar(std::span<const int> loadedCars, bool notTooMany,
                                    bool normalOnly, CrtRandom& random) const {
    std::array<int, 23> candidates{};
    unsigned count = 0;
    unsigned visited = 0;
    int sum = 0;
    for (int id : loadedCars) {
        if (id < 0 || visited++ == candidates.size()) break;
        const auto* model = Model(id);
        if (!model) return -1;
        const int cls = model->vehicleClass;
        if (normalOnly && !(cls >= 0 && cls <= 2) && cls != 8) continue;
        candidates[count++] = id;
        sum += model->frequency;
    }
    if (!count || sum <= 0) return -1;
    for (int attempt = 0; attempt < 10; ++attempt) {
        int weight = static_cast<int>((float(random.Next()) * (1.0f / 32768.0f)) * float(sum));
        unsigned slot = 0;
        while (slot + 1 < count && weight > Model(candidates[slot])->frequency)
            weight -= Model(candidates[slot++])->frequency;
        const auto& model = *Model(candidates[slot]);
        if (!model.suppressed && !model.blocked && !model.phasedOut &&
            (!notTooMany || model.references < 3))
            return model.id;
    }
    return -1;
}

int PopulationGroups::PickLeastUsedCar(std::span<const int> loadedCars, int maxTimesUsed) const {
    int result = -1, references = 999, used = 999;
    unsigned count = 0;
    for (int id : loadedCars) {
        if (id < 0 || count++ == 23) break;
        const auto* model = Model(id);
        if (!model) return -1;
        if (model->references < references ||
            (model->references == references && model->timesUsed < used)) {
            result = id;
            references = model->references;
            used = model->timesUsed;
        }
    }
    return used <= maxTimesUsed ? result : -1;
}
}
