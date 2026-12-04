// CPopulation ped creation and removal, from the gta_sa.exe 1.0 US disassembly
// (AddToPopulation 0x614720, GeneratePedCreationCoors 0x44E790, TakeWidthIntoAccountForCoors
// 0x44DA30) and gta-reversed (Population.cpp: Update, ManagePed, PedCreationDistMultiplier).
#include "Population.h"

#include "Collision.h"
#include "PedAttractorUse.h"

#include "MapData.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <tuple>
#include <utility>

namespace sa {
namespace {

const PathNode* Node(const PathFind& paths, PathNodeAddress address) { return paths.GetPathNode(address); }
unsigned Density(const PathNode& node) { return (node.flags >> 16) & 15; }

}

std::optional<PedCreationCoors> GeneratePedCreationCoors(const PathFind& paths, float x, float y, float minDist,
                                                         float maxDist, float minDistOffscreen,
                                                         float maxDistOffscreen, bool allowSwitchedOff,
                                                         const PopulationWorld& world, CrtRandom& random,
                                                         bool* failedOnGround) {
    if (failedOnGround) {
        *failedOnGround = false;
    }
    // rand() & 0xFFFF, / 32768 x 15, truncated (ftol).
    const auto threshold = static_cast<unsigned>(static_cast<float>(random.Next() & 0xFFFF) * (1.0f / 32768.0f) * 15.0f);
    const float outer = (maxDist + 30.0f) * (maxDist + 30.0f);
    const int region = PathFind::FindRegionForCoors({x, y, 0.0f});
    const auto& areas = paths.Areas();
    if (region < 0 || region >= static_cast<int>(areas.size())) {
        return std::nullopt;
    }
    const auto& area = areas[static_cast<std::size_t>(region)];
    for (int attempt = 0; attempt < 300; ++attempt) {
        if (!area.loaded || area.pedestrianNodes == 0) {
            continue;
        }
        const auto index = static_cast<std::size_t>((random.Next() >> 6) % static_cast<int>(area.pedestrianNodes)) +
                           area.vehicleNodes;
        const PathNode& node = area.nodes[index];
        const Vector3 nodeAt = node.Position();
        const float nodeDistance2 = (nodeAt.y - y) * (nodeAt.y - y) + (nodeAt.x - x) * (nodeAt.x - x);
        if (!(nodeDistance2 < outer) || Density(node) <= threshold) {
            continue;
        }
        const unsigned links = node.NumLinks();
        // 0x44E97E: FSQRT of the node's distance is stored back over the squared distance
        // (local [ESP+0x20]) on every link that passes the checks above, so the second such link
        // compares sqrt(sqrt(d^2)) with maxDist, the third the fourth root, and so on. Kept as
        // in the executable: a far node's later links get their five tries.
        float nodeDistance = nodeDistance2;
        for (unsigned link = 0; link < links; ++link) {
            const auto linkIndex = static_cast<std::size_t>(node.baseLink) + link;
            if (linkIndex < area.intersectionFlags.size() && (area.intersectionFlags[linkIndex] & 1)) {
                continue;
            }
            const PathNodeAddress otherAddress = area.links[linkIndex];
            if (otherAddress.area >= 64) {
                continue;
            }
            const PathNode* other = Node(paths, otherAddress);
            if (!other) {
                continue;
            }
            if ((node.SwitchedOff() || other->SwitchedOff()) && !allowSwitchedOff) {
                continue;
            }
            if (Density(*other) <= threshold) {
                continue;
            }
            nodeDistance = std::sqrt(nodeDistance);
            const Vector3 otherAt = other->Position();
            const float otherDistance2 = (otherAt.y - y) * (otherAt.y - y) + (otherAt.x - x) * (otherAt.x - x);
            if (!(nodeDistance < maxDist) && !(std::sqrt(otherDistance2) < maxDist)) {
                continue;
            }
            for (int attemptOnLink = 0; attemptOnLink < 5; ++attemptOnLink) {
                const float fraction = static_cast<float>(random.Next() & 0xFF) * 0.00390625f;
                const Vector3 point{otherAt.x * fraction + nodeAt.x * (1.0f - fraction),
                                    otherAt.y * fraction + nodeAt.y * (1.0f - fraction),
                                    otherAt.z * fraction + nodeAt.z * (1.0f - fraction)};
                const float dx = point.x - x, dy = point.y - y;
                const float distance = std::sqrt(dx * dx + dy * dy);
                bool accept;
                if (world.isSphereVisible && world.isSphereVisible(point, 2.0f)) {
                    accept = distance > minDist && distance < maxDist;
                } else {
                    accept = distance > minDistOffscreen && distance < maxDistOffscreen && (random.Next() & 1);
                }
                if (!accept) {
                    continue;
                }
                const auto ground = world.groundZ ? world.groundZ({point.x, point.y, point.z + 2.0f}) : std::nullopt;
                if (!ground) {
                    continue;
                }
                if (std::fabs(*ground - point.z) > 3.0f) {
                    if (failedOnGround) {
                        *failedOnGround = true;
                    }
                    return std::nullopt;
                }
                PedCreationCoors result;
                result.position = {point.x, point.y, *ground};
                result.first = node.address;
                result.second = other->address;
                result.fraction = fraction;
                return result;
            }
        }
    }
    return std::nullopt;
}

void TakeWidthIntoAccountForCoors(const PathFind& paths, PathNodeAddress first, PathNodeAddress second,
                                  std::uint16_t randomValue, float& x, float& y) {
    const PathNode* a = Node(paths, first);
    const PathNode* b = Node(paths, second);
    if (!a || !b) {
        return;
    }
    const int width = std::min(a->width, b->width);
    const int value = static_cast<std::int16_t>(randomValue);
    x += static_cast<float>(((value & 15) - 7) * width) * 0.00775f;
    y += static_cast<float>((((value >> 4) & 15) - 7) * width) * 0.00775f;
}

void LoadPedModels(std::string_view ideText, const PedStats& stats, std::vector<PopulationModel>& out) {
    bool inPeds = false;
    std::size_t start = 0;
    while (start < ideText.size()) {
        auto end = ideText.find('\n', start);
        if (end == std::string_view::npos) {
            end = ideText.size();
        }
        const std::string line = LoadLine(ideText.substr(start, end - start));
        start = end + 1;
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::vector<std::string> fields;
        for (std::size_t i = 0; i < line.size();) {
            while (i < line.size() && line[i] == ' ') {
                ++i;
            }
            const auto from = i;
            while (i < line.size() && line[i] != ' ') {
                ++i;
            }
            if (i > from) {
                fields.emplace_back(line.substr(from, i - from));
            }
        }
        if (!inPeds) {
            inPeds = line.rfind("peds", 0) == 0;
            continue;
        }
        if (line.rfind("end", 0) == 0) {
            inPeds = false;
            continue;
        }
        if (fields.size() < 8) {
            continue;
        }
        PopulationModel model;
        model.id = std::atoi(fields[0].c_str());
        model.name = fields[1];
        model.pedType = PedTypes::FindPedType(fields[3]);
        model.pedStat = static_cast<int>(stats.GetPedStatType(fields[4]));
        model.animGroupName = fields[5];
        const auto mask = std::strtoul(fields[6].c_str(), nullptr, 16);
        model.onFootEligible = (mask & 0x1000) != 0;
        model.carsCanDriveMask = static_cast<std::uint16_t>(mask);
        // FindPedRaceFromName: the first of the first two letters that names a race.
        model.race = 0;
        for (std::size_t i = 0; i < 2 && i < model.name.size(); ++i) {
            const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(model.name[i])));
            const int race = c == 'B' ? 1 : c == 'H' ? 4 : (c == 'O' || c == 'I') ? 3 : c == 'W' ? 2 : -1;
            if (race >= 0) {
                model.race = race;
                break;
            }
        }
        out.push_back(std::move(model));
    }
}

