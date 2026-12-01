#include "PopCycle.h"
#include <algorithm>
#include <numeric>

namespace sa {
int PopCycle::PickARandomGroupOfOtherPeds(const TheZones& zones, CrtRandom& random) const {
    const auto* info = state_.infoZone ? zones.GetZoneInfo(*state_.infoZone) : nullptr;
    const auto* entry =
        info ? Entry(state_.timeIndex, state_.weekIndex, info->PopulationType()) : nullptr;
    if (!entry) return -1;
    int weight = int((float(random.Next()) * (1.0f / 32768.0f)) * 100.0f);
    for (unsigned group = 0; group < entry->groups.size(); ++group) {
        if (entry->groups[group] >= weight) return int(group);
        weight -= entry->groups[group];
    }
    return -1;
}

int PopCycle::PickGangToCreateMembersOf(const TheZones& zones, const PopulationCounts& counts,
                                        bool cheat, CrtRandom& random) const {
    if (cheat) return 7 - int((float(random.Next()) * (1.0f / 32768.0f)) * -8.0f);
    const auto* info = state_.infoZone ? zones.GetZoneInfo(*state_.infoZone) : nullptr;
    if (!info) return 0;
    const int sum = std::accumulate(info->gangDensity.begin(), info->gangDensity.end(), 0);
    if (sum <= 0) return 0;
    const float densityInverse = 1.0f / float(sum), countInverse = 1.0f / state_.gangPeds;
    float best = 0.0f;
    int result = 7;
    for (unsigned gang = 0; gang < 10; ++gang) {
        const float score = float(info->gangDensity[gang]) * densityInverse -
                            float(counts.gangs[gang]) * countInverse;
        if (score > best) {
            best = score;
            result = int(gang) + 7;
        }
    }
    return result;
}

bool PopCycle::IsRaceAllowedInCurrentZone(const TheZones& zones, unsigned race) const {
    if (!race) return true;
    const auto* info = state_.infoZone ? zones.GetZoneInfo(*state_.infoZone) : nullptr;
    if (!info) return false;
    const unsigned shift = (race - 1) & 31;
    return (info->PopulationRaces() & ((1u << shift) & 255u)) != 0;
}
bool PopCycle::PedIsAcceptableInCurrentZone(const PopulationModel& model, bool allowed,
                                            const TheZones& zones) const {
    return state_.infoZone && (allowed || IsRaceAllowedInCurrentZone(zones, unsigned(model.race)));
}
bool PopCycle::IsPedAppropriateForCurrentZone(int id, unsigned worldZone,
                                              const PopulationGroups& groups,
                                              const TheZones& zones) const {
    const auto* model = groups.Model(id);
    const auto* info = state_.infoZone ? zones.GetZoneInfo(*state_.infoZone) : nullptr;
    const auto* entry =
        info ? Entry(state_.timeIndex, state_.weekIndex, info->PopulationType()) : nullptr;
    if (!state_.infoZone || !model || !entry ||
        !IsRaceAllowedInCurrentZone(zones, unsigned(model->race)))
        return false;
    for (unsigned group = 0; group < 18; ++group) {
        if (!entry->groups[group]) continue;
        const int translated = PopulationGroups::TranslatePedGroup(group, worldZone);
        const auto* row = translated >= 0 ? groups.PedGroup(unsigned(translated)) : nullptr;
        if (row && std::find(row->models.begin(), row->models.begin() + row->count, id) !=
                       row->models.begin() + row->count)
            return true;
    }
    return false;
}

PopulationSelection PopCycle::FindNewPedType(const TheZones& zones, const PopulationGroups& groups,
                                             const PedSelectionInputs& in,
                                             CrtRandom& random) const {
    const auto* info = state_.infoZone ? zones.GetZoneInfo(*state_.infoZone) : nullptr;
    if (!info) return {};
    if (in.policeStation && int((float(random.Next()) * (1.0f / 32768.0f)) * 100.0f) < 70)
        return {true, 6, 0};
    float dealer = state_.dealerPeds - float(in.counts.dealers);
    float gangCount = 0.0f;
    for (int count : in.counts.gangs)
        gangCount += float(count);
    float gang = in.onlyGangs ? 50.0f : state_.gangPeds - gangCount;
    if (in.dontCreateGangs || in.noGangs) gang = -10.0f;
    float cop = state_.copPeds - float(in.counts.cops);
    if (in.gangWarActive || in.dontCreateCops || in.noCops || info->NoCops()) cop = -10.0f;
    float other = state_.otherPeds - float(in.counts.civilianMale + in.counts.civilianFemale);
    for (float* chance : {&other, &cop, &dealer, &gang})
        if (*chance < 2.0f) *chance = (float(random.Next()) * (1.0f / 32767.0f)) * *chance;
    if (in.civilian.currentArea != 0) dealer = -10.0f;
    PopulationSelection result;
    for (;;) {
        const float best = std::max(std::max(dealer, gang), std::max(cop, other));
        if (!(best > 0.0f)) return result;
        if (best == dealer) {
            result.type = 17;
            result.model = -1;
            const auto* row = groups.PedGroup(52);
            for (unsigned i = 0; i < row->count; ++i)
                if (groups.IsLoaded(row->models[i])) result.model = row->models[i];
            if (result.model >= 0) {
                result.success = true;
                return result;
            }
            dealer = 0.0f;
        } else if (best == gang) {
            result.type =
                PickGangToCreateMembersOf(zones, in.counts, in.gangsControlStreets, random);
            result.model =
                result.type
                    ? groups.ChooseGangOccupation(unsigned(result.type - 7), in.worldZone,
                                                  in.gangPedOverride[result.type - 7], random)
                    : -1;
            if (result.model >= 0) {
                result.success = true;
                return result;
            }
            if (in.onlyGangs) return result;
            gang = 0.0f;
        } else if (best == cop) return {true, 6, 0};
        else {
            result.model = groups.ChooseCivilianOccupation(in.civilian, *this, zones);
            if (result.model < 0 || result.model == 7) return result;
            return {true, groups.Model(result.model)->pedType, result.model};
        }
    }
}
}
