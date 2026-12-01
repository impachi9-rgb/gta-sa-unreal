// CScriptsForBrains and CTheScripts' waiting array from the gta_sa.exe 1.0 US disassembly.
// docs/notes/script-brains.ru.md.
#include "ScriptBrains.h"

#include "ScriptVm.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sa::scm {
namespace {

bool IsPedBrain(std::int8_t type) {
    return type == kBrainRandomPed || type == kBrainCodePed || type == kBrainAttractor;
}

int CompareNoCase(std::string_view a, std::string_view b) {
    // _stricmp over NUL-terminated strings.
    std::size_t i = 0;
    for (;; ++i) {
        const unsigned char ca = i < a.size() ? static_cast<unsigned char>(a[i]) : 0;
        const unsigned char cb = i < b.size() ? static_cast<unsigned char>(b[i]) : 0;
        const int la = (ca >= 'A' && ca <= 'Z') ? ca + 32 : ca;
        const int lb = (cb >= 'A' && cb <= 'Z') ? cb + 32 : cb;
        if (la != lb) {
            return la - lb;
        }
        if (ca == 0) {
            return 0;
        }
    }
}

}

std::int16_t ScriptBrain::Model() const {
    return static_cast<std::int16_t>(tail[0] | (tail[1] << 8));
}

std::uint16_t ScriptBrain::Priority() const {
    return static_cast<std::uint16_t>(tail[2] | (tail[3] << 8));
}

std::string_view ScriptBrain::Name() const {
    const char* text = reinterpret_cast<const char*>(tail.data());
    return std::string_view(text, strnlen(text, tail.size()));
}

// 0x46A8C0 and CTheScripts::Init's loop over EntitiesWaitingForScriptBrain (0x468E12).
void ScriptBrains::Init() {
    brains.fill(ScriptBrain{});
    waiting.fill(WaitingEntity{});
}

// 0x46A930. The search stops at the first entry whose streamed script is -1; with none free
// nothing is added. The radius compares with 0.0 (0x858B50; FCOMP, TEST AH,0x41, JP): one of C0
// and C3 set, a radius below or equal to 0 (also -0), gives 5.0 (0x859D9C); a positive or NaN
// radius is stored as it is.
void ScriptBrains::AddNewScriptBrain(std::int16_t streamedScript, std::int16_t model, std::uint16_t priority,
                                     std::int8_t attachType, std::int8_t objectGroup, float radius) {
    for (ScriptBrain& b : brains) {
        if (b.streamedScript != -1) {
            continue;
        }
        b.streamedScript = streamedScript;
        b.tail[0] = static_cast<std::uint8_t>(model);
        b.tail[1] = static_cast<std::uint8_t>(static_cast<std::uint16_t>(model) >> 8);
        b.tail[2] = static_cast<std::uint8_t>(priority);
        b.tail[3] = static_cast<std::uint8_t>(priority >> 8);
        b.objectGroup = objectGroup;
        b.attachType = attachType;
        b.active = true;
        b.radius = radius <= 0.0f ? 5.0f : radius;
        return;
    }
}

// 0x15628A0: the name is copied with its terminator (strcpy); the type is -1, the radius 5.
// A name of 8 characters without a terminator runs into the next entry in the executable; the
// port keeps the 8 bytes (text labels are 8 bytes, the ones main.scm registers are shorter).
void ScriptBrains::AddNewStreamedScriptBrainForCodeUse(std::int16_t streamedScript, std::string_view name,
                                                       std::int8_t attachType) {
    for (ScriptBrain& b : brains) {
        if (b.streamedScript != -1) {
            continue;
        }
        b.streamedScript = streamedScript;
        const std::size_t n = std::min<std::size_t>(strnlen(name.data(), name.size()), b.tail.size());
        std::memcpy(b.tail.data(), name.data(), n);
        if (n < b.tail.size()) {
            b.tail[n] = 0;
        }
        b.attachType = attachType;
        b.objectGroup = -1;
        b.active = true;
        b.radius = 5.0f;
        return;
    }
}