float Population::PedCreationDistMultiplier(float vehicleSpeed2D) {
    if (vehicleSpeed2D < 0.0f) {
        return 1.0f;
    }
    return std::clamp(vehicleSpeed2D - 0.1f + 1.0f, 1.0f, 1.5f);
}

float Population::PedBudget(const PopCycleState& cycle, std::uint8_t currArea, bool fewerPeds, float density) {
    // 0x6148D1: fild MaxNumberOfPedsInUse, keep it when below the popcycle sum.
    float budget = static_cast<float>(kMaxNumberOfPedsInUse);
    const float sum = cycle.otherPeds + cycle.copPeds + cycle.gangPeds + cycle.dealerPeds;
    if (!(budget < sum)) {
        budget = sum;
    }
    if (currArea != 0) {
        budget = static_cast<float>(kNumberOfPedsInUseInterior);
    }
    return (fewerPeds ? 0.6f : 1.0f) * density * budget;
}

std::int32_t StepPedClumpAlpha(std::int32_t alpha, bool fadeOut) {
    if (fadeOut) {
        // 0x5E8E60: sub eax, 8; jns, else 0.
        alpha -= 8;
        return alpha < 0 ? 0 : alpha;
    }
    // 0x5E8E69: below 255, add 16 and clamp to 255.
    if (alpha < 255) {
        alpha += 16;
        if (alpha > 255) {
            alpha = 255;
        }
    }
    return alpha;
}

bool IsPositionClearForPed(const Vector3& point, float radius, const std::vector<PlacementEntity>& entities) {
    if (radius == -1.0f) {
        radius = 0.75f;
    }
    // 0x565000 with the 2D flag: sqrt(dx^2 + dy^2) < the entity's radius + radius. The count
    // stops at maxNum (2); the caller only asks whether it stayed zero.
    for (const auto& entity : entities) {
        const float dx = point.x - entity.boundCentre.x;
        const float dy = point.y - entity.boundCentre.y;
        if (std::sqrt(dx * dx + dy * dy) < entity.boundRadius + radius) {
            return false;
        }
    }
    return true;
}

bool IsInClearAreaRadius(const Vector3& position, const Vector3& centre, float radius) {
    const float dy = position.y - centre.y;
    const float dx = position.x - centre.x;
    return dy * dy + dx * dx < radius * radius;
}

void Population::ForgetPed(const PopulationPed& ped, PopulationGroups& groups) {
    // CPopulation::RemovePed deletes the ped: CEntity::DeleteRwObject releases its model
    // (CBaseModelInfo::RemoveRef) and ~CPed deregisters it from its attractor.
    if (auto* model = groups.Model(ped.model)) {
        --model->references;
    }
    if (ped.attractorEntity >= 0) {
        attractors_.DeregisterPed(ped.id);
    }
    removed_.push_back(ped.id);
}

