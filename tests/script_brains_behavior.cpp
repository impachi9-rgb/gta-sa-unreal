// CScriptsForBrains (docs/notes/script-brains.ru.md): registration, an object brain that waits
// for the player, starts, stops and starts again, a ped brain that waits for its script, and the
// commands of the shop scripts that compute in the core.
#include "AnimBlendHierarchy.h"
#include "ScriptBrains.h"
#include "ScriptVm.h"
#include "ScriptWorld.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace {

using namespace sa::scm;

int failures = 0;
void Check(bool condition, const std::string& what) {
    if (!condition) {
        ++failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

// Entities by handle; the streamed scripts the "streaming" has loaded.
struct Entities : ScriptBrainEntities {
    std::map<std::int32_t, ObjectBrainState> objects;
    std::map<std::int32_t, std::int32_t> objectModels;
    std::map<std::int32_t, Vec3> objectPositions;
    std::map<std::int32_t, PedBrainState> peds;
    std::map<std::int32_t, std::int32_t> pedModels;
    Vec3 player{};
    bool playerExists{true};
    PedBrainState* Ped(std::int32_t h) override { auto it = peds.find(h); return it == peds.end() ? nullptr : &it->second; }
    ObjectBrainState* Object(std::int32_t h) override {
        auto it = objects.find(h);
        return it == objects.end() ? nullptr : &it->second;
    }
    std::int32_t ObjectModel(std::int32_t h) override { return objectModels[h]; }
    std::int32_t PedModel(std::int32_t h) override { return pedModels[h]; }
    Vec3 ObjectPosition(std::int32_t h) override { return objectPositions[h]; }
    bool PlayerExists() override { return playerExists; }
    Vec3 PlayerCentreOfWorld() override { return player; }
};

struct Game : ScriptGame {
    std::map<int, bool> loaded;
    std::vector<int> requests, released;
    bool HasStreamedScriptLoaded(int i) override { return loaded[i]; }
    void RequestStreamedScript(int i) override { requests.push_back(i); }
    void MarkStreamedScriptAsNoLongerNeeded(int i) override { released.push_back(i); }
};

int ActiveScriptsAt(ScriptVm& vm, std::uint32_t base) {
    int n = 0;
    for (int i = vm.activeScripts; i >= 0; i = vm.scripts[i].next) {
        n += vm.scripts[i].baseIp == base ? 1 : 0;
    }
    return n;
}

void Registration() {
    ScriptBrains b;
    b.Init();
    b.AddNewScriptBrain(11, 1234, 100, kBrainObject, 2, 6.0f);
    b.AddNewScriptBrain(12, 1235, 50, kBrainObject, -1, -3.0f);
    b.AddNewStreamedScriptBrainForCodeUse(41, "PCHAIR", kBrainAttractor);
    Check(b.brains[0].streamedScript == 11 && b.brains[0].Model() == 1234 && b.brains[0].Priority() == 100,
          "object brain: script, model, chance");
    Check(b.brains[0].objectGroup == 2 && b.brains[0].radius == 6.0f && b.brains[0].active, "group, radius, active");
    Check(b.brains[1].radius == 5.0f, "a negative radius becomes 5");
    Check(b.brains[2].attachType == kBrainAttractor && b.brains[2].objectGroup == -1 && b.brains[2].radius == 5.0f,
          "code brain: type, no group, radius 5");
    Check(b.GetIndexOfScriptBrainWithThisName("pchair", kBrainAttractor) == 2, "name lookup ignores case");
    Check(b.GetIndexOfScriptBrainWithThisName("PCHAIR", kBrainCodePed) == -1, "name lookup by type");
    b.SwitchAllObjectBrainsWithThisId(2, false);
    Check(!b.brains[0].active && b.brains[1].active, "switch by group");
    b.SwitchAllObjectBrainsWithThisId(-1, false);
    Check(b.brains[1].active, "a negative group switches nothing");
    for (int i = 3; i < ScriptBrains::kBrains; ++i) {
        b.AddNewScriptBrain(static_cast<std::int16_t>(i), 1, 1, kBrainObject, -1, 1.0f);
    }
    b.AddNewScriptBrain(99, 1, 1, kBrainObject, -1, 1.0f);
    Check(b.brains[ScriptBrains::kBrains - 1].streamedScript == ScriptBrains::kBrains - 1, "a full table drops the new one");
}

void ObjectBrain() {
    Entities e;
    Game game;
    std::vector<std::uint8_t> script = {0x4E, 0x00}; // TERMINATE_THIS_SCRIPT
    ScriptHost host;
    host.random = [] { return 0; };
    ScriptVm vm(host);
    ScriptWorld world;
    world.brains = &e;
    world.game = &game;
    vm.SetWorld(world);
    vm.SetStreamedScript(11, script);
    vm.brains.AddNewScriptBrain(11, 1234, 100, kBrainObject, -1, 6.0f);

    const std::int32_t gym = 0x0501;
    e.objects[gym] = {};
    e.objectModels[gym] = 1234;
    e.objectPositions[gym] = {10.0f, 0.0f, 0.0f};
    e.player = {100.0f, 0.0f, 0.0f};
    vm.brains.CheckIfNewEntityNeedsScript(vm, true, gym, kBrainObject);
    Check(e.objects[gym].status == 1 && e.objects[gym].brainToLoad == 0, "a new object of the model waits (status 1)");
    Check(vm.brains.waiting[ScriptBrains::kWaiting - 1].used && vm.brains.waiting[ScriptBrains::kWaiting - 1].handle == gym, "it takes the last free entry of the waiting array");
    Check(game.requests == std::vector<int>{11}, "its script is requested");

    vm.brains.ProcessWaitingForScriptBrainArray(vm);
    Check(e.objects[gym].status == 1, "out of range it keeps waiting");
    e.player = {15.9f, 0.0f, 0.0f};
    vm.brains.ProcessWaitingForScriptBrainArray(vm);
    Check(e.objects[gym].status == 2, "in range (5.9 < 6) without the script: status 2, requested");
    game.loaded[11] = true;
    vm.brains.ProcessWaitingForScriptBrainArray(vm);
    Check(e.objects[gym].status == 3, "with the script loaded it runs (status 3)");
    Check(ActiveScriptsAt(vm, StreamedScriptAddress(11)) == 1, "one brain script started");
    Check(vm.streamedScriptUsers[11] == 1, "the streamed script has a user");
    int started = -1;
    for (int i = vm.activeScripts; i >= 0; i = vm.scripts[i].next) {
        if (vm.scripts[i].baseIp == StreamedScriptAddress(11)) {
            started = i;
        }
    }
    Check(started >= 0 && vm.scripts[started].locals[0] == gym && vm.scripts[started].externalType == kBrainObject,
          "local 0 holds the object, external type 1");
    vm.brains.ProcessWaitingForScriptBrainArray(vm);
    Check(ActiveScriptsAt(vm, StreamedScriptAddress(11)) == 1, "a running brain does not start twice");

    vm.Process(); // the script terminates
    Check(e.objects[gym].status == 1, "a finished object brain waits for the player again");
    Check(vm.streamedScriptUsers[11] == 0, "the user is gone");
    vm.brains.ProcessWaitingForScriptBrainArray(vm);
    Check(e.objects[gym].status == 3, "still in range: it starts again");

    vm.brains.ObjectRemoved(vm, gym);
    Check(e.objects[gym].status == 0 && e.objects[gym].brainToLoad == -1, "a removed object forgets its brain");
    Check(!vm.brains.waiting[ScriptBrains::kWaiting - 1].used, "and leaves the waiting array");
    Check(!game.released.empty() && game.released.back() == 11, "its script is let go");

    // A brain switched off does not attach to new objects; a chance of 0 never comes up.
    const std::int32_t other = 0x0601;
    e.objects[other] = {};
    e.objectModels[other] = 1234;
    vm.brains.brains[0].active = false;
    vm.brains.CheckIfNewEntityNeedsScript(vm, true, other, kBrainObject);
    Check(e.objects[other].status == 0, "an inactive brain is not attached");
    vm.brains.brains[0].active = true;
    vm.brains.AddNewScriptBrain(11, 1300, 0, kBrainObject, -1, 6.0f);
    e.objectModels[other] = 1300;
    vm.brains.CheckIfNewEntityNeedsScript(vm, true, other, kBrainObject);
    Check(e.objects[other].status == 0, "chance 0 never attaches");
    e.playerExists = false;
    e.objectModels[other] = 1234;
    vm.brains.CheckIfNewEntityNeedsScript(vm, true, other, kBrainObject);
    Check(e.objects[other].status == 3, "with the script already loaded a new object starts at once");
}

void PedBrain() {
    Entities e;
    Game game;
    ScriptHost host;
    host.random = [] { return 0; };
    ScriptVm vm(host);
    ScriptWorld world;
    world.brains = &e;
    world.game = &game;
    vm.SetWorld(world);
    vm.SetStreamedScript(19, {0x4E, 0x00});
    vm.brains.AddNewScriptBrain(19, 28, 100, kBrainRandomPed, -1, -1.0f);
    const std::int32_t dealer = 0x0203;
    e.peds[dealer] = {};
    e.pedModels[dealer] = 28;
    vm.brains.CheckIfNewEntityNeedsScript(vm, false, dealer, kBrainRandomPed);
    Check(e.peds[dealer].waitingForScriptBrain && e.peds[dealer].brainToLoad == 0, "a ped waits for its brain");
    vm.brains.ProcessWaitingForScriptBrainArray(vm);
    Check(e.peds[dealer].waitingForScriptBrain, "without the script it keeps waiting");
    game.loaded[19] = true;
    vm.brains.ProcessWaitingForScriptBrainArray(vm);
    Check(e.peds[dealer].hasScriptBrain && !e.peds[dealer].waitingForScriptBrain && e.peds[dealer].brainToLoad == -1,
          "loaded: the ped has its brain");
    Check(!vm.brains.waiting[ScriptBrains::kWaiting - 1].used, "and left the waiting array");
    vm.Process();
    Check(!e.peds[dealer].hasScriptBrain, "the brain script ends: the ped loses it");
}

// Commands that compute in the core, run from a tiny script.
void Commands() {
    ScriptHost host;
    host.log = [](std::string_view m) { std::printf("vm: %.*s\n", static_cast<int>(m.size()), m.data()); };
    ScriptVm vm(host);
    std::vector<std::uint8_t> code;
    auto op = [&](std::uint16_t o) { code.push_back(o & 0xFF); code.push_back(o >> 8); };
    auto f32 = [&](float v) { code.push_back(6); auto u = std::bit_cast<std::uint32_t>(v); for (int i = 0; i < 4; ++i) code.push_back((u >> (8 * i)) & 0xFF); };
    auto lvar = [&](std::uint16_t i) { code.push_back(3); code.push_back(i & 0xFF); code.push_back(i >> 8); };
    op(0x02F6); f32(30.0f); lvar(0);            // SIN 30 -> local 0
    op(0x02F7); f32(60.0f); lvar(1);            // COS 60 -> local 1
    op(0x018D); f32(1.5f); f32(2.0f); f32(3.0f); code.push_back(4); code.push_back(7); lvar(2);
    op(0x09A9); code.push_back(9); for (char c : std::string("PCHAIR\0\0", 8)) code.push_back(c); lvar(3);
    op(0x0844); lvar(4);                          // IS_VAR_TEXT_LABEL_EMPTY local 4 (zero)
    op(0x004D); code.push_back(1); for (int i = 0; i < 4; ++i) code.push_back(0xFF); // GOTO_IF_FALSE -1 (never)
    op(0x0001); code.push_back(4); code.push_back(0); // WAIT 0
    std::vector<std::uint8_t> main(code);
    main.resize(main.size() + 64, 0);
    vm.Init(main);
    RunningScript* s = vm.StartTestScript();
    vm.ProcessScript(*s);
    const float k = std::bit_cast<float>(0x3C8EFA35u);
    Check(s->locals[0] == std::bit_cast<std::int32_t>(static_cast<float>(std::sin(static_cast<double>(30.0f * k)))),
          "SIN of degrees");
    Check(s->locals[1] == std::bit_cast<std::int32_t>(static_cast<float>(std::cos(static_cast<double>(60.0f * k)))),
          "COS of degrees");
    Check(s->locals[2] == std::bit_cast<std::int32_t>(1.5f), "ADD_CONTINUOUS_SOUND stores the bits of x");
    Check(static_cast<std::uint32_t>(s->locals[3]) == sa::UppercaseKey("PCHAIR"), "GET_HASH_KEY");
    Check(!s->halted && s->condResult, "IS_VAR_TEXT_LABEL_EMPTY of a zero local; the script ran through");
    if (s->halted) {
        std::printf("halted at %u\n", s->ip);
    }
}

}

int main() {
    Registration();
    ObjectBrain();
    PedBrain();
    Commands();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("script_brains_behavior: all checks passed\n");
    return 0;
}