// 0x156FA50: a negative id switches nothing.
void ScriptBrains::SwitchAllObjectBrainsWithThisId(std::int8_t id, bool active) {
    if (id < 0) {
        return;
    }
    for (ScriptBrain& b : brains) {
        if (b.objectGroup == id) {
            b.active = active;
        }
    }
}

// 0x1569100.
std::int16_t ScriptBrains::GetIndexOfScriptBrainWithThisName(std::string_view name, std::int8_t type) const {
    for (std::size_t i = 0; i < brains.size(); ++i) {
        if (brains[i].attachType == type && CompareNoCase(brains[i].Name(), name) == 0) {
            return static_cast<std::int16_t>(i);
        }
    }
    return -1;
}

// 0x46FF20. Every entry of the attach type and the entity's model draws rand() and compares
// (rand() & 0xFFFF) / 32768 * 100, truncated, with its chance; the first success starts or
// requests the brain and ends the search.
void ScriptBrains::CheckIfNewEntityNeedsScript(ScriptVm& vm, bool object, std::int32_t handle,
                                               std::int8_t attachType) {
    ScriptBrainEntities& e = *vm.world.brains;
    std::int32_t model = -1;
    if (attachType == 0) {
        const PedBrainState* ped = e.Ped(handle);
        if (!ped || ped->hasScriptBrain || ped->waitingForScriptBrain) {
            return;
        }
        model = e.PedModel(handle);
    } else {
        const ObjectBrainState* obj = e.Object(handle);
        if (!obj || obj->status != 0) {
            return;
        }
        model = e.ObjectModel(handle);
    }
    for (std::size_t i = 0; i < brains.size(); ++i) {
        const ScriptBrain& b = brains[i];
        if (b.attachType != attachType || b.Model() != static_cast<std::int16_t>(model)) {
            continue;
        }
        const auto r = static_cast<std::int32_t>(vm.Host().random() & 0xFFFF);
        const auto chance = static_cast<std::int32_t>(static_cast<float>(r) * (1.0f / 32768.0f) * 100.0f);
        if (chance < static_cast<std::int32_t>(b.Priority())) {
            StartOrRequestNewStreamedScriptBrain(vm, static_cast<std::uint8_t>(i), object, handle, attachType, true);
            return;
        }
    }
}

// 0x46CD80.
void ScriptBrains::StartOrRequestNewStreamedScriptBrain(ScriptVm& vm, std::uint8_t index, bool object,
                                                        std::int32_t handle, std::int8_t attachType,
                                                        bool addToWaitingArray) {
    ScriptBrainEntities& e = *vm.world.brains;
    PedBrainState* ped = object ? nullptr : e.Ped(handle);
    ObjectBrainState* obj = object ? e.Object(handle) : nullptr;
    if (!ped && !obj) {
        return;
    }
    if (addToWaitingArray) {
        if (!brains[index].active) {
            return;
        }
        switch (attachType) {
        case 0:
        case 3:
            if (!ped || ped->hasScriptBrain || ped->waitingForScriptBrain) {
                return;
            }
            break;
        case 1:
        case 4:
            if (!obj || obj->status != 0) {
                return;
            }
            break;
        default:
            break;
        }
    }
    if (attachType == kBrainObject && obj) {
        if (!addToWaitingArray) {
            obj->status = 2;
        } else {
            obj->brainToLoad = index;
            obj->status = 1;
            AddToWaitingForScriptBrainArray(true, handle, index);
        }
    }
    const std::int16_t script = brains[index].streamedScript;
    if (vm.world.game->HasStreamedScriptLoaded(script)) {
        StartNewStreamedScriptBrain(vm, index, object, handle, false);
        return;
    }
    vm.world.game->RequestStreamedScript(script);
    // Types 0, 3 and 4 wait as peds; for an object of type 4 the executable writes the ped
    // fields (+0x794, +0x474) into the CObject. No main.scm brain is of type 4.
    if ((attachType == 0 || attachType == 3 || attachType == 4) && addToWaitingArray) {
        if (ped) {
            ped->brainToLoad = index;
            ped->waitingForScriptBrain = true;
            AddToWaitingForScriptBrainArray(false, handle, index);
        } else {
            e.Unimplemented("Brains", "type 4 brain of an object (the executable writes ped fields)");
        }
    }
}

