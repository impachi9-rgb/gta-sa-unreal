#include "PopulationGroups.h"
#include "PopCycle.h"
#include "PedAttractors.h"

namespace sa {
bool PopulationGroups::ArePedStatsCompatible(int first, int second) {
    auto excluded = [](int stat) {
        return (stat >= 0 && stat <= 10) || (stat >= 26 && stat <= 42);
    };
    if (excluded(first) || excluded(second)) return false;
    return (first != 18 && first != 24) || second == 18 || second == 24;
}
bool PopulationGroups::IsSunbather(const PopulationModel& model) {
    return model.pedStat == 38 || model.pedStat == 39;
}

int PopulationGroups::ChooseCivilianOccupation(const CivilianOccupationInputs& in,
                                               const PopCycle& cycle, const TheZones& zones) const {
    int passes = in.currentArea != 0 && in.interiorPedBudget > 20 ? 5 : 3;
    if (!in.testUsedOccupations) passes = 7;
    for (int references = 0; references < passes; ++references) {
        for (int id : in.loadedPeds) {
            const auto* model = Model(id);
            if (!model || !model->loaded || model->references != references ||
                id == in.excludedModel)
                continue;
            if (!cycle.PedIsAcceptableInCurrentZone(*model, in.zoneStreamingAllowed, zones) &&
                in.currentArea == 0)
                continue;
            if (in.onlyOnFoot && !model->onFootEligible) continue;
            if (in.mustBeMale && model->pedType != 4) continue;
            if (in.mustBeFemale && model->pedType != 5) continue;
            if (in.animGroup >= 0 && model->animGroup != in.animGroup) continue;
            if (in.atAttractor &&
                ((model->pedType >= 17 && model->pedType <= 22) ||
                 !(in.hasAttractorScript ? PedMICanBeCreatedAtThisAttractor(id, model->pedType, in.attractorScript)
                                         : model->attractorAllowed)))
                continue;
            if (in.currentArea != 0 && model->pedType >= 6 && model->pedType <= 22) continue;
            if (in.compatibleStat > -1 && !ArePedStatsCompatible(model->pedStat, in.compatibleStat))
                continue;
            if (in.rain >= 0.1f && IsSunbather(*model)) continue;
            return id;
        }
    }
    return in.testUsedOccupations ? -1 : 7;
}

int PopulationGroups::ChooseGangOccupation(unsigned gang, unsigned worldZone, bool pedOverride,
                                           CrtRandom& random) const {
    if (gang >= 10 || worldZone >= 3) return -1;
    const auto& base = peds_[TranslatePedGroup(gang + 18, 0)];
    const auto& group = peds_[TranslatePedGroup(gang + 18, worldZone)];
    if (pedOverride) return group.models[0];
    // The native zero-count path divides by zero. Reject it without consuming random numbers.
    if (!base.count) return -1;
    const int offset = random.Next() % base.count;
    const bool forward = ((random.Next() >> 4) & 1) != 0;
    for (int i = 0; i < base.count; ++i) {
        const int index = (forward ? i + offset : base.count - i + offset) % base.count;
        const int id = group.models[index];
        if (IsLoaded(id)) return id;
    }
    return -1;
}
}