std::int32_t Population::GeneratePedsAtAttractors(const PopulationInputs& inputs, const GenerateAtAttractorsInputs& at,
                                                  PopulationGroups& groups, const PopCycle& cycle, const TheZones& zones,
                                                  const PopulationWorld& world, CrtRandom& random,
                                                  std::vector<PopulationSpawn>& out) {
    if (!world.findAttractorEntities) {
        unported |= kUnportedAttractors;
        return 0;
    }
    GenerateAtAttractorsSteps steps;
    steps.findEntities = world.findAttractorEntities;
    steps.hasEmptySlot = [this](const AttractorEntity& entity, std::int32_t effect) {
        return attractors_.HasEmptySlot(entity.key, effect, entity.effects[static_cast<std::size_t>(effect)]);
    };
    steps.isSphereVisible = [&world](const Vector3& point, float radius) {
        return world.isSphereVisible && world.isSphereVisible(point, radius);
    };
    steps.chooseCivilianOccupation = [&](std::string_view script) {
        // 0x615BDB: ChooseCivilianOccupation(false, false, -1, -1, -1, true, true, true, script).
        CivilianOccupationInputs in = inputs.selection.civilian;
        in.mustBeMale = false;
        in.mustBeFemale = false;
        in.animGroup = -1;
        in.excludedModel = -1;
        in.compatibleStat = -1;
        in.onlyOnFoot = true;
        in.testUsedOccupations = true;
        in.atAttractor = true;
        in.hasAttractorScript = true;
        in.attractorScript = script;
        return groups.ChooseCivilianOccupation(in, cycle, zones);
    };
    steps.defaultCopModel = [&inputs] { return inputs.defaultCopModel; };
    steps.pedType = [&groups](std::int32_t model) {
        const PopulationModel* info = groups.Model(model);
        return info ? info->pedType : 0;
    };
    std::vector<Vector3> positions;
    steps.addPedAtAttractor = [&](std::int32_t model, const AttractorEntity& entity, std::int32_t effect,
                                  const Vector3& effectPosition, std::int32_t decisionMaker) {
        // CPopulation::AddPedAtAttractor (0x614210).
        const PedAttractorEffect& fx = entity.effects[static_cast<std::size_t>(effect)];
        positions.clear();
        for (const PopulationPed& ped : peds_) {
            positions.push_back(ped.position);
        }
        if (world.otherPedPositions) {
            world.otherPedPositions(positions);
        }
        PopulationModel* info = groups.Model(model);
        AddPedAtAttractorSteps add;
        add.queueTailArrived = [&] { return attractors_.HasQueueTailArrivedAtSlot(entity.key, effect, fx); };
        add.addPed = [](std::int32_t, std::int32_t, const Vector3&) { return true; };
        add.findZCoorForPed = world.findZCoorForPed;
        // SetCharCreatedBy(1), the decision maker and the wander task are the host's; the
        // CEventAttractor of bUseAttractorInstantly registers the ped with the attractor at once.
        const auto placed = sa::AddPedAtAttractor(model, info ? info->pedType : 0, fx, entity.matrix, effectPosition,
                                                  positions, decisionMaker, add);
        if (!placed) {
            return false;
        }
        PopulationPed ped;
        ped.id = nextId_++;
        ped.model = model;
        ped.pedType = info ? info->pedType : 0;
        ped.position = placed->position;
        ped.heading = placed->heading;
        ped.timeTillWeNeedThisPed = inputs.timeInMs + (ped.pedType == 6 ? 10000u : 4000u);
        ped.attractorEntity = entity.key;
        ped.attractorEffect = effect;
        // AddToPopulation's SetClumpAlpha(0) is not on this path: the clump keeps 255.
        if (info) {
            ++info->references;
        }
        attractors_.RegisterPed(entity.key, effect, fx, ped.id);
        // The CEventAttractor of bUseAttractorInstantly: CPedAttractor::RegisterPed (0x5EEE30) at
        // the slot of the arrived peds and CTaskComplexGoToAttractor's instant placement (0x670420).
        // The exe does it at the ped's first event scan of the frame; here at once (the rand()
        // draws come before the rest of the frame's).
        if (IsAttractorUsePorted(fx.attractorType)) {
            const std::int32_t slot = attractors_.PedsAt(entity.key, effect) - 1;
            if (const auto arrival = InstantAttractorArrival(fx, entity.matrix, slot, shelterDisplacements_, random,
                                                             world.findZCoorForPed)) {
                ped.position = arrival->position;
                ped.heading = arrival->heading;
                ped.usingAttractor = true;
                ped.attractorType = fx.attractorType;
                ped.attractorPosition = TransformPoint(entity.matrix, fx.position);
            }
        } else {
            // CTaskComplexUseAttractor of the ATM, stop, pizza, script, look-at and park
            // attractors (and their queues) is not ported: the ped stands at the effect and its
            // wander task takes it on.
            unported |= kUnportedAttractorUse;
        }
        peds_.push_back(ped);
        out.push_back(PopulationSpawn{ped.id, ped.model, ped.pedType, ped.position, ped.heading});
        return true;
    };
    return sa::GeneratePedsAtAttractors(at, steps, random);
}

