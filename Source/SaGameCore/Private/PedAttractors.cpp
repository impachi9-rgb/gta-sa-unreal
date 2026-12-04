#include "PedAttractors.h"

#include "PlayerControl.h"
#include "PedPhysicsInternal.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>

namespace sa {

namespace {

// _stricmp (0x823790 in the CRT of the exe) against an upper-case literal.
bool EqualsNoCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

// CGeneral::GetRandomNumberInRange(int, int) (0x407180).
std::int32_t RandomInt(CrtRandom& random, std::int32_t low, std::int32_t high) {
    const float roll = static_cast<float>(random.Next()) * 3.0517578e-05f; // 1 / 32768
    return static_cast<std::int32_t>(roll * static_cast<float>(high - low)) + low;
}

}

// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Peds/PedAttractor.cpp (GPL-3.0); checked against 1.0 US instructions.
namespace ped_attractor {
namespace {
float SymmetricRandom(float delta, CrtRandom& random) {
    using pedphys::Round24;
    const auto roll = Round24(static_cast<double>(random.Next()) * 3.0518509447574615e-05f); // 0x858C7C
    const auto range = Round24(static_cast<double>(delta) - (-delta));
    return static_cast<float>(Round24(Round24(roll * range) + (-delta)));
}
}
float ComputeAttractTime(const Parameters& p, bool arrived) { return arrived ? p.shuffleTime : p.queueTime; } // 0x5E95E0
float ComputeDeltaPos(const Parameters& p, CrtRandom& r) { return SymmetricRandom(p.deltaPosition, r); } // 0x5E9600
float ComputeDeltaHeading(const Parameters& p, CrtRandom& r) { return SymmetricRandom(p.deltaHeading, r); } // 0x5E9640
void ComputeAttractPos(const Parameters& p, std::int32_t slot, Vector3& output, CrtRandom& random) { // 0x5EA110
    if (!p.hasEffect) { return; }
    using pedphys::Round24;
    const auto x = Round24(static_cast<double>(slot) * p.queueDirection.x);
    const float y = static_cast<float>(Round24(static_cast<double>(slot) * p.queueDirection.y));
    const float z = static_cast<float>(Round24(static_cast<double>(slot) * p.queueDirection.z));
    const float zOffset = static_cast<float>(Round24(static_cast<double>(z) * p.spacing));
    output = {static_cast<float>(Round24(p.position.x - Round24(x * p.spacing))),
        static_cast<float>(Round24(p.position.y - Round24(static_cast<double>(y) * p.spacing))),
        static_cast<float>(Round24(static_cast<double>(p.position.z) - zOffset))};
    if (slot != 0) {
        output.x += ComputeDeltaPos(p, random);
        output.y += ComputeDeltaPos(p, random);
    }
}
void ComputeAttractHeading(const Parameters& p, std::int32_t slot, float& output, CrtRandom& random) { // 0x5EA1C0
    if (!p.hasEffect) { return; }
    const auto& direction = slot == 0 ? p.useDirection : p.queueDirection;
    output = GetRadianAngleBetweenPoints(direction.x, direction.y, 0.f, 0.f);
    if (slot != 0) { output += ComputeDeltaHeading(p, random); }
}
bool IsRegisteredWithPed(std::span<const std::int32_t> attracted, std::span<const std::int32_t> arrived,
    std::int32_t ped) { // 0x5EB4C0
    for (const auto candidate : attracted) { if (candidate == ped) { return true; } }
    for (const auto candidate : arrived) { if (candidate == ped) { return true; } }
    return false;
}
bool IsAtHeadOfQueue(std::span<const std::int32_t> arrived, std::int32_t ped) { return arrived.front() == ped; } // 0x5EB530
std::int32_t GetQueueSlot(std::span<const std::int32_t> arrived, std::int32_t ped) { // 0x5EB550
    for (std::size_t i = 0; i < arrived.size(); ++i) { if (arrived[i] == ped) { return static_cast<std::int32_t>(i); } }
    return -1;
}
std::int32_t GetHeadOfQueue(std::span<const std::int32_t> arrived) { return arrived.empty() ? 0 : arrived.front(); } // 0x5EB590
void AbortPedTasks(std::span<TaskPair> pairs,
    const std::function<void(std::uint32_t, TaskPair&)>& deleteTask) { // 0x5EAF60, inlines Flush 0x5E95B0
    for (auto& pair : pairs) {
        pair.ped = 0;
        if (pair.task) { deleteTask(pair.task, pair); }
        pair.task = 0;
        pair.slot = -1;
    }
}
}

std::string_view PedAttractorEffect::Script() const {
    const auto end = std::find(script.begin(), script.end(), '\0');
    return {script.data(), static_cast<std::size_t>(end - script.begin())};
}

std::int32_t PedAttractorRegistry::MaxPeds(std::int8_t attractorType) {
    // The maxNoOfPeds each subclass constructor passes to CPedAttractor::CPedAttractor (0x5EDFB0):
    // CPedAtmAttractor 0x5EE4AD, CPedStopAttractor 0x5EE64D, CPedPizzaAttractor 0x5EE71D and
    // CPedShelterAttractor 0x5EE7FD push 5; the others (0x5EE57D, 0x5EE8CD, 0x5EE99D, 0x5EEA6D,
    // 0x5EEB3D, 0x5EEC0D) 1.
    switch (attractorType) {
    case attractor_type::kAtm:
    case attractor_type::kStop:
    case attractor_type::kPizza:
    case attractor_type::kShelter:
        return 5;
    default:
        return 1;
    }
}

const PedAttractorRegistry::Attractor* PedAttractorRegistry::Find(std::int32_t entity, std::int32_t effect) const {
    // FUN_005eb6f0: the first attractor of the type's list with this effect and entity.
    for (const Attractor& a : attractors_) {
        if (a.entity == entity && a.effect == effect) {
            return &a;
        }
    }
    return nullptr;
}

bool PedAttractorRegistry::HasEmptySlot(std::int32_t entity, std::int32_t effect, const PedAttractorEffect& fx) const {
    if (fx.effectType != 3) {
        return false;
    }
    if (fx.attractorType < 0 || fx.attractorType > 9) {
        return true; // the switch's default
    }
    const Attractor* a = Find(entity, effect);
    // CPedAttractor::HasEmptySlot (0x5EAF10): attracted + arrived < m_MaxNumPeds.
    return !a || static_cast<std::int32_t>(a->peds.size()) < a->maxPeds;
}

bool PedAttractorRegistry::HasQueueTailArrivedAtSlot(std::int32_t, std::int32_t, const PedAttractorEffect& fx) const {
    if (fx.effectType != 3) {
        return false;
    }
    // No attractor, an empty one or an attractor type outside 0..9: true. With a tail ped the exe
    // asks its task (0xEB when it is also the head, 0xEA at the last slot otherwise); the use
    // tasks are not ported, so a registered ped has arrived and the answer is true as well.
    return true;
}

void PedAttractorRegistry::RegisterPed(std::int32_t entity, std::int32_t effect, const PedAttractorEffect& fx,
                                       std::int32_t ped) {
    if (fx.effectType != 3 || fx.attractorType < 0 || fx.attractorType > 9) {
        return;
    }
    for (Attractor& a : attractors_) {
        if (a.entity == entity && a.effect == effect) {
            if (!ped_attractor::IsRegisteredWithPed({}, a.peds, ped)) {
                a.peds.push_back(ped);
            }
            return;
        }
    }
    attractors_.push_back(Attractor{entity, effect, MaxPeds(fx.attractorType), {ped}});
}

void PedAttractorRegistry::DeregisterPed(std::int32_t ped) {
    for (Attractor& a : attractors_) {
        a.peds.erase(std::remove(a.peds.begin(), a.peds.end(), ped), a.peds.end());
    }
    // An attractor without peds is deleted (CPedAttractorManager::DeRegisterPed).
    attractors_.erase(std::remove_if(attractors_.begin(), attractors_.end(),
                                     [](const Attractor& a) { return a.peds.empty(); }),
                      attractors_.end());
}

void PedAttractorRegistry::RemoveEntity(std::int32_t entity) {
    attractors_.erase(std::remove_if(attractors_.begin(), attractors_.end(),
                                     [entity](const Attractor& a) { return a.entity == entity; }),
                      attractors_.end());
}

std::int32_t PedAttractorRegistry::PedsAt(std::int32_t entity, std::int32_t effect) const {
    const Attractor* a = Find(entity, effect);
    return a ? static_cast<std::int32_t>(a->peds.size()) : 0;
}

std::span<const std::int32_t> PedAttractorRegistry::Peds(std::int32_t entity, std::int32_t effect) const {
    const Attractor* a = Find(entity, effect);
    return a ? std::span<const std::int32_t>(a->peds) : std::span<const std::int32_t>();
}

std::int32_t GetRandomAttractorEffect(const AttractorEntity& entity, const AttractorSlotQuery& hasEmptySlot,
                                      CrtRandom& random) {
    std::array<std::int32_t, 32> found{};
    std::int32_t count = 0;
    for (std::size_t i = 0; i < entity.effects.size(); ++i) {
        const PedAttractorEffect& fx = entity.effects[i];
        if (fx.effectType != 3) {
            continue;
        }
        if (!hasEmptySlot(entity, static_cast<std::int32_t>(i))) {
            continue;
        }
        if (count < 32) {
            found[static_cast<std::size_t>(count++)] = static_cast<std::int32_t>(i);
        }
    }
    if (count == 0) {
        return -1;
    }
    // 0x533494: (rand() & 0xFFFF) as int, x 1/32768 (0x858B14), FIMUL count, _ftol.
    const float scaled = static_cast<float>(static_cast<std::int32_t>(random.Next() & 0xFFFF)) * 3.0517578125e-05f;
    const float product = scaled * static_cast<float>(count);
    return found[static_cast<std::size_t>(static_cast<std::int32_t>(product))];
}

bool PedMICanBeCreatedAtThisAttractor(std::int32_t model, std::int32_t pedType, std::string_view script) {
    if (EqualsNoCase(script, "COPSIT") || EqualsNoCase(script, "COPLOOK") || EqualsNoCase(script, "BROWSE")) {
        return pedType == 6;
    }
    if (pedType == 6) {
        return false;
    }
    if (EqualsNoCase(script, "DANCER")) {
        switch (model) {
        case 0x0C: case 0x14: case 0x16: case 0x28: case 0x2E: case 0x38: case 0x3A:
        case 0x3B: case 0x3C: case 0x5B: case 0x5D: case 0x62: case 0x65:
            return true;
        default:
            return false;
        }
    }
    if (EqualsNoCase(script, "BARGUY") || EqualsNoCase(script, "PEDROUL") || EqualsNoCase(script, "PEDCARD") ||
        EqualsNoCase(script, "PEDSLOT")) {
        switch (model) {
        case 0x1B: case 0x23: case 0x32: case 0x45: case 0x47: case 0x48: case 0x49: case 0x4D:
        case 0x86: case 0x87: case 0x88: case 0x89: case 0x8E: case 0x99: case 0xAA: case 0xDA:
        case 0xE1: case 0xE2: case 0xE5: case 0xE6: case 0xE8: case 0xE9: case 0xEC: case 0xEF:
            return false;
        default:
            return true;
        }
    }
    if (EqualsNoCase(script, "STRIPW")) {
        switch (model) {
        case 0x57: case 0xF4: case 0xF6: case 0x100: case 0x101:
            return true;
        default:
            return false;
        }
    }
    if (EqualsNoCase(script, "STRIPM")) {
        return pedType != 5;
    }
    return true;
}

std::int32_t GeneratePedsAtAttractors(const GenerateAtAttractorsInputs& inputs, const GenerateAtAttractorsSteps& steps,
                                      CrtRandom& random) {
    std::int32_t numPeds = inputs.numPeds;
    if (numPeds == 0) {
        return 0;
    }
    std::vector<AttractorEntity> entities;
    // 0x6159C7: CWorld::FindObjectsInRange(centre, maxDist, 3D, 512, buildings, objects).
    steps.findEntities(inputs.centre, inputs.maxDist, entities);
    if (entities.size() > 512) {
        entities.resize(512);
    }
    std::int32_t created = 0;
    std::int32_t decisionMaker = inputs.decisionMaker; // EBX: a cop sets 1 for the rest of the call
    std::int32_t pass = 0;
    if (numPeds <= 0) {
        return 0;
    }
    while (pass < 12) {
        ++pass;
        for (const AttractorEntity& entity : entities) {
            if (numPeds == 0) {
                return created;
            }
            if (!entity.hasRwObject || entity.areaCode != inputs.currArea) {
                continue;
            }
            const std::int32_t effect = GetRandomAttractorEffect(entity, steps.hasEmptySlot, random);
            if (effect < 0) {
                continue;
            }
            const PedAttractorEffect& fx = entity.effects[static_cast<std::size_t>(effect)];
            // 0x615A3A: ATM, seat, stop and park only after 8 and before 20 h.
            if ((fx.attractorType == 0 || fx.attractorType == 1 || fx.attractorType == 2 || fx.attractorType == 8) &&
                (inputs.hour <= 8 || inputs.hour >= 20)) {
                continue;
            }
            if ((fx.flags & 1) != 0 && !(entity.isObject && entity.enableDisabledAttractors)) {
                continue;
            }
            const Vector3 position = TransformPoint(entity.matrix, fx.position);
            // 0x615AD3: sqrt((dz^2 + dy^2) + dx^2), the centre minus the effect.
            const float dx = inputs.centre.x - position.x;
            const float dy = inputs.centre.y - position.y;
            const float dz = inputs.centre.z - position.z;
            const float distance = std::sqrt(dz * dz + dy * dy + dx * dx);
            float low = inputs.minDistOffscreen, high = inputs.maxDistOffscreen;
            if (steps.isSphereVisible(position, 2.0f)) {
                low = inputs.minDist;
                high = inputs.maxDist;
            }
            if (!(low < distance) || !(distance < high)) {
                continue;
            }
            std::int32_t model = -1;
            bool cop = false;
            if (inputs.inPoliceStation && RandomInt(random, 0, 100) <= 70) {
                const std::int32_t copModel = steps.defaultCopModel();
                if (PedMICanBeCreatedAtThisAttractor(copModel, steps.pedType(copModel), fx.Script())) {
                    model = steps.defaultCopModel();
                    cop = true;
                }
            }
            if (!cop) {
                model = steps.chooseCivilianOccupation(fx.Script());
            } else {
                decisionMaker = 1;
            }
            if (model <= 0 || model == 7) {
                continue;
            }
            if (!steps.addPedAtAttractor(model, entity, effect, position, decisionMaker)) {
                continue;
            }
            ++created;
            if (decisionMaker == -1) {
                return created;
            }
            --numPeds;
            pass = 0;
        }
        if (numPeds < 1) {
            return created;
        }
    }
    return created;
}

AttractorPlacement PlacePedAtEffect(const PedAttractorEffect& fx, const Matrix& entity,
                                    const std::function<void(Vector3&)>& findZCoorForPed) {
    const Vector3 position = TransformPoint(entity, fx.position);  // CVector::FromMultiply
    const Vector3 use = Multiply3x3(entity, fx.useDir);            // 0x59C790
    const Vector3 forward = Multiply3x3(entity, fx.forwardDir);
    // 0x5EA4xx: the forward offset, z first.
    const float offsetZ = forward.z * 0.02f;
    Vector3 at{position.x + forward.x * 0.02f, position.y + forward.y * 0.02f, position.z + offsetZ};
    if (findZCoorForPed) {
        findZCoorForPed(at);
    }
    AttractorPlacement out;
    out.position = at;
    out.heading = LimitRadianAngle(GetRadianAngleBetweenPoints(use.x, use.y, 0.0f, 0.0f));
    return out;
}

bool CanAddPedAtAttractor(const Vector3& effectPosition, std::span<const Vector3> pedPositions,
                          const std::function<bool()>& queueTailArrived) {
    // 0x614216: the smallest squared 2D distance, from FLT_MAX (0x863A3C).
    float nearest = std::numeric_limits<float>::max();
    for (const Vector3& ped : pedPositions) {
        const float dx = effectPosition.x - ped.x;
        const float dy = effectPosition.y - ped.y;
        const float d = dx * dx + dy * dy;
        if (d < nearest) {
            nearest = d;
        }
    }
    // 0x86D26C holds 0x3DFAE147 (0.35f * 0.35f), one ulp below the float nearest 0.1225.
    if (nearest <= 0.12249999493360519f) {
        return false;
    }
    return queueTailArrived();
}

std::optional<AttractorPlacement> AddPedAtAttractor(std::int32_t model, std::int32_t pedType,
                                                    const PedAttractorEffect& fx, const Matrix& entity,
                                                    const Vector3& effectPosition, std::span<const Vector3> pedPositions,
                                                    std::int32_t decisionMaker, const AddPedAtAttractorSteps& steps) {
    if (!CanAddPedAtAttractor(effectPosition, pedPositions, steps.queueTailArrived)) {
        return std::nullopt;
    }
    // 0x6142FB: AddPed(ped type of the model (+0x28), model, effect position, false).
    if (!steps.addPed(pedType, model, effectPosition)) {
        return std::nullopt;
    }
    AttractorPlacement placed = PlacePedAtEffect(fx, entity, steps.findZCoorForPed);
    placed.decisionMakerType = decisionMaker == -1 ? 2 : decisionMaker; // 0x614316
    return placed;
}

}
