#include "TrafficOccupants.h"

#include <algorithm>

namespace sa {
namespace {
bool Inside(const TrafficCrew& crew, int model) {
    if (crew.driver && crew.driver->model == model) return true;
    for (unsigned i = 0; i < 3; ++i)
        if (crew.passengers[i] && crew.passengers[i]->model == model) return true;
    return false;
}
int DefaultCop(const PopulationGroups& groups, unsigned level) {
    constexpr std::array models{283, 280, 281, 282, 284};
    if (level < 4 && groups.IsLoaded(models[level])) return models[level];
    for (int model : models)
        if (groups.IsLoaded(model)) return model;
    return -1;
}

struct PedModelChoice {
    int model, type;
    bool checkRenderObject{};
};

PedModelChoice VehiclePed(const TrafficOccupantInputs& in, const TrafficCrew& crew,
                         const PopCycle& cycle, const TheZones& zones,
                         const PopulationGroups& groups, CrtRandom& random) {
    switch (in.vehicleModel) {
    case 407: {
        constexpr std::array models{-1, 277, 279, 278};
        return {models[in.currentLevel % 4], 19};
    }
    case 416: {
        constexpr std::array models{-1, 274, 276, 275};
        return {models[in.currentLevel % 4], 18};
    }
    case 427:
        return {2, 6};
    case 430:
    case 497:
    case 596:
    case 597:
    case 598:
    case 599:
        return {0, 6};
    case 432:
    case 433:
        return {5, 6};
    case 490:
        return {4, 6};
    case 523:
        return {1, 6};
    case 570:
        return {groups.ChooseCivilianOccupation(in.civilian, cycle, zones), -1};
    default:
        if (in.rating >= 14 && in.rating <= 23)
            return {groups.ChooseGangOccupation(unsigned(in.rating - 14), in.worldZone,
                                               in.gangOverride[in.rating - 14], random),
                    in.rating - 7, true};
        return {TrafficOccupants::ChooseCivilianOccupationForVehicle(in, crew, cycle, zones, groups),
                -1, true};
    }
}
}

int TrafficOccupants::FindSpecificDriverModelForCar(int model, unsigned level,
                                                    const PopulationGroups& groups,
                                                    CrtRandom& random) {
    switch (model) {
    case 409:
        return 255;
    case 423:
        return 264;
    case 428:
        return 71;
    case 448:
        return 155;
    case 481:
        return 23;
    case 463: {
        const int choice = int((float(random.Next()) * (1.f / 32768.f)) * 3.f);
        return choice == 0 ? 247 : choice == 1 ? 248 : -1;
    }
    case 420:
    case 438: {
        constexpr std::array models{262, 261, 220, 234, 182, 206};
        cabDriverIndex = std::clamp(cabDriverIndex, 0, 5);
        const auto* last = groups.Model(models[cabDriverIndex]);
        if ((!last || (!last->loaded && !last->streamingState)) && level > 0 && level < 4)
            cabDriverIndex =
                int(level * 2) - int((float(random.Next()) * (1.f / 32768.f)) * -2.f) - 2;
        return models[cabDriverIndex];
    }
    default:
        return -1;
    }
}

std::vector<int> TrafficOccupants::LoadSpecificDriverModelsForCar(int model, unsigned level,
                                                                  const PopulationGroups& groups,
                                                                  CrtRandom& random) {
    if (model == 463) return {247, 248};
    const int driver = FindSpecificDriverModelForCar(model, level, groups, random);
    return driver >= 0 ? std::vector<int>{driver} : std::vector<int>{};
}

int TrafficOccupants::ChooseCivilianOccupationForVehicle(const TrafficOccupantInputs& in,
                                                         const TrafficCrew& crew,
                                                         const PopCycle& cycle,
                                                         const TheZones& zones,
                                                         const PopulationGroups& groups) {
    for (int duplicatePass = 0; duplicatePass < 2; ++duplicatePass) {
        for (int references = 0; references <= 4; ++references) {
            for (int id : in.civilian.loadedPeds) {
                const auto* model = groups.Model(id);
                if (!model || !model->loaded ||
                    (references != 4 && model->references != references))
                    continue;
                if (!in.themeCheat) {
                    if (!cycle.PedIsAcceptableInCurrentZone(*model, in.zoneStreamingAllowed, zones))
                        continue;
                    const auto mask = 1u << (unsigned(in.vehicleClass) & 31);
                    if (!(model->carsCanDriveMask & mask)) continue;
                }
                if (in.mustBeMale && model->pedType != 4) continue;
                if (duplicatePass || !Inside(crew, id)) return id;
            }
        }
    }
    return 7;
}

InCarPed TrafficOccupants::AddPedInCar(const TrafficOccupantInputs& in, const TrafficCrew& crew,
                                       int seat, const PopCycle& cycle, const TheZones& zones,
                                       const PopulationGroups& groups, CrtRandom& random) {
    int model = FindSpecificDriverModelForCar(in.vehicleModel, in.currentLevel, groups, random);
    int type = -1;
    bool regular = false;
    if (seat != -1 || model < 0 || !groups.IsLoaded(model)) {
        const auto choice = VehiclePed(in, crew, cycle, zones, groups, random);
        model = choice.model;
        type = choice.type;
        regular = choice.checkRenderObject;
    }
    if (model < 0) model = 7;
    if (type < 0) {
        const auto* m = groups.Model(model);
        type = m ? m->pedType : 4;
    }
    if (regular && (!groups.Model(model) || !groups.Model(model)->hasRenderObject)) {
        model = 7;
        type = groups.Model(7) ? groups.Model(7)->pedType : 4;
    }
    InCarPed ped{model, in.criminal ? 20 : type, model, type, seat};
    if (type == 6 && model >= 0 && model <= 7) {
        constexpr std::array cops{-1, 284, 285, 285, 286, 287, 6, 283};
        ped.model = model == 0 ? DefaultCop(groups, in.currentLevel) : cops[model];
    }
    // SetUpDriver passes seatNumber=0 to AddPedInCar, even though it creates the driver.
    ped.door = in.bus      ? 8
               : seat <= 0 ? (in.vehicleType == 9 || in.tandemSeats ? 11 : 8)
               : seat == 1 ? 11
               : seat == 2 ? 9
                           : -1;
    return ped;
}
}