bool Population::LeaveAttractor(std::int32_t pedId, CrtRandom& random) {
    PopulationPed* ped = nullptr;
    for (PopulationPed& candidate : peds_) {
        if (candidate.id == pedId) {
            ped = &candidate;
            break;
        }
    }
    if (!ped || !ped->usingAttractor) {
        return false;
    }
    if (ped->attractorType == attractor_type::kShelter) {
        // CPedShelterAttractor::BroadcastDeparture (0x5EF570). Every ped of the registry arrived
        // at once (bUseAttractorInstantly), so none is still on its way to be re-tasked.
        ShelterAttractor shelter;
        shelter.position = ped->attractorPosition;
        for (const std::int32_t arrived : attractors_.Peds(ped->attractorEntity, ped->attractorEffect)) {
            shelter.arrived.push_back(static_cast<std::uint32_t>(arrived));
        }
        ShelterDepartureServices services;
        services.allocateTask = [this]() -> std::optional<std::uint32_t> {
            unported |= kUnportedAttractorUse; // CTaskComplexGoToAttractor of a ped on its way
            return std::nullopt;
        };
        services.initializeTask = [](std::uint32_t, const ShelterTaskRequest&) {};
        services.assignTask = [](std::uint32_t, std::optional<std::uint32_t>) {};
        ShelterBroadcastDeparture(shelter, shelterDisplacements_, static_cast<std::uint32_t>(ped->id), random, services);
    }
    // CPedAttractor::BroadcastDeparture (0x5EF160) for a seat or step: the arrived ped leaves,
    // nobody is on the way. The manager deletes an attractor left without peds (0x5EC660).
    attractors_.DeregisterPed(ped->id);
    ped->usingAttractor = false;
    ped->attractorEntity = -1;
    ped->attractorEffect = -1;
    return true;
}

std::int32_t Population::ClearArea(const Vector3& centre, float radius, PopulationGroups& groups,
                                   const std::function<bool(const PopulationPed&)>& keep) {
    std::int32_t cleared = 0;
    for (auto it = peds_.begin(); it != peds_.end();) {
        if (!IsInClearAreaRadius(it->position, centre, radius) || (keep && keep(*it))) {
            ++it;
            continue;
        }
        ForgetPed(*it, groups);
        it = peds_.erase(it);
        ++cleared;
    }
    return cleared;
}

bool Population::ManagePed(PopulationPed& ped, const PopulationInputs& inputs) const {
    // 0x611FD7: CPed::CanBeDeleted is false for a follower of the player's group.
    if (ped.playerGroupFollower) {
        return true;
    }
    // Dead peds (0x61201F) need the ped damage state of random peds, which the population does
    // not hold yet; the host sets fadeOut for nothing else.
    // 0x612055: a ped faded out completely is removed.
    if (ped.fadeOut && ped.alpha == 0) {
        return false;
    }
    const float dx = ped.position.x - inputs.playerCentre.x, dy = ped.position.y - inputs.playerCentre.y;
    float distance = std::sqrt(dx * dx + dy * dy) * ped.removalDistMultiplier;
    // Gang peds (types 7..16) go 30 m earlier (0x858CA4).
    if (ped.pedType >= 7 && ped.pedType <= 16) {
        distance -= 30.0f;
    }
    // 0x6120F2: PedCreationDistMultiplier x TheCamera.m_fGenerationDistMultiplier x 65 (0x866C14),
    // and without bCullExtraFarAway also x 54.5 (0x858FF4); then x 25 (0x858FE8).
    const float multiplier = PedCreationDistMultiplier(inputs.vehicleSpeed2D);
    const bool keep = distance <= multiplier * inputs.generationDistMultiplier * 65.0f &&
                      (ped.cullExtraFarAway || distance <= multiplier * inputs.generationDistMultiplier * 54.5f);
    if (!keep) {
        if (ped.onScreen) {
            ped.fadeOut = true;
            return true;
        }
        return false;
    }
    if (distance <= multiplier * 25.0f || ped.onScreen) {
        ped.timeTillWeNeedThisPed = inputs.timeInMs + (ped.pedType == 6 ? 10000u : 4000u);
        return true;
    }
    if (inputs.timeInMs > ped.timeTillWeNeedThisPed) {
        return inputs.cameraLookingAround;
    }
    return true;
}

std::pair<std::int32_t, std::int32_t> ChooseCivilianCoupleOccupations(const CivilianOccupationInputs& inputs,
                                                                     unsigned worldZone, const PopulationGroups& groups,
                                                                     const PopCycle& cycle, const TheZones& zones,
                                                                     CrtRandom& random) {
    // 0x613180: a man and a woman. In San Fierro (CWeather::WeatherRegion 2, world zone 1) on
    // rand() & 0x10 the sexes are not asked for (rand() & 0x20 clear) or both are asked for, which
    // no model is (rand() & 0x20 set: no couple).
    bool male = true, female = false;
    if (worldZone == 1 && (random.Next() & 0x10) != 0) {
        if ((random.Next() & 0x20) == 0) {
            male = false;
            female = false;
        } else {
            male = true;
            female = true;
        }
    }
    CivilianOccupationInputs in = inputs;
    in.mustBeMale = male;
    in.mustBeFemale = female;
    in.animGroup = -1;
    in.excludedModel = -1;
    in.compatibleStat = -1;
    in.onlyOnFoot = false;
    in.testUsedOccupations = true;
    in.atAttractor = false;
    const std::int32_t first = groups.ChooseCivilianOccupation(in, cycle, zones);
    std::int32_t second = -1;
    if (first > -1) {
        in.mustBeMale = female;
        in.mustBeFemale = male;
        in.excludedModel = first;
        in.compatibleStat = groups.Model(first) ? groups.Model(first)->pedStat : -1;
        second = groups.ChooseCivilianOccupation(in, cycle, zones);
    }
    if (second > -1) {
        // Skaters (stat 40) pair only with skaters.
        const bool firstSkater = groups.Model(first) && groups.Model(first)->pedStat == 40;
        const bool secondSkater = groups.Model(second) && groups.Model(second)->pedStat == 40;
        if (firstSkater == secondSkater) {
            return {first, second};
        }
    }
    return {-1, -1};
}