// 0x46B270. CStreamedScripts::StartNewStreamedScript (0x156BFB0) returns null for a script
// that is not loaded; the executable then writes through null, the port logs and stops.
void ScriptBrains::StartNewStreamedScriptBrain(ScriptVm& vm, std::uint8_t index, bool object, std::int32_t handle,
                                               bool hasAScriptBrain) {
    const ScriptBrain& b = brains[index];
    RunningScript* script = vm.StartNewStreamedScript(b.streamedScript);
    if (!script) {
        vm.Log("Brains: StartNewStreamedScriptBrain without a loaded script");
        return;
    }
    script->externalType = b.attachType;
    ScriptBrainEntities& e = *vm.world.brains;
    switch (b.attachType) {
    case 0:
    case 3:
    case 5: {
        script->locals[0] = handle;
        PedBrainState* ped = object ? nullptr : e.Ped(handle);
        if (!ped) {
            return;
        }
        ped->hasScriptBrain = true;
        if (b.attachType == kBrainAttractor) {
            script->locals[1] = hasAScriptBrain ? 1 : 0;
        }
        ped->waitingForScriptBrain = false;
        RemoveFromWaitingForScriptBrainArray(false, handle, ped->brainToLoad);
        ped->brainToLoad = -1;
        return;
    }
    case 1:
    case 4: {
        script->locals[0] = handle;
        if (ObjectBrainState* obj = object ? e.Object(handle) : nullptr) {
            obj->status = 3;
        }
        return;
    }
    default:
        return;
    }
}

// 0x46B3D0: only for a brain of type 1; the distance is the float sqrt of the squared
// differences, compared with the brain's radius.
bool ScriptBrains::IsObjectWithinBrainActivationRange(ScriptVm& vm, std::int32_t object, Vec3 point) const {
    ScriptBrainEntities& e = *vm.world.brains;
    const ObjectBrainState* obj = e.Object(object);
    if (!obj || obj->brainToLoad < 0 || obj->brainToLoad >= kBrains) {
        return false;
    }
    const ScriptBrain& b = brains[static_cast<std::size_t>(obj->brainToLoad)];
    if (b.attachType != kBrainObject) {
        return false;
    }
    const Vec3 p = e.ObjectPosition(object);
    const float dx = point.x - p.x, dy = point.y - p.y, dz = point.z - p.z;
    const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    return distance < b.radius;
}

// 0x46CF00. Peds start their brain once its script is loaded and request it until then;
// objects waiting for the player (1) start or request theirs once in range, objects in range
// (2) every frame.
void ScriptBrains::ProcessWaitingForScriptBrainArray(ScriptVm& vm) {
    ScriptBrainEntities& e = *vm.world.brains;
    if (!e.PlayerExists()) {
        return;
    }
    const Vec3 centre = e.PlayerCentreOfWorld();
    for (WaitingEntity& w : waiting) {
        if (!w.used || w.brain < 0 || w.brain >= kBrains) {
            continue;
        }
        const std::int8_t type = brains[static_cast<std::size_t>(w.brain)].attachType;
        switch (type) {
        case 0:
        case 3: {
            PedBrainState* ped = w.object ? nullptr : e.Ped(w.handle);
            if (!ped) {
                break;
            }
            // The ped's own brain index, read as a byte.
            const auto own = static_cast<std::uint8_t>(ped->brainToLoad);
            if (own >= kBrains) {
                break;
            }
            const std::int16_t script = brains[own].streamedScript;
            if (vm.world.game->HasStreamedScriptLoaded(script)) {
                StartNewStreamedScriptBrain(vm, own, false, w.handle, false);
            } else {
                vm.world.game->RequestStreamedScript(script);
            }
            break;
        }
        case 1:
        case 4: {
            ObjectBrainState* obj = w.object ? e.Object(w.handle) : nullptr;
            if (!obj) {
                break;
            }
            const std::int32_t handle = w.handle;
            if (obj->status == 1) {
                if (!IsObjectWithinBrainActivationRange(vm, handle, centre)) {
                    break;
                }
            } else if (obj->status != 2) {
                break;
            }
            StartOrRequestNewStreamedScriptBrain(vm, static_cast<std::uint8_t>(obj->brainToLoad), true, handle, type,
                                                 false);
            break;
        }
        default:
            break;
        }
    }
}

