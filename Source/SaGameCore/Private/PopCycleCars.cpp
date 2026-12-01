#include "PopCycle.h"
#include <numeric>

namespace sa {
PopulationSelection PopCycle::ChooseCarModel(const TheZones& zones, const PopulationGroups& groups,
                                             const CarSelectionInputs& in,
                                             CrtRandom& random) const {
    const auto& s = state_;
    const int total = int(((s.otherCars + s.copCars) + s.gangCars) + s.dealerCars);
    if (total <= 0) return {};
    if (in.emptyStreets && int((float(random.Next()) * (1.0f / 32768.0f)) * 100.0f) != 0) return {};
    const float draw = float(random.Next()) * (1.0f / 32767.0f);
    if (s.dealerCars / float(total) > draw && !in.gangsControlStreets) {
        const int id = groups.CarGroup(28)->models[0];
        return {groups.IsLoaded(id), 25, groups.IsLoaded(id) ? id : -1};
    }
    if ((s.gangCars + s.dealerCars) / float(total) > draw || in.gangsControlStreets) {
        if (in.dontCreateGangs) return {};
        const auto* info = s.infoZone ? zones.GetZoneInfo(*s.infoZone) : nullptr;
        if (!info) return {};
        const int sum = std::accumulate(info->gangDensity.begin(), info->gangDensity.end(), 0);
        if (sum <= 0) return {};
        int weight = int((float(random.Next()) * (1.0f / 32768.0f)) * float(sum));
        unsigned gang = 0;
        while (gang + 1 < 10 && info->gangDensity[gang] < weight)
            weight -= info->gangDensity[gang++];
        if (in.gangsControlStreets)
            gang = unsigned(int((float(random.Next()) * (1.0f / 32768.0f)) * 9.0f));
        PopulationSelection result{false, int(gang) + 14, -1};
        // The native result is discarded, but its failure and rand() consumption matter.
        if (groups.ChooseGangCarModel(in.loadedGangCars[gang], random) < 0) return result;
        const auto* row = groups.CarGroup(gang + 18);
        if (!row->count) return result;
        for (int attempt = 0; attempt < 10;) {
            const int slot = int((float(random.Next()) * (1.0f / 32768.0f)) * 23.0f);
            const int id = row->models[slot];
            if (id == PopulationGroups::UnusedModel) continue;
            if (groups.IsLoaded(id)) return {true, result.type, id};
            ++attempt;
        }
        return result;
    }
    if (((s.copCars + s.gangCars) + s.dealerCars) / float(total) > draw) {
        if (in.gangWarActive || in.dontCreateCops) return {};
        const int id = groups.ChoosePoliceCarModel(in.police, random);
        return {id >= 0, 13, id};
    }
    const int id = in.forcedCivilianModel != -1
                       ? in.forcedCivilianModel
                       : groups.PickRandomCar(in.loadedCars, true, false, random);
    return {id >= 0, 0, id};
}
}