bool Population::AddToPopulation(const PopulationInputs& inputs, const PopCycleState& cycle, float minDist,
                                 float maxDist, float minDistOffscreen, float maxDistOffscreen,
                                 const AddToPopulationSteps& steps, PopulationGroups& groups,
                                 const PopulationWorld& world, CrtRandom& random, std::vector<PopulationSpawn>& out) {
    // 0x61477A: the call at 0x4439C0 or the ReducedTraffic cheat (0x614783) returns at once.
    if (inputs.dontCreateCivilians || inputs.reducedTraffic) {
        return false;
    }
    // 0x6147CC: at wanted level 3 and more the exe may force a cop instead of FindNewPedType.
    if (inputs.wantedLevel > 2) {
        unported |= kUnportedForcedCops;
    }
    // 0x6148D1..0x614938: the budget and the comparison with ms_nTotalPeds.
    const float budget = PedBudget(cycle, inputs.currArea, inputs.fewerPeds, inputs.pedDensityMultiplier);
    const bool belowBudget = static_cast<float>(TotalPeds() + inputs.extraPeds) < budget;
    if (!belowBudget) {
        return false;
    }
    // Above z 950 no gangs and no cops.
    const bool high = inputs.playerCentre.z > 950.0f;
    const PopulationSelection chosen = steps.findNewPedType(high, high);
    if (!chosen.success) {
        return true;
    }
    std::int32_t type = chosen.type;
    const std::int32_t model = chosen.model;
    std::int32_t coupleFirst = -1, coupleSecond = -1;
    if (type == 4 || type == 5) {
        // CGeneral::GetRandomNumberInRange(0.0f, 1.0f) (0x41BD90): rand() x 1/32767 (0x858C7C),
        // compared with 0.9 (0x858C20); the game runs the x87 at 24-bit precision.
        const float roll = static_cast<float>(random.Next()) * 3.0518509447574615e-05f;
        if (0.9f < roll) {
            std::tie(coupleFirst, coupleSecond) = steps.chooseCoupleOccupations();
            if (coupleFirst == -1 || coupleSecond == -1) {
                return true;
            }
            const PopulationModel* first = groups.Model(coupleFirst);
            type = first ? first->pedType : type;
        }
    }
    // CPopulation::m_AllRandomPedsThisType (0x8D2534) stays -1 (no ped type is forced).
    const bool gang = type >= 7 && type <= 16;
    if (gang) {
        // 0x610DB0: the group size, 1 + (rand() & 0xFFFF) / 32768 x (5 - 1), truncated; it only
        // feeds PlaceGangMembers, which is not ported.
        random.Next();
        // Gang members appear 30 m (0x858CA4) further out.
        minDist += 30.0f;
        maxDist += 30.0f;
    }
    const bool allowSwitchedOff = type == 6 && inputs.wantedLevel > 0;
    const auto coors = steps.generateCoors(minDist, maxDist, minDistOffscreen, maxDistOffscreen, allowSwitchedOff);
    if (!coors) {
        return true;
    }
    // 0x614B2E: the lower node density against rand() & 15, then the sideways offset.
    const unsigned density = std::min(steps.nodeDensity(coors->second), steps.nodeDensity(coors->first));
    if (static_cast<unsigned>(random.Next() & 15) > density) {
        return true;
    }
    Vector3 position = coors->position;
    steps.takeWidth(coors->first, coors->second, static_cast<std::uint16_t>(random.Next()), position.x, position.y);
    const float multiplier = PedCreationDistMultiplier(inputs.vehicleSpeed2D);
    const auto addPed = [&](std::int32_t pedType, std::int32_t pedModel, const Vector3& at) {
        PopulationPed ped;
        ped.id = nextId_++;
        // SetClumpAlpha(clump, 0); CPed::ProcessControl fades it in.
        ped.alpha = 0;
        ped.model = pedModel;
        ped.pedType = pedType;
        ped.position = at;
        ped.timeTillWeNeedThisPed = inputs.timeInMs + (pedType == 6 ? 10000u : 4000u);
        // CPopulation::AddPed's new CPed: CEntity::CreateRwObject -> CClumpModelInfo::CreateInstance
        // (0x4C5140) -> CBaseModelInfo::AddRef (0x4C4BA0). ChooseCivilianOccupation (0x612F90)
        // tries the loaded models with the fewest references first, and StreamZoneModels
        // (0x40A560) only replaces a ped slot whose model has none, so every living ped holds one.
        if (auto* info = groups.Model(pedModel)) {
            ++info->references;
        }
        peds_.push_back(ped);
        out.push_back(PopulationSpawn{ped.id, ped.model, ped.pedType, ped.position, ped.heading});
    };
    const auto loaded = [&groups](std::int32_t id) {
        const PopulationModel* info = groups.Model(id);
        return info && info->hasRenderObject; // CBaseModelInfo::m_pRwObject (+0x1C)
    };
    if (gang) {
        // 0x614BA4: gang members, a couple's as well, go to PlaceGangMembers (0x6117D0) ->
        // CPedGroupPlacer::PlaceGroup (0x5FD810), which is not ported: one member of the chosen
        // model at the spot, through the single ped's checks below.
        unported |= kUnportedGangGroup;
        coupleFirst = coupleSecond = -1;
    }
    if (coupleFirst >= 0 && coupleSecond >= 0) {
        // The couple (0x614BDC). LaRiotsActiveHere would return here; the riots are not ported.
        // A visible spot (1.5 m sphere) nearer the player ped than 42.5 m x multiplier is refused.
        if (world.isSphereVisible && world.isSphereVisible(position, 1.5f)) {
            const float dy = position.y - inputs.playerPedPosition.y;
            const float dx = position.x - inputs.playerPedPosition.x;
            const float distance = std::sqrt(dx * dx + dy * dy);
            if (multiplier * 42.5f > distance) {
                return true;
            }
        }
        if (world.isPositionClearForPed && !world.isPositionClearForPed(position, world.pedColRadius)) {
            return true;
        }
        // FindGroundZFor3DCoord below z + 1; the ped at least one metre above it.
        if (world.groundZ) {
            const auto ground = world.groundZ({position.x, position.y, position.z + 1.0f});
            if (!ground) {
                return true;
            }
            const float above = *ground + 1.0f;
            if (position.z <= above) {
                position.z = above;
            }
        }
        if (!loaded(coupleFirst)) {
            return true;
        }
        // The exe makes the first as a man (AddPed type 4) whatever its model, then the second
        // (type 5) beside it with CTaskComplexBeInCouple; the second ped is not ported.
        addPed(4, coupleFirst, position);
        if (loaded(coupleSecond)) {
            unported |= kUnportedCoupleSecondPed;
        }
        return true;
    }
    // One ped (0x61504E). Cops of types 2, 4 and 5 need their weapon models; the port's cops
    // are always type 0 (PopulationGroups::ChoosePolicePedOccupation). Other peds need their
    // model's clump.
    if (type != 6 && !loaded(model)) {
        return true;
    }
    // 0x61512D: z + 0.7 (0x858CB0); the rand() of the follower offset (0x615147).
    position.z += 0.7f;
    random.Next();
    // IsPositionClearForPed(point, -1): 0.75 m (0x616860).
    if (world.isPositionClearForPed && !world.isPositionClearForPed(position, 0.75f)) {
        return true;
    }
    // With one ped there is no ground search (0x615217). 0x615267: a visible spot (2 m sphere)
    // nearer the player centre than 42.5 m x multiplier is refused.
    bool ok = true;
    bool testSkate = true;
    if (world.isSphereVisible && world.isSphereVisible(position, 2.0f)) {
        const float dy = position.y - inputs.playerCentre.y;
        const float dx = position.x - inputs.playerCentre.x;
        const float distance = std::sqrt(dx * dx + dy * dy);
        if (multiplier * 42.5f > distance) {
            ok = false;
            testSkate = false;
        }
    }
    const PopulationModel* info = type == 6 ? nullptr : groups.Model(model);
    if (testSkate && info && info->pedStat == 40) {
        // CPopulation::IsSkateable (0x6114C0) for STAT_SKATER.
        if (world.isSkateable) {
            ok = world.isSkateable(position);
        } else {
            unported |= kUnportedSkateable;
        }
    }
    const bool sunbather = info && PopulationGroups::IsSunbather(*info);
    if (sunbather && (inputs.hour < 8 || inputs.hour > 19)) {
        ok = false;
    }
    if (type == 17) {
        // Dealers: none within 20 m (0x858BA4) of another (FindDistanceToNearestPedOfType 0x6143E0).
        if (!ok) {
            return true;
        }
        for (const PopulationPed& other : peds_) {
            if (other.pedType != 17) {
                continue;
            }
            const float dx = position.x - other.position.x, dy = position.y - other.position.y;
            const float dz = position.z - other.position.z;
            if (std::sqrt(dx * dx + dy * dy + dz * dz) < 20.0f) {
                return true;
            }
        }
    }
    if (!ok) {
        return true;
    }
    addPed(type, model, position);
    // 0x6153CC: a sunbather lies down on a beach on rand() & 3 != 0; not ported.
    if (sunbather && (random.Next() & 3) != 0) {
        unported |= kUnportedSunbathing;
    }
    return true;
}