// 0x1565010: one pass over the array; an entity already in it stays as it is, otherwise it takes
// the last free entry (the pass keeps overwriting the free index) and CEntity::RegisterReference
// ties the entry to the entity; a full array drops the new one.
void ScriptBrains::AddToWaitingForScriptBrainArray(bool object, std::int32_t handle, std::int16_t brain) {
    int free = -1;
    for (int i = 0; i < kWaiting; ++i) {
        const WaitingEntity& w = waiting[static_cast<std::size_t>(i)];
        if (!w.used) {
            free = i;
        } else if (w.object == object && w.handle == handle) {
            return;
        }
    }
    if (free < 0) {
        return;
    }
    WaitingEntity& w = waiting[static_cast<std::size_t>(free)];
    w.used = true;
    w.object = object;
    w.handle = handle;
    w.brain = brain;
}

// 0x1569CD0: every entry of the entity with that brain.
void ScriptBrains::RemoveFromWaitingForScriptBrainArray(bool object, std::int32_t handle, std::int16_t brain) {
    for (WaitingEntity& w : waiting) {
        if (w.used && w.object == object && w.handle == handle && w.brain == brain) {
            w = WaitingEntity{};
        }
    }
}

// 0x59F660, the brain part.
void ScriptBrains::ObjectRemoved(ScriptVm& vm, std::int32_t handle) {
    ObjectBrainState* obj = vm.world.brains->Object(handle);
    if (!obj || obj->status == 0) {
        return;
    }
    if (obj->brainToLoad >= 0 && obj->brainToLoad < kBrains) {
        vm.world.game->MarkStreamedScriptAsNoLongerNeeded(brains[static_cast<std::size_t>(obj->brainToLoad)].streamedScript);
    }
    obj->status = 0;
    RemoveFromWaitingForScriptBrainArray(true, handle, obj->brainToLoad);
    obj->brainToLoad = -1;
}

// 0x465AA0, the switch over m_nExternalType: a ped brain (0, 2, 3, 5) clears the ped's
// bHasAScriptBrain, an attractor brain also gives it CTaskSimpleFinishBrain; an object brain
// (1, 4) sets the object's status back to 1, so it starts again when the player comes back.
void ScriptBrains::ScriptShutDown(ScriptVm& vm, std::int8_t externalType, std::int32_t entityHandle) {
    ScriptBrainEntities& e = *vm.world.brains;
    switch (externalType) {
    case 0:
    case 2:
    case 3:
    case 5:
        if (PedBrainState* ped = e.Ped(entityHandle)) {
            ped->hasScriptBrain = false;
            if (externalType == kBrainAttractor) {
                e.FinishAttractorBrain(entityHandle);
            }
        }
        break;
    case 1:
    case 4:
        if (ObjectBrainState* obj = e.Object(entityHandle)) {
            obj->status = 1;
        }
        break;
    default:
        break;
    }
}

PedBrainState* ScriptBrainEntities::Ped(std::int32_t) {
    return nullptr;
}

ObjectBrainState* ScriptBrainEntities::Object(std::int32_t) {
    return nullptr;
}

std::int32_t ScriptBrainEntities::ObjectModel(std::int32_t) {
    return -1;
}

std::int32_t ScriptBrainEntities::PedModel(std::int32_t) {
    return -1;
}

Vec3 ScriptBrainEntities::ObjectPosition(std::int32_t) {
    Unimplemented("Brains", "ObjectPosition");
    return {};
}

bool ScriptBrainEntities::PlayerExists() {
    return false;
}

Vec3 ScriptBrainEntities::PlayerCentreOfWorld() {
    return {};
}

void ScriptBrainEntities::FinishAttractorBrain(std::int32_t) {
    Unimplemented("Brains", "FinishAttractorBrain (CTaskSimpleFinishBrain)");
}

}