std::vector<PopulationSpawn> Population::Update(const PopulationInputs& inputs, const PopCycle& cycle,
                                                const TheZones& zones, PopulationGroups& groups,
                                                const PathFind& paths, const PopulationWorld& world,
                                                CrtRandom& random) {
    std::vector<PopulationSpawn> spawns;
    // ManagePopulation: every ped each frame.
    for (auto it = peds_.begin(); it != peds_.end();) {
        if (ManagePed(*it, inputs)) {
            ++it;
        } else {
            ForgetPed(*it, groups);
            it = peds_.erase(it);
        }
    }
    AddToPopulationSteps steps;
    steps.findNewPedType = [&](bool noGangs, bool noCops) {
        auto selection = inputs.selection;
        selection.noGangs = selection.noGangs || noGangs;
        selection.noCops = selection.noCops || noCops;
        return cycle.FindNewPedType(zones, groups, selection, random);
    };
    steps.chooseCoupleOccupations = [&] {
        return ChooseCivilianCoupleOccupations(inputs.selection.civilian, inputs.selection.worldZone, groups, cycle,
                                               zones, random);
    };
    steps.generateCoors = [&](float minDist, float maxDist, float minOff, float maxOff, bool allowSwitchedOff) {
        return GeneratePedCreationCoors(paths, inputs.playerCentre.x, inputs.playerCentre.y, minDist, maxDist, minOff,
                                        maxOff, allowSwitchedOff, world, random);
    };
    steps.nodeDensity = [&paths](PathNodeAddress address) {
        const PathNode* node = paths.GetPathNode(address);
        return node ? Density(*node) : 0u;
    };
    steps.takeWidth = [&paths](PathNodeAddress first, PathNodeAddress second, std::uint16_t value, float& x,
                               float& y) { TakeWidthIntoAccountForCoors(paths, first, second, value, x, y); };
    const float multiplier = PedCreationDistMultiplier(inputs.vehicleSpeed2D);
    if (startCountdown_ != 0) {
        // 0x61669D: the countdown (DAT_00C0EC23); when it ends GeneratePedsAtStartOfGame (0x615C90) tries 100
        // times between 10 m and 50.5 m x multiplier, on screen or not, without the camera's
        // generation multiplier, then GeneratePedsAtAttractors (0x615DAD) over the same distances,
        // decision maker -1 and one ped.
        if (--startCountdown_ == 0) {
            const float far = multiplier * 50.5f;
            for (int attempt = 0; attempt < 100; ++attempt) {
                AddToPopulation(inputs, cycle.State(), 10.0f, far, 10.0f, far, steps, groups, world, random, spawns);
            }
            GenerateAtAttractorsInputs at;
            at.centre = inputs.playerCentre;
            at.minDist = 10.0f;
            at.maxDist = far;
            at.minDistOffscreen = 10.0f;
            at.maxDistOffscreen = far;
            at.decisionMaker = -1;
            at.numPeds = 1;
            at.currArea = inputs.currArea;
            at.hour = inputs.hour;
            at.inPoliceStation = inputs.inPoliceStation;
            GeneratePedsAtAttractors(inputs, at, groups, cycle, zones, world, random, spawns);
        }
        return spawns;
    }
    // CPopulation::Update (0x616650): no ped while CCutsceneMgr::ms_cutsceneProcessing (0xB5F852).
    if (inputs.cutscene) {
        return spawns;
    }
    // CPopulation::Update's creation distances.
    const float minDist = multiplier * inputs.generationDistMultiplier * 42.5f;
    const float maxDist = multiplier * inputs.generationDistMultiplier * 50.5f;
    const float minOffscreen = multiplier * 25.0f - 10.0f;
    const float maxOffscreen = multiplier * 25.0f;
    if (AddToPopulation(inputs, cycle.State(), minDist, maxDist, minOffscreen, maxOffscreen, steps, groups, world,
                        random, spawns)) {
        // 0x6167AB: GeneratePedsAtAttractors(FindPlayerCentreOfWorld, the same four distances,
        // decision maker -1 outside and 7 in an interior, one ped).
        GenerateAtAttractorsInputs at;
        at.centre = inputs.playerCentre;
        at.minDist = minDist;
        at.maxDist = maxDist;
        at.minDistOffscreen = minOffscreen;
        at.maxDistOffscreen = maxOffscreen;
        at.decisionMaker = inputs.currArea != 0 ? 7 : -1;
        at.numPeds = 1;
        at.currArea = inputs.currArea;
        at.hour = inputs.hour;
        at.inPoliceStation = inputs.inPoliceStation;
        GeneratePedsAtAttractors(inputs, at, groups, cycle, zones, world, random, spawns);
    }
    return spawns;
}

std::int32_t PedStreaming::PickPedMIToStreamInForCurrentZone(const PopCycle& cycle, const TheZones& zones,
                                                             const PopulationGroups& groups, unsigned worldZone,
                                                             CrtRandom& random) {
    for (int attempt = 0; attempt < 10; ++attempt) {
        const int group = cycle.PickARandomGroupOfOtherPeds(zones, random);
        if (group < 0 || group >= static_cast<int>(nextPedToLoadFromGroup_.size())) {
            continue;
        }
        const int translated = PopulationGroups::TranslatePedGroup(static_cast<unsigned>(group), worldZone);
        const auto* row = translated >= 0 ? groups.PedGroup(static_cast<unsigned>(translated)) : nullptr;
        if (!row || !row->count) {
            continue;
        }
        auto& next = nextPedToLoadFromGroup_[static_cast<std::size_t>(group)];
        for (unsigned p = 0; p < row->count; ++p) {
            next = (next + 1) % static_cast<std::int32_t>(row->count);
            const std::int32_t model = row->models[static_cast<std::size_t>(next)];
            const auto* info = groups.Model(model);
            if (std::find(pedsLoaded.begin(), pedsLoaded.end(), model) == pedsLoaded.end() && info &&
                cycle.IsRaceAllowedInCurrentZone(zones, static_cast<unsigned>(info->race))) {
                return model;
            }
        }
    }
    return -1;
}

std::vector<std::int32_t> PedStreaming::StreamPedsIntoRandomSlots(const std::array<std::int32_t, 8>& models) {
    std::vector<std::int32_t> requests;
    for (std::size_t i = 0; i < pedsLoaded.size(); ++i) {
        if (models[i] >= 0) {
            if (pedsLoaded[i] >= 0) {
                pedsLoaded[i] = -1;
                --numPedsLoaded;
            }
            requests.push_back(models[i]);
            pedsLoaded[i] = models[i];
            ++numPedsLoaded;
        } else if (models[i] == -2 && pedsLoaded[i] >= 0) {
            pedsLoaded[i] = -1;
            --numPedsLoaded;
        }
    }
    return requests;
}

std::vector<std::int32_t> PedStreaming::StreamZoneModels(const PopCycle& cycle, const TheZones& zones,
                                                         const PopulationGroups& groups, unsigned worldZone,
                                                         CrtRandom& random, bool themeCheat) {
    std::vector<std::int32_t> requests;
    const auto& state = cycle.State();
    const auto* info = state.infoZone ? zones.GetZoneInfo(*state.infoZone) : nullptr;
    if (!info || themeCheat) {
        return requests;
    }
    if (static_cast<std::int64_t>(info->PopulationType()) == currentZoneType_) {
        if (timeBeforeNextLoad_ >= 0) {
            --timeBeforeNextLoad_;
            StreamGangMembers(groups, requests);
            return requests;
        }
        const auto slot = std::find_if(pedsLoaded.begin(), pedsLoaded.end(), [&groups](std::int32_t model) {
            const auto* loaded = groups.Model(model);
            return model < 0 || !loaded || loaded->references == 0;
        });
        if (slot == pedsLoaded.end()) {
            StreamGangMembers(groups, requests);
            return requests;
        }
        const std::int32_t model = PickPedMIToStreamInForCurrentZone(cycle, zones, groups, worldZone, random);
        if (model == *slot || model < 0) {
            StreamGangMembers(groups, requests);
            return requests;
        }
        requests.push_back(model);
        if (numPedsLoaded == static_cast<std::int32_t>(pedsLoaded.size())) {
            *slot = -1;
        } else {
            ++numPedsLoaded;
        }
        *std::find_if(pedsLoaded.begin(), pedsLoaded.end(), [](std::int32_t id) { return id < 0; }) = model;
        timeBeforeNextLoad_ = 300;
        StreamGangMembers(groups, requests);
        return requests;
    }
    const std::int32_t count = std::max(numPedsLoaded, 4);
    pedsLoaded.fill(-1);
    numPedsLoaded = 0;
    currentZoneType_ = info->PopulationType();
    for (std::int32_t i = 0; i < count; ++i) {
        const std::int32_t model = PickPedMIToStreamInForCurrentZone(cycle, zones, groups, worldZone, random);
        if (model >= 0) {
            pedsLoaded[static_cast<std::size_t>(i)] = model;
            ++numPedsLoaded;
            requests.push_back(model);
        }
    }
    // 0x40A655: the new zone's 300 is decremented at once.
    timeBeforeNextLoad_ = 299;
    StreamGangMembers(groups, requests);
    return requests;
}

void PedStreaming::StreamGangMembers(const PopulationGroups& groups, std::vector<std::int32_t>& requests) {
    // 0x40A660, the tail of StreamZoneModels.
    if (timeBeforeNextGangLoad_ >= 0) {
        --timeBeforeNextGangLoad_;
        return;
    }
    const std::int32_t previous = currentGangMemberToLoad_;
    currentGangMemberToLoad_ = (previous + 1) % 21;
    timeBeforeNextGangLoad_ = 550;
    for (unsigned gang = 0; gang < 10; ++gang) {
        if (!(loadedGangs & (1u << gang))) {
            continue;
        }
        const auto* row = groups.PedGroup(static_cast<unsigned>(PopulationGroups::TranslatePedGroup(gang + 18, 0)));
        // The exe divides by the count before testing it; gang groups are never empty.
        const std::int32_t count = row ? static_cast<std::int32_t>(row->count) : 0;
        if (count <= 0) {
            continue;
        }
        const std::int32_t oldA = previous % count, oldB = (previous + 1) % count;
        const std::int32_t newA = currentGangMemberToLoad_ % count, newB = (currentGangMemberToLoad_ + 1) % count;
        for (std::int32_t i = 0; i < count; ++i) {
            const bool wasNeeded = i == oldA || i == oldB, isNeeded = i == newA || i == newB;
            // A member no longer needed is only made deletable (see the class comment).
            if (isNeeded && !wasNeeded) {
                requests.push_back(row->models[static_cast<std::size_t>(i)]);
            }
        }
    }
}

std::vector<std::int32_t> PedStreaming::StreamZoneModelsGangs(const PopCycle& cycle, const TheZones& zones,
                                                              const PopulationGroups& groups,
                                                              bool gangsControlStreets) {
    std::vector<std::int32_t> requests;
    const auto& state = cycle.State();
    const auto* info = state.infoZone ? zones.GetZoneInfo(*state.infoZone) : nullptr;
    if (!info) {
        return requests;
    }
    std::uint32_t needed = 0;
    for (unsigned gang = 0; gang < 10; ++gang) {
        if (info->gangDensity[gang] != 0) {
            needed |= 1u << gang;
        }
    }
    if (gangsControlStreets) {
        needed |= 0xFF;
    }
    if (needed == loadedGangs && needed == loadedGangCars) {
        return requests;
    }
    for (unsigned gang = 0; gang < 10; ++gang) {
        const std::uint32_t bit = 1u << gang;
        const auto* row = groups.PedGroup(static_cast<unsigned>(PopulationGroups::TranslatePedGroup(gang + 18, 0)));
        const std::int32_t count = row ? static_cast<std::int32_t>(row->count) : 0;
        if ((needed & bit) && !(loadedGangs & bit)) {
            if (count > 0) {
                requests.push_back(row->models[static_cast<std::size_t>(currentGangMemberToLoad_ % count)]);
                requests.push_back(row->models[static_cast<std::size_t>((currentGangMemberToLoad_ + 1) % count)]);
            }
            loadedGangs = static_cast<std::uint16_t>(loadedGangs | bit);
        } else if (!(needed & bit) && (loadedGangs & bit)) {
            // Each member is only made deletable (see the class comment).
            loadedGangs = static_cast<std::uint16_t>(loadedGangs & ~bit);
        }
        // The gang car groups (CStreaming::ms_vehiclesLoadedGangs) are not streamed here.
    }
    loadedGangCars = static_cast<std::uint16_t>(needed);
    return requests;
}

}
