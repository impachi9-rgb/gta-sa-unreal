#include "ScriptVm.h"
#include "ScmAssembler.h"
#include "PlayerControl.h"
#include "ExeTablesForTests.h"

#include <bit>
#include <cstring>
#include <iostream>
#include <map>
#include <optional>
#include <vector>
#include <string>
#include <utility>

// Behaviour of the script VM core: expectations from the gta_sa.exe 1.0 US disassembly
// (CRunningScript readers 0x464080.., ProcessCommands0To99 0x465E60, Process 0x469F00).
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

struct Fixture {
    std::uint32_t time{};
    float step{1.0f};
    std::string log;
    sa::scm::ScriptVm vm;

    Fixture() : vm(MakeHost()) {}

    sa::scm::ScriptHost MakeHost() {
        sa::scm::ScriptHost host;
        host.timeInMilliseconds = [this] { return time; };
        host.timeStep = [this] { return step; };
        host.timeStepNonClipped = [this] { return step; };
        host.log = [this](std::string_view text) { log += std::string(text) + '\n'; };
        return host;
    }

    sa::scm::RunningScript& Run(const scmtest::Code& code) {
        std::memcpy(&vm.scriptSpace[code.origin], code.bytes.data(), code.bytes.size());
        auto& s = *vm.StartNewScript(code.origin);
        vm.Process();
        return s;
    }

    std::int32_t G(std::uint32_t offset) { return vm.GetGlobal(offset); }
    float GF(std::uint32_t offset) { return std::bit_cast<float>(vm.GetGlobal(offset)); }
};

constexpr std::uint32_t kCode = 0x1000;

void Arithmetic() {
    Fixture f;
    scmtest::Code c{{}, kCode};
    c.Op(0x0004).G(8).I32(7);                 // $8 = 7
    c.Op(0x0008).G(8).I8(-3);                 // $8 += -3
    c.Op(0x0010).G(8).I16(1000);              // $8 *= 1000
    c.Op(0x0014).G(8).I8(7);                  // $8 /= 7 -> 571
    c.Op(0x0005).G(12).F(1.5f);
    c.Op(0x0011).G(12).F(3.0f);               // 4.5
    c.Op(0x0006).L(0).I8(-9);
    c.Op(0x0095).L(0);                        // abs -> 9
    c.Op(0x008D).G(16).L(0);                  // $16 = (float)9
    c.Op(0x0005).G(20).F(-2.75f);
    c.Op(0x008C).G(24).G(20);                 // $24 = (int)-2.75 = -2
    c.Op(0x0084).G(28).G(8);                  // copy
    c.Op(0x0060).G(28).G(8);                  // $28 -= $8 -> 0
    c.Op(0x0001).I8(0);
    auto& s = f.Run(c);
    Check(f.G(8) == 571, "integer set, add, multiply and truncating divide");
    Check(f.GF(12) == 4.5f, "float multiply");
    Check(s.locals[0] == 9, "ABS of a local");
    Check(f.GF(16) == 9.0f, "int to float");
    Check(f.G(24) == -2, "float to int truncates");
    Check(f.G(28) == 0, "var minus var");
    Check(s.ip == c.Here(), "WAIT stops after its parameter");
}

void Conditions() {
    Fixture f;
    scmtest::Code c{{}, kCode};
    c.Op(0x0004).G(8).I8(5);
    // if ($8 > 4) && !($8 == 6) -> $12 = 1
    c.Op(0x00D6).I8(1);
    c.Op(0x0018).G(8).I8(4);
    c.Op(0x0038, true).G(8).I8(6);
    const auto skip = (c.Op(0x004D), c.Label());
    c.Op(0x0004).G(12).I8(1);
    c.Patch(skip, static_cast<std::int32_t>(c.Here()));
    // if 3 > $8 or 5 >= $8 -> $16 = 1
    c.Op(0x00D6).I8(21);
    c.Op(0x001A).I8(3).G(8);
    c.Op(0x002A).I8(5).G(8);
    const auto skip2 = (c.Op(0x004D), c.Label());
    c.Op(0x0004).G(16).I8(1);
    c.Patch(skip2, static_cast<std::int32_t>(c.Here()));
    // NaN compares false.
    c.Op(0x0005).G(20).F(std::bit_cast<float>(0x7FC00000u));
    c.Op(0x0020).G(20).F(0.0f);
    const auto skip3 = (c.Op(0x004D), c.Label());
    c.Op(0x0004).G(24).I8(1);
    c.Patch(skip3, static_cast<std::int32_t>(c.Here()));
    c.Op(0x0001).I8(0);
    f.Run(c);
    Check(f.G(12) == 1, "AND chain with a NOT condition");
    Check(f.G(16) == 1, "OR chain");
    Check(f.G(24) == 0, "NaN is not greater than zero");
}

void GosubSwitchAndScripts() {
    Fixture f;
    scmtest::Code c{{}, kCode};
    const auto sub = (c.Op(0x0050), c.Label());
    c.Op(0x0006).L(3).I8(42);
    c.Op(0x0871).L(3).I8(3).I8(1);
    const auto def = c.Label();
    c.I8(7);  const auto l7 = c.Label();
    c.I8(42); const auto l42 = c.Label();
    c.I8(99); const auto l99 = c.Label();
    c.I8(0).I8(0).I8(0).I8(0).I8(0).I8(0).I8(0).I8(0);
    const std::uint32_t defaultAt = c.Here();
    c.Op(0x0004).G(8).I8(-1);
    c.Op(0x0001).I8(0);
    const std::uint32_t at42 = c.Here();
    c.Op(0x0004).G(8).I8(42);
    // A new script with two arguments, and the end of this one.
    const auto child = (c.Op(0x004F), c.Label());
    c.L(3).F(2.5f).End();
    c.Op(0x0001).I32(100);
    const std::uint32_t subAt = c.Here();
    c.Op(0x0004).G(12).I8(1);
    c.Op(0x0051);
    const std::uint32_t childAt = c.Here();
    c.Op(0x03A4).Short("Child1");
    c.Op(0x0084).G(16).L(0);
    c.Op(0x0086).G(20).L(1);
    c.Op(0x004E);
    c.Patch(sub, static_cast<std::int32_t>(subAt));
    c.Patch(def, static_cast<std::int32_t>(defaultAt));
    c.Patch(l7, static_cast<std::int32_t>(defaultAt));
    c.Patch(l42, static_cast<std::int32_t>(at42));
    c.Patch(l99, static_cast<std::int32_t>(defaultAt));
    c.Patch(child, static_cast<std::int32_t>(childAt));
    auto& s = f.Run(c);
    Check(f.G(12) == 1 && s.stackDepth == 0, "GOSUB and RETURN");
    Check(f.G(8) == 42, "SWITCH_START jumps to the matching case");
    Check(s.wakeTime == 100, "the parent waits");
    // The child runs in the same frame: it was added at the head, before the parent, so
    // it runs next frame.
    f.vm.Process();
    Check(f.G(16) == 42 && f.GF(20) == 2.5f, "START_NEW_SCRIPT passes its arguments as locals");
    Check(f.vm.activeScripts == f.vm.IndexOf(s), "TERMINATE_THIS_SCRIPT returns the child to the idle list");
    const auto& child1 = f.vm.scripts[f.vm.idleScripts];
    Check(child1.Name() == "child1" && !child1.isActive, "SCRIPT_NAME lowercases; the ended script is inactive");
}

void TimersAndWait() {
    Fixture f;
    f.step = 1.0f; // 20 ms
    scmtest::Code c{{}, kCode};
    c.Op(0x0001).I16(50);
    c.Op(0x0004).G(8).I8(1);
    c.Op(0x0001).I8(0);
    auto& s = f.Run(c);
    Check(s.locals[sa::scm::kTimerA] == 20 && s.locals[sa::scm::kTimerB] == 20, "timers add the step in ms");
    Check(f.G(8) == 0, "WAIT holds the script");
    f.time = 49;
    f.vm.Process();
    Check(f.G(8) == 0, "not before the wake time");
    f.time = 50;
    f.vm.Process();
    Check(f.G(8) == 1, "resumes at the wake time");
    f.step = 0.8f; // 16 ms
    f.vm.Process();
    Check(s.locals[sa::scm::kTimerA] == 20 + 20 + 20 + 16, "timer step truncates 0.8 * 0.02 * 1000");
    Check(f.vm.missionLocals[sa::scm::kTimerA] == 76, "mission timers advance too");
}

void TimedMaths() {
    Fixture f;
    f.step = 1.5f;
    scmtest::Code c{{}, kCode};
    c.Op(0x0005).G(8).F(10.0f);
    c.Op(0x0078).G(8).F(2.0f);   // += 1.5 * 2
    c.Op(0x0007).L(0).F(1.0f);
    c.Op(0x0082).L(0).G(8);      // lvar -= 1.5 * $8 -> 1 - 19.5
    c.Op(0x0001).I8(0);
    auto& s = f.Run(c);
    Check(f.GF(8) == 13.0f, "ADD_TIMED_VAL_TO_FLOAT_VAR");
    Check(std::bit_cast<float>(s.locals[0]) == -18.5f, "SUB_TIMED_FLOAT_VAR_FROM_FLOAT_LVAR");
}

void ArraysAndLabels() {
    Fixture f;
    scmtest::Code c{{}, kCode};
    c.Op(0x0004).G(8).I8(2);                                  // global index
    c.Op(0x0006).L(1).I8(3);                                  // local index
    c.Op(0x0004).Arr(7, 40, 8, true).I16(1234);              // $40[2] = $48
    c.Op(0x0006).Arr(8, 4, 1, false).I8(77);                 // local 4[3] = local 7
    c.Op(0x0084).G(60).Arr(7, 40, 8, true);
    c.Op(0x05A9).G(64).Short("ABC");
    c.Op(0x06D1).G(72).Pascal("LONGER_LABEL");
    c.Op(0x05AD).G(64).Short("ABC");
    const auto skip = (c.Op(0x004D), c.Label());
    c.Op(0x0004).G(96).I8(1);
    c.Patch(skip, static_cast<std::int32_t>(c.Here()));
    c.Op(0x05AD).G(64).Short("abc");
    const auto skip2 = (c.Op(0x004D), c.Label());
    c.Op(0x0004).G(100).I8(1);
    c.Patch(skip2, static_cast<std::int32_t>(c.Here()));
    c.Op(0x0001).I8(0);
    auto& s = f.Run(c);
    Check(f.G(48) == 1234 && f.G(60) == 1234, "global array with a global index");
    Check(s.locals[7] == 77, "local array with a local index");
    Check(std::memcmp(&f.vm.scriptSpace[64], "ABC\0\0\0\0\0", 8) == 0, "short label padded with zeros");
    Check(std::memcmp(&f.vm.scriptSpace[72], "LONGER_LABEL\0\0\0\0", 16) == 0, "long label from a pascal string");
    Check(f.G(96) == 1 && f.G(100) == 0, "text label comparison is case-sensitive");
}

void Faults() {
    Fixture f;
    scmtest::Code c{{}, kCode};
    c.Op(0x0004).G(8).I8(0);
    c.Op(0x0016).L(0).G(8);  // integer division by zero
    c.Op(0x0004).G(12).I8(1);
    auto& s = f.Run(c);
    Check(s.halted && f.G(12) == 0, "a division by zero stops the script");
    Check(f.log.find("division") != std::string::npos, "and is logged");

    Fixture g;
    scmtest::Code d{{}, kCode};
    d.Op(0x0004).G(8).I8(3);
    d.Op(0x0964).I8(1);  // CREATE_MENU_GRID: handled by the executable, not ported here
    auto& t = g.Run(d);
    Check(t.halted && t.ip == kCode + 7 && g.vm.UnportedSeen().size() == 1, "unported commands stop at their opcode");

    Fixture h;
    scmtest::Code e{{}, kCode};
    e.Op(0x003D);        // the executable has no case: the loop ends for this frame
    e.Op(0x0004).G(8).I8(1);
    e.Op(0x0001).I8(0);
    auto& u = h.Run(e);
    Check(!u.halted && h.G(8) == 0 && u.ip == kCode + 2, "an undefined command yields the frame");
    h.vm.Process();
    Check(h.G(8) == 1, "and the script continues after the opcode");
}

// A world whose peds get handles 0x100, 0x200, ... and that records released mission entities.
struct HandlePeds : sa::scm::ScriptPeds {
    std::int32_t next{0x100};
    std::int32_t Create(int, int, sa::scm::Vec3, bool) override { return std::exchange(next, next + 0x100); }
    void Delete(std::int32_t) override {}
};
struct ReleaseGame : sa::scm::ScriptGame {
    int released{};
    void ReleaseMissionEntity(int, std::int32_t) override { ++released; }
};

void MissionCleanupAndStreamedScripts() {
    Fixture f;
    HandlePeds peds;
    ReleaseGame game;
    sa::scm::ScriptWorld world;
    world.peds = &peds;
    world.game = &game;
    f.vm.SetWorld(world);
    // A mission script's CREATE_CHAR goes on the cleanup list, DELETE_CHAR takes it off.
    scmtest::Code c{{}, kCode};
    c.Op(0x009A).I8(4).I16(105).F(1.0f).F(2.0f).F(3.0f).G(8);
    c.Op(0x009A).I8(4).I16(105).F(1.0f).F(2.0f).F(3.0f).G(12);
    c.Op(0x009B).G(8);
    c.Op(0x0001).I8(0);
    c.Op(0x004E);
    std::memcpy(&f.vm.scriptSpace[c.origin], c.bytes.data(), c.bytes.size());
    auto& s = *f.vm.StartNewScript(c.origin);
    s.usesMissionCleanup = true;
    f.vm.Process();
    Check(f.G(8) == 0x100 && f.G(12) == 0x200, "CREATE_CHAR stores the handle");
    Check(f.vm.missionCleanupCount == 1 && f.vm.missionCleanup[0].type == 0 &&
          f.vm.missionCleanup[1].type == 2 && f.vm.missionCleanup[1].handle == 0x200,
        "a mission ped is on the cleanup list until DELETE_CHAR takes it off");
    Check(game.released == 1, "the removal releases the mission entity");

    // DONT_REMOVE_CHAR takes the ped off the list even from a script without mission cleanup.
    scmtest::Code d{{}, kCode + 0x100};
    d.Op(0x01C5).G(12);
    d.Op(0x0001).I8(0);
    d.Op(0x004E);
    f.Run(d);
    Check(f.vm.missionCleanupCount == 0, "DONT_REMOVE_CHAR ignores the mission flag");

    // STORE_CAR_CHAR_IS_IN without mission cleanup returns the stored car, not the ped's.
    scmtest::Code e{{}, kCode + 0x200};
    e.Op(0x00D9).G(8).G(16);
    e.Op(0x0001).I8(0);
    e.Op(0x004E);
    f.Run(e);
    Check(f.G(16) == -1, "STORE_CAR_CHAR_IS_IN keeps StoreVehicleIndex outside a mission");

    // START_NEW_STREAMED_SCRIPT: the new script starts at the streamed script's first byte as an
    // external script, one more user, the arguments in its locals.
    f.vm.streamedScriptEntries.push_back({"test", 0, 4});
    f.vm.SetStreamedScript(0, {0x01, 0x00, 0x04, 0x00});
    scmtest::Code g{{}, kCode + 0x300};
    g.Op(0x0913).I8(0).I8(7).F(0.5f).End();
    g.Op(0x0001).I8(0);
    g.Op(0x004E);
    f.Run(g);
    const sa::scm::RunningScript& streamed = f.vm.scripts[static_cast<std::size_t>(f.vm.activeScripts)];
    Check(streamed.baseIp == sa::scm::StreamedScriptAddress(0) && streamed.isExternal, "streamed script base and flag");
    Check(streamed.locals[0] == 7 && std::bit_cast<float>(streamed.locals[1]) == 0.5f, "streamed script arguments");
    Check(f.vm.streamedScriptUsers[0] == 1, "streamed script users");

    // SET_MINIGAME_IN_PROGRESS and the condition.
    scmtest::Code m{{}, kCode + 0x400};
    m.Op(0x09BD).I8(1);
    m.Op(0x09BE);
    m.Op(0x004D).I32(static_cast<std::int32_t>(kCode + 0x400 + 20));
    m.Op(0x0004).G(20).I8(1);
    m.Op(0x0001).I8(0);
    m.Op(0x004E);
    auto& mg = f.Run(m);
    Check(f.vm.miniGameInProgress && !f.vm.displayNonMiniGameHelpMessages && mg.isTextBlockOverride && f.G(20) == 1,
        "SET_MINIGAME_IN_PROGRESS sets the global and script flags");
}

void RandomRanges() {
    Fixture f;
    std::int32_t next = 0;
    // A host whose rand() answers 16384, then 32767.
    sa::scm::ScriptHost host = f.MakeHost();
    const std::int32_t values[] = {16384, 32767, 16384};
    host.random = [&] { return values[next++]; };
    sa::scm::ScriptVm vm(host);
    scmtest::Code c{{}, kCode};
    c.Op(0x0209).I8(-10).I8(10).G(8);              // 16384 / 32768 * 20 = 10, -10 + 10 = 0
    c.Op(0x0208).F(1.0f).F(3.0f).G(12);            // 32767 * 3.0518509e-5 * 2 + 1
    c.Op(0x0209).I32(0).I32(0x7FFFFFFF).G(16);     // 0.5 * 2^31 - 1, rounded to 2^30, plus 0
    c.Op(0x0001).I8(0);
    std::memcpy(&vm.scriptSpace[c.origin], c.bytes.data(), c.bytes.size());
    vm.StartNewScript(c.origin);
    vm.Process();
    Check(vm.GetGlobal(8) == 0, "GENERATE_RANDOM_INT_IN_RANGE");
    const float unit = 32767.0f * std::bit_cast<float>(0x38000100u);
    Check(std::bit_cast<float>(vm.GetGlobal(12)) == unit * 2.0f + 1.0f, "GENERATE_RANDOM_FLOAT_IN_RANGE");
    Check(vm.GetGlobal(16) == 0x40000000, "the int range product rounds to single precision");
}

}

// The story commands after SWEET1 (ScriptCommandsStory.cpp): what each case computes itself.
struct StoryWorld : sa::scm::ScriptGame, sa::scm::ScriptVehicles, sa::scm::ScriptTasks {
    sa::scm::Vec3 low{}, high{};
    float health{};
    int padState{};
    bool justOut{};
    int lookTime{}, fleeTime{}, dieFlags{};
    float fleeRadius{}, heading{}, dieDelta{};
    std::string dieAnim, dieBlock;
    void ClearAreaOfCars(sa::scm::Vec3 a, sa::scm::Vec3 b) override { low = a; high = b; }
    float GetHealth(std::int32_t) override { return health; }
    int GetPadState(int, int) override { return padState; }
    bool JustOutOfFrontEnd() override { return justOut; }
    bool nodeFound{};
    bool GetClosestCarNode(sa::scm::Vec3, sa::scm::Vec3& node) override {
        node = {7.0f, 8.0f, 9.0f};
        return nodeFound;
    }
    void LookAbout(std::int32_t, int ms) override { lookTime = ms; }
    void SmartFleeChar(std::int32_t, std::int32_t, float radius, int ms) override { fleeRadius = radius; fleeTime = ms; }
    void AchieveHeading(std::int32_t, float radians) override { heading = radians; }
    void DieNamedAnim(std::int32_t, std::string_view anim, std::string_view block, float delta, int flags) override {
        dieAnim = anim; dieBlock = block; dieDelta = delta; dieFlags = flags;
    }
};

void StoryCommands() {
    Fixture f;
    StoryWorld w;
    sa::scm::ScriptWorld world;
    world.game = &w;
    world.vehicles = &w;
    world.tasks = &w;
    f.vm.SetWorld(world);
    scmtest::Code c{{}, kCode};
    c.Op(0x03BA).F(5.0f).F(-1.0f).F(2.0f).F(1.0f).F(3.0f).F(2.0f);   // CLEAR_AREA_OF_CARS
    c.Op(0x05C9).I8(1).I8(-1);                                         // TASK_LOOK_ABOUT -1
    c.Op(0x05DD).I8(1).I8(2).F(1.0f).I8(-1);                           // TASK_SMART_FLEE_CHAR
    c.Op(0x05D4).I8(1).F(90.0f);                                       // TASK_ACHIEVE_HEADING
    c.Op(0x0829).I8(1).Short("KO_SHOT").Short("PED").F(4.0f).I8(1);    // TASK_DIE_NAMED_ANIM
    c.Op(0x0227).I8(1).G(8);                                           // GET_CAR_HEALTH
    c.Op(0x0001).I8(0);
    w.health = 250.9f;
    f.Run(c);
    Check(w.low.x == 1.0f && w.high.x == 5.0f && w.low.y == -1.0f && w.high.y == 3.0f && w.low.z == 2.0f &&
              w.high.z == 2.0f,
        "CLEAR_AREA_OF_CARS sorts each axis");
    Check(w.lookTime == 20000, "TASK_LOOK_ABOUT -1 is 20 seconds");
    Check(w.fleeRadius == static_cast<float>(0x3F800000) && w.fleeTime == -1,
        "TASK_SMART_FLEE_CHAR converts the radius bits with FILD and keeps the time");
    Check(w.heading == 90.0f * 0.0174533f, "TASK_ACHIEVE_HEADING multiplies by the single 0.0174533");
    Check(w.dieAnim == "KO_SHOT" && w.dieBlock == "PED" && w.dieDelta == 4.0f && w.dieFlags == 0xD0,
        "TASK_DIE_NAMED_ANIM reads two labels and turns the flag into 0xD0");
    Check(f.G(8) == 250, "GET_CAR_HEALTH truncates");

    std::uint32_t at = kCode + 0x200;
    auto condition = [&](auto write) {
        scmtest::Code d{{}, at};
        write(d);
        d.Op(0x0001).I8(0);
        at += 0x40;
        return f.Run(d).condResult;
    };
    const auto healthGreater = [](scmtest::Code& d) { d.Op(0x0185).I8(1).I16(250); };
    Check(condition(healthGreater), "IS_CAR_HEALTH_GREATER: 250 < 250.9");
    w.health = 250.0f;
    Check(!condition(healthGreater), "IS_CAR_HEALTH_GREATER: equal is not greater");
    w.health = std::bit_cast<float>(0x7FC00000u);
    Check(!condition(healthGreater), "IS_CAR_HEALTH_GREATER: NaN is false");
    const auto button = [](scmtest::Code& d) { d.Op(0x00E1).I8(0).I32(0x10011); };
    w.padState = 1;
    Check(condition(button), "IS_BUTTON_PRESSED with a pressed button");
    w.justOut = true;
    Check(!condition(button), "IS_BUTTON_PRESSED is false just out of the front end");
    const auto node = [](scmtest::Code& d) { d.Op(0x02C1).F(1.0f).F(2.0f).F(3.0f).G(20).G(24).G(28); };
    w.nodeFound = true;
    Check(condition(node) && std::bit_cast<float>(f.G(24)) == 8.0f, "GET_CLOSEST_CAR_NODE sets the flag and the node");
    w.nodeFound = false;
    Check(!condition(node) && f.G(20) == 0 && f.G(28) == 0, "GET_CLOSEST_CAR_NODE without a node: false and 0, 0, 0");
}

// The SHRANGE commands (ScriptCommandsRange.cpp, bug 205): layouts and what each case passes on.
struct RangeWorld : sa::scm::ScriptPeds, sa::scm::ScriptGame, sa::scm::ScriptText, sa::scm::ScriptObjects,
                    sa::scm::ScriptShopScripts, sa::scm::ScriptTasks {
    std::string playedAnim, playedBlock, askedAnim;
    void PlayAnim(std::int32_t, std::string_view anim, std::string_view block, float, bool, bool, bool, bool, int,
                  bool) override {
        playedAnim = anim;
        playedBlock = block;
    }
    bool IsPlayingAnim(std::int32_t, std::string_view anim) override {
        askedAnim = anim;
        return true;
    }
    sa::scm::Vec3 at{};
    bool mission{};
    std::int32_t removedMaker{-1}, visibleObject{-1};
    bool visible{true}, duckOn{true}, cycleOn{true};
    int duckPad{-1}, cyclePad{-1};
    std::string bigCleared, counterLabel;
    std::uint16_t counterVar{}, counterType{};
    std::int32_t counterLine{-1};
    std::int32_t CreateRandom(sa::scm::Vec3 p, bool m) override { at = p; mission = m; return 0x4400; }
    void RemoveCharDecisionMaker(std::int32_t maker) override { removedMaker = maker; }
    int current{};
    int GetCurrentWeapon(std::int32_t) override { return current; }
    bool IsWeaponTypeMelee(int type) override { return type >= 1 && type <= 15; }
    bool DoesDecisionMakerExist(std::int32_t maker) override { return maker == 0x1234; }
    bool Exists(std::int32_t) override { return true; }
    void ClearThisBigPrint(std::string_view key) override { bigCleared = key; }
    void SetVisible(std::int32_t object, bool on) override { visibleObject = object; visible = on; }
    void SetDuckButton(int pad, bool on) override { duckPad = pad; duckOn = on; }
    void SetCycleWeaponButton(int pad, bool on) override { cyclePad = pad; cycleOn = on; }
    void AddOnscreenCounterWithString(std::uint16_t var, std::uint16_t type, std::string_view label,
                                      std::int32_t line) override {
        counterVar = var; counterType = type; counterLabel = label; counterLine = line;
    }
};

void RangeCommands() {
    Fixture f;
    RangeWorld w;
    sa::scm::ScriptWorld world;
    world.peds = &w;
    world.game = &w;
    world.text = &w;
    world.objects = &w;
    world.shopScripts = &w;
    world.tasks = &w;
    f.vm.SetWorld(world);
    scmtest::Code c{{}, kCode};
    c.Op(0x0812).I8(1).Pascal("SHP_G_LIFT_IN").Pascal("WEAPONS").F(1000.0f).I8(0).I8(0).I8(0).I8(1).I8(-1);
    c.Op(0x0611).I8(1).Pascal("SHP_G_LIFT_IN");
    c.Op(0x0376).F(1.0f).F(2.0f).F(-100.0f).G(8);                     // CREATE_RANDOM_CHAR
    c.Op(0x03C4).G(400).I32(0x10001).Short("ANR_37");                 // DISPLAY_ONSCREEN_COUNTER_WITH_STRING
    c.Op(0x03D6).Short("ANR_6");                                       // CLEAR_THIS_BIG_PRINT
    c.Op(0x065C).I32(0x1234);                                          // REMOVE_DECISION_MAKER
    c.Op(0x0750).I8(7).I8(0);                                          // SET_OBJECT_VISIBLE
    c.Op(0x082A).I8(0).I8(0);                                          // SET_PLAYER_DUCK_BUTTON
    c.Op(0x0992).I8(0).I8(1);                                          // SET_PLAYER_CYCLE_WEAPON_BUTTON
    c.Op(0x0004).G(12).I8(1);
    c.Op(0x00D6).I8(0);
    c.Op(0x0736).I8(87);                                               // IS_PS2_KEYBOARD_KEY_JUST_PRESSED
    const auto skip = (c.Op(0x004D), c.Label());
    c.Op(0x0004).G(12).I8(2);
    c.Patch(skip, static_cast<std::int32_t>(c.Here()));
    c.Op(0x0001).I8(0);
    c.Op(0x004E);
    std::memcpy(&f.vm.scriptSpace[c.origin], c.bytes.data(), c.bytes.size());
    auto& s = *f.vm.StartNewScript(c.origin);
    s.usesMissionCleanup = true;
    f.vm.AddToMissionCleanup(0x1234, 9);
    f.vm.Process();
    Check(!s.halted, "the SHRANGE commands run without a fault");
    Check(w.playedAnim == "SHP_G_LIFT_IN" && w.playedBlock == "WEAPONS" && w.askedAnim == "SHP_G_LIFT_IN",
        "animation names are read with 24 bytes, not 8");
    Check(w.at.x == 1.0f && w.at.y == 2.0f && w.at.z == -100.0f && w.mission && f.G(8) == 0x4400,
        "CREATE_RANDOM_CHAR passes the point and stores the ped");
    bool pedOnList = false, makerOnList = false;
    for (const auto& e : f.vm.missionCleanup) {
        pedOnList |= e.type == 2 && e.handle == 0x4400;
        makerOnList |= e.type == 9 && e.handle == 0x1234;
    }
    Check(pedOnList, "a mission's random char goes on the cleanup list");
    Check(w.removedMaker == 0x1234 && !makerOnList, "REMOVE_DECISION_MAKER unloads and takes it off the list");
    // The counter is kept by the core's CUserDisplay::OnscnTimer (ScriptCommandsOddJobs.cpp).
    const sa::OnscreenCounter& counter = f.vm.world.oddJobs->timer.counters[0];
    Check(counter.varId == 400 && counter.type == 1 && std::string(counter.label.data()) == "ANR_37",
        "DISPLAY_ONSCREEN_COUNTER_WITH_STRING: the type as a word, line 0");
    Check(w.bigCleared == "ANR_6", "CLEAR_THIS_BIG_PRINT reads one label");
    Check(w.visibleObject == 7 && !w.visible, "SET_OBJECT_VISIBLE");
    Check(w.duckPad == 0 && !w.duckOn && w.cyclePad == 0 && w.cycleOn, "the duck and cycle weapon buttons");
    Check(f.G(12) == 1, "IS_PS2_KEYBOARD_KEY_JUST_PRESSED is false on the PC (the jump is taken)");

    // INTMAN's long text labels: $5008 (16 bytes) empty, then "AMMUN1".
    scmtest::Code d{{}, kCode + 0x200};
    auto cond = [&](auto write, std::uint16_t out) {
        d.Op(0x0004).G(out).I8(0);
        d.Op(0x00D6).I8(0);
        write();
        const auto skip = (d.Op(0x004D), d.Label());
        d.Op(0x0004).G(out).I8(1);
        d.Patch(skip, static_cast<std::int32_t>(d.Here()));
    };
    cond([&] { d.Op(0x0846).Raw(16, 5008); }, 20);
    d.Op(0x06D2).Raw(16, 5008).Long("AMMUN1");                     // $5008 = "AMMUN1" (16 bytes)
    cond([&] { d.Op(0x0846).Raw(16, 5008); }, 24);
    cond([&] { d.Op(0x08F9).Raw(16, 5008).Pascal("AMMUN1"); }, 28);
    cond([&] { d.Op(0x08F9).Raw(16, 5008).Long("AMMUN2"); }, 32);
    cond([&] { d.Op(0x08F9).Raw(16, 5008).Long("ammun1"); }, 36);
    d.Op(0x0001).I8(0);
    d.Op(0x004E);
    f.Run(d);
    Check(f.G(20) == 1 && f.G(24) == 0, "IS_VAR_TEXT_LABEL16_EMPTY");

    // IS_CURRENT_CHAR_WEAPON with 56 (any melee) and DOES_DECISION_MAKER_EXIST.
    std::uint32_t at = kCode + 0x400;
    auto condition = [&](auto write) {
        scmtest::Code e{{}, at};
        write(e);
        e.Op(0x0001).I8(0);
        at += 0x40;
        return f.Run(e).condResult;
    };
    w.current = 5;                                                    // a bat
    Check(condition([](scmtest::Code& e) { e.Op(0x02D8).I8(1).I8(56); }), "a bat is any melee weapon");
    Check(condition([](scmtest::Code& e) { e.Op(0x02D8).I8(1).I8(5); }), "a bat is the bat");
    w.current = 22;                                                   // a pistol
    Check(!condition([](scmtest::Code& e) { e.Op(0x02D8).I8(1).I8(56); }), "a pistol is not melee");
    w.current = 56;
    Check(condition([](scmtest::Code& e) { e.Op(0x02D8).I8(1).I8(56); }), "type 56 itself matches");
    Check(condition([](scmtest::Code& e) { e.Op(0x09F2).I16(0x1234); }) &&
              !condition([](scmtest::Code& e) { e.Op(0x09F2).I8(5); }),
        "DOES_DECISION_MAKER_EXIST asks the world");
    Check(!condition([](scmtest::Code& e) { e.Op(0x031D).I8(1).I8(57); }),
        "a ped without a hit (m_nLastWeaponDamage -1) is not damaged by any weapon");
    sa::ControllerState pad;
    pad.leftStickX = -128;
    pad.buttonCross = 255;
    pad.shockButtonR = 7;
    Check(sa::ScriptPadState(pad, 0) == -128 && sa::ScriptPadState(pad, 16) == 255 && sa::ScriptPadState(pad, 19) == 7 &&
              sa::ScriptPadState(pad, 15) == 0 && sa::ScriptPadState(pad, 20) == 0 && sa::ScriptPadState(pad, -1) == 0,
        "GetPadState: NewState words 0..19, others 0");
    Check(f.G(28) == 1 && f.G(32) == 0 && f.G(36) == 0, "IS_VAR_TEXT_LABEL16_EQUAL_TO_TEXT_LABEL, case-sensitive");
}

// Commands the story pilot reached (ScriptCommandsStorySweet.cpp).
struct StoryPilotWorld : sa::scm::ScriptPlayers, sa::scm::ScriptPeds, sa::scm::ScriptVehicles {
    std::int32_t car{-1};
    int ignorePlayer{-1}, ignoreOn{-1};
    int collided{-1};
    std::uint8_t collidedTypes[6]{};
    std::int32_t GetCarCharIsIn(std::int32_t) override { return car; }
    void TakeBestStunts(int player, std::int32_t stats[6]) override {
        for (int i = 0; i < 6; ++i) {
            stats[i] = player * 100 + i + 1;
        }
    }
    void SetEverybodyIgnorePlayer(int player, bool on) override { ignorePlayer = player; ignoreOn = on; }
    int GetCollidedEntityTypes(std::int32_t, std::uint8_t types[6]) override {
        std::memcpy(types, collidedTypes, sizeof(collidedTypes));
        return collided;
    }
};

void StoryPilotCommands() {
    Fixture f;
    StoryPilotWorld w;
    sa::scm::ScriptWorld world;
    world.players = &w;
    world.peds = &w;
    world.vehicles = &w;
    f.vm.SetWorld(world);
    w.car = 0x1234;
    scmtest::Code c{{}, kCode};
    c.Op(0x0004).G(8).I8(77);
    c.Op(0x04FC).I8(2).G(16).G(20).G(24).G(28).G(32).G(36);            // GET_WHEELIE_STATS
    c.Op(0x03BF).I8(0).I8(1);                                          // SET_EVERYONE_IGNORE_PLAYER
    c.Op(0x0001).I8(0);
    f.Run(c);
    Check(f.G(16) == 201 && f.G(20) == 202 && f.G(24) == 203 && f.G(28) == 204 && f.G(32) == 205 && f.G(36) == 206,
        "GET_WHEELIE_STATS stores the six words of that player in order");
    Check(w.ignorePlayer == 0 && w.ignoreOn == 1, "SET_EVERYONE_IGNORE_PLAYER passes the player and the switch");

    std::uint32_t at = kCode + 0x200;
    auto condition = [&](auto write) {
        scmtest::Code d{{}, at};
        write(d);
        d.Op(0x0001).I8(0);
        at += 0x40;
        return f.Run(d).condResult;
    };
    const auto air = [](scmtest::Code& d) { d.Op(0x01F3).I8(1); };
    Check(!condition(air), "IS_CAR_IN_AIR_PROPER: unknown collisions answer false");
    w.collided = 0;
    Check(condition(air), "IS_CAR_IN_AIR_PROPER: nothing touched is air");
    w.collided = 2;
    w.collidedTypes[0] = 3;  // a ped
    w.collidedTypes[1] = 4;  // an object
    Check(condition(air), "IS_CAR_IN_AIR_PROPER: peds and objects under the car still count as air");
    w.collidedTypes[1] = 0x0A;  // a vehicle with the status bits above the type
    Check(!condition(air), "IS_CAR_IN_AIR_PROPER: a vehicle (type & 7 == 2) is ground");
    w.collidedTypes[1] = 1;
    Check(!condition(air), "IS_CAR_IN_AIR_PROPER: a building is ground");
    w.collided = 1;  // the building is past the count
    Check(condition(air), "IS_CAR_IN_AIR_PROPER: only the first m_nNumEntitiesCollided count");
}

// The parachute scripts' commands (ScriptCommandsAirborne.cpp): the unit conversions of the
// exe's cases and the world calls.
struct AirborneWorld : sa::scm::ScriptAirborne, sa::scm::ScriptPeds {
    float heading{};
    sa::scm::Vec3 speed{}, setSpeed{}, rotation{}, attachOffset{}, attachRotation{}, position{1.0f, 2.0f, 40.0f};
    bool inAir{};
    float ground{12.5f};
    std::int32_t attachObject{-1}, attachPed{-1};
    float GetHeadingOfCharOrCar(std::int32_t) override { return heading; }
    sa::scm::Vec3 GetMoveSpeed(std::int32_t) override { return speed; }
    void SetMoveSpeed(std::int32_t, sa::scm::Vec3 v) override { setSpeed = v; }
    void SetOrientation(std::int32_t, sa::scm::Vec3 v) override { rotation = v; }
    bool IsInAir(std::int32_t) override { return inAir; }
    float FindGroundZFor3DCoord(sa::scm::Vec3) override { return ground; }
    sa::scm::Vec3 GetCoordinates(std::int32_t) override { return position; }
    void AttachObjectToChar(std::int32_t object, std::int32_t ped, sa::scm::Vec3 offset, sa::scm::Vec3 r) override {
        attachObject = object, attachPed = ped, attachOffset = offset, attachRotation = r;
    }
};

void AirborneCommands() {
    Fixture f;
    AirborneWorld w;
    sa::scm::ScriptWorld world;
    world.peds = &w;
    world.airborne = &w;
    f.vm.SetWorld(world);
    w.heading = -0.5f;
    w.speed = {0.1f, -0.2f, 0.3f};
    scmtest::Code c{{}, kCode};
    c.Op(0x0172).I8(1).G(8);                                   // GET_CHAR_HEADING
    c.Op(0x083D).I8(1).G(12).G(16).G(20);                      // GET_CHAR_VELOCITY
    c.Op(0x083C).I8(1).F(10.0f).F(-5.0f).F(50.0f);             // SET_CHAR_VELOCITY
    c.Op(0x083E).I8(1).F(90.0f).F(0.0f).F(180.0f);             // SET_CHAR_ROTATION
    c.Op(0x0819).I8(1).G(24);                                  // GET_CHAR_HEIGHT_ABOVE_GROUND
    c.Op(0x069B).I8(7).I8(1).F(0.0f).F(0.1f).F(1.5f).F(0.0f).F(0.0f).F(45.0f); // ATTACH_OBJECT_TO_CHAR
    c.Op(0x0001).I8(0);
    f.Run(c);
    const float rad = std::bit_cast<float>(0x3C8EFA35u);
    Check(f.G(8) == std::bit_cast<std::int32_t>(-0.5f * std::bit_cast<float>(0x42652EE0u) + 360.0f),
        "GET_CHAR_HEADING: radians times 57.29578, plus 360 below 0");
    Check(f.G(12) == std::bit_cast<std::int32_t>(0.1f * 50.0f) && f.G(16) == std::bit_cast<std::int32_t>(-0.2f * 50.0f) &&
              f.G(20) == std::bit_cast<std::int32_t>(0.3f * 50.0f),
        "GET_CHAR_VELOCITY: the move speed times 50");
    Check(w.setSpeed.x == 10.0f * 0.02f && w.setSpeed.y == -5.0f * 0.02f && w.setSpeed.z == 50.0f * 0.02f,
        "SET_CHAR_VELOCITY: metres a second times 0.02");
    Check(w.rotation.x == 90.0f * rad && w.rotation.y == 0.0f && w.rotation.z == 180.0f * rad,
        "SET_CHAR_ROTATION: degrees times pi / 180");
    Check(f.G(24) == std::bit_cast<std::int32_t>(40.0f - 12.5f), "GET_CHAR_HEIGHT_ABOVE_GROUND: z minus the ground z");
    Check(w.attachObject == 7 && w.attachPed == 1 && w.attachOffset.z == 1.5f && w.attachRotation.z == 45.0f * rad,
        "ATTACH_OBJECT_TO_CHAR: object, ped, offset and the rotation in radians");
    Check(sa::scm::ScriptHeadingDegrees(6.3f) == 6.3f * std::bit_cast<float>(0x42652EE0u) - 360.0f,
        "GET_CHAR_HEADING: above 360 minus 360");

    std::uint32_t at = kCode + 0x200;
    auto condition = [&](auto write) {
        scmtest::Code d{{}, at};
        write(d);
        d.Op(0x0001).I8(0);
        at += 0x40;
        return f.Run(d).condResult;
    };
    Check(!condition([](scmtest::Code& d) { d.Op(0x0818).I8(1); }), "IS_CHAR_IN_AIR: false from the world");
    w.inAir = true;
    Check(condition([](scmtest::Code& d) { d.Op(0x0818).I8(1); }), "IS_CHAR_IN_AIR: true from the world");
    Check(!condition([](scmtest::Code& d) { d.Op(0x0800); }), "IS_2PLAYER_GAME_GOING_ON: never in the port");
}

// Commands of the story missions after SWEET4 (ScriptCommandsStoryLs.cpp).
struct StoryLsWorld : sa::scm::ScriptGame, sa::scm::ScriptStory {
    int hours{}, minutes{};
    float heading{};
    sa::scm::Vec3 roadsMin{}, roadsMax{};
    std::int32_t groupSequenceGroup{-2}, groupSequence{-2};
    std::int16_t money{};
    std::int32_t moneyPed{};
    std::uint32_t sphereId{};
    sa::scm::Vec3 sphereAt{};
    bool skipFinishedByScript{};
    std::int32_t skipCar{};
    void GetTimeOfDay(int& h, int& m) override { h = hours; m = minutes; }
    float GetCharHeadingRadians(std::int32_t) override { return heading; }
    void SwitchRoadsBackToOriginal(sa::scm::Vec3 a, sa::scm::Vec3 b) override { roadsMin = a; roadsMax = b; }
    void SetGroupSequence(int group, std::int32_t sequence) override { groupSequenceGroup = group; groupSequence = sequence; }
    void SetCharMoney(std::int32_t ped, std::int16_t m) override { moneyPed = ped; money = m; }
    float FindGroundZForCoord(float, float) override { return 12.5f; }
    void DrawSphere(std::uint32_t id, sa::scm::Vec3 at, float) override { sphereId = id; sphereAt = at; }
    void SetUpSkip(sa::scm::Vec3, float, bool, std::int32_t car, bool finished) override { skipCar = car; skipFinishedByScript = finished; }
};

void StoryLsCommands() {
    Fixture f;
    StoryLsWorld w;
    sa::scm::ScriptWorld world;
    world.game = &w;
    world.story = &w;
    f.vm.SetWorld(world);
    w.hours = 21;
    w.minutes = 7;
    w.heading = -1.5707964f;
    scmtest::Code c{{}, kCode};
    c.Op(0x00BF).G(16).G(20);                                           // GET_TIME_OF_DAY
    c.Op(0x091D).F(5.0f).F(2.0f).F(3.0f).F(1.0f).F(-1.0f).F(3.0f);      // SWITCH_ROADS_BACK_TO_ORIGINAL
    c.Op(0x03FE).I8(7).I32(70000);                                      // SET_CHAR_MONEY
    c.Op(0x03A1).F(1.0f).F(2.0f).F(-100.0f).F(4.0f);                    // DRAW_SPHERE
    c.Op(0x075B).I16(0x1FF);                                            // SET_RADAR_ZOOM
    c.Op(0x0826).I8(0);                                                 // DISPLAY_HUD
    c.Op(0x0A35).F(1.0f).F(2.0f).F(3.0f).F(90.0f).I8(9);                // SET_UP_SKIP_FOR_VEHICLE_FINISHED_BY_SCRIPT
    c.Op(0x0001).I8(0);
    f.Run(c);
    Check(f.G(16) == 21 && f.G(20) == 7, "GET_TIME_OF_DAY stores hours then minutes");
    Check(w.roadsMin.x == 1.0f && w.roadsMax.x == 5.0f && w.roadsMin.y == -1.0f && w.roadsMax.y == 2.0f &&
              w.roadsMin.z == 3.0f && w.roadsMax.z == 3.0f,
        "SWITCH_ROADS_BACK_TO_ORIGINAL sorts each axis");
    Check(w.moneyPed == 7 && w.money == static_cast<std::int16_t>(70000), "SET_CHAR_MONEY keeps the low 16 bits");
    Check(w.sphereAt.z == 12.5f && w.sphereId != 0, "DRAW_SPHERE: z <= -100 is the ground");
    Check(w.radarZoom == 0xFF && !w.displayHud, "SET_RADAR_ZOOM keeps the low byte; DISPLAY_HUD 0 hides it");
    Check(w.skipCar == 9 && w.skipFinishedByScript, "0x0A35 sets up a skip finished by the script");

    sa::PedGroups& groups = f.vm.world.missions->groups;
    const int index = groups.AddGroup();
    const std::int32_t handle = groups.NewScriptHandle(index);
    scmtest::Code d{{}, kCode + 0x200};
    d.Op(0x0940).I32(handle).I8(0);                                     // SET_GROUP_FOLLOW_STATUS
    d.Op(0x087D).I32(handle).I8(-1);                                    // SET_GROUP_SEQUENCE
    d.Op(0x087D).I32(handle + 0x10000).I8(5);                           // a stale handle: nothing
    d.Op(0x0001).I8(0);
    f.Run(d);
    Check(!groups.groups[index].membersEnterLeadersVehicle, "SET_GROUP_FOLLOW_STATUS clears the follow flag");
    Check(w.groupSequenceGroup == index && w.groupSequence == -1, "SET_GROUP_SEQUENCE: the group index, -1 stays -1");
    Check(sa::scm::ScriptStory{}.displayHud, "the HUD is shown until a script hides it");

    scmtest::Code e{{}, kCode + 0x300};
    e.Op(0x087F).I32(42).I8(1);                                         // SET_CHAR_NEVER_LEAVES_GROUP
    e.Op(0x087F).I32(43).I8(1);
    e.Op(0x087F).I32(42).I8(1);                                         // set twice: still one flag
    e.Op(0x087F).I32(43).I8(0);                                         // cleared
    e.Op(0x0001).I8(0);
    f.Run(e);
    const sa::scm::ScriptMissionSystems& m = *f.vm.world.missions;
    Check(m.NeverLeavesGroup(42) && !m.NeverLeavesGroup(43) && m.neverLeavesGroup.size() == 1,
        "SET_CHAR_NEVER_LEAVES_GROUP sets and clears the ped's flag");
}

// CUpsideDownCarCheck: 0x0190/0x0191 fill and empty the six slots, CTheScripts::Process
// (UpdateTimers 0x4655E0, before the scripts) counts ms_fTimeStep in ms while the host says the
// car is on its roof, 0x018F IS_CAR_STUCK_ON_ROOF is true past 2000 ms, a car the host no
// longer has leaves its slot, and CMissionCleanup::Process empties the list.
struct UpsideDownCars : sa::scm::ScriptVehicles {
    std::map<std::int32_t, std::optional<bool>> cars;
    std::vector<std::int32_t> asked;
    std::optional<bool> IsCarUpsideDown(std::int32_t car) override {
        asked.push_back(car);
        const auto found = cars.find(car);
        return found == cars.end() ? std::nullopt : found->second;
    }
};

void UpsideDownCarCommands() {
    Fixture f;
    UpsideDownCars w;
    f.vm.world.vehicles = &w;
    w.cars = {{0x100, true}, {0x200, false}, {0x300, true}};
    scmtest::Code c{{}, kCode};
    c.Op(0x0190).I32(0x100);                                            // ADD_UPSIDEDOWN_CAR_CHECK
    c.Op(0x0190).I32(0x200);
    c.Op(0x0190).I32(0x300);
    c.Op(0x0190).I32(0x100);                                            // twice: two slots
    c.Op(0x004E);
    f.Run(c);
    Check(w.asked.empty(), "UpdateTimers runs before the scripts and skips empty slots");
    Check(f.vm.upsideDownCars[0].handle == 0x100 && f.vm.upsideDownCars[3].handle == 0x100 &&
              f.vm.upsideDownCars[4].handle == -1, "ADD_UPSIDEDOWN_CAR_CHECK takes the first free slot, no duplicate test");
    f.step = 1.0f; // 20 ms
    for (int i = 0; i < 99; ++i) {
        f.vm.Process();
    }
    Check(f.vm.upsideDownCars[0].elapsed == 1980 && f.vm.upsideDownCars[1].elapsed == 0,
        "the time on the roof counts, an upright car stays at zero");
    w.cars[0x300] = std::nullopt;                                       // the car is gone
    scmtest::Code d{{}, kCode + 0x100};
    d.Op(0x018F).I32(0x100);                                            // this step makes 2000 ms: not yet
    auto skip = (d.Op(0x004D), d.Label());
    d.Op(0x0004).G(8).I8(1);
    d.Patch(skip, static_cast<std::int32_t>(d.Here()));
    d.Op(0x004E);
    f.Run(d);
    Check(f.G(8) == 0, "IS_CAR_STUCK_ON_ROOF needs more than 2000 ms");
    Check(f.vm.upsideDownCars[2].handle == -1, "a car the host no longer has leaves its slot");
    scmtest::Code e{{}, kCode + 0x200};
    e.Op(0x018F).I32(0x100);                                            // 2020 ms
    skip = (e.Op(0x004D), e.Label());
    e.Op(0x0004).G(12).I8(1);
    e.Patch(skip, static_cast<std::int32_t>(e.Here()));
    e.Op(0x018F).I32(0x200);
    skip = (e.Op(0x004D), e.Label());
    e.Op(0x0004).G(16).I8(1);
    e.Patch(skip, static_cast<std::int32_t>(e.Here()));
    e.Op(0x0191).I32(0x100);                                            // REMOVE: both slots
    e.Op(0x018F).I32(0x100);
    skip = (e.Op(0x004D), e.Label());
    e.Op(0x0004).G(20).I8(1);
    e.Patch(skip, static_cast<std::int32_t>(e.Here()));
    e.Op(0x004E);
    f.Run(e);
    Check(f.G(12) == 1 && f.G(16) == 0, "IS_CAR_STUCK_ON_ROOF: the car on its roof, not the upright one");
    Check(f.G(20) == 0 && f.vm.upsideDownCars[0].handle == -1 && f.vm.upsideDownCars[3].handle == -1,
        "REMOVE_UPSIDEDOWN_CAR_CHECK empties every slot of the car");
    f.vm.ProcessMissionCleanup();
    Check(f.vm.upsideDownCars[1].handle == -1, "CMissionCleanup::Process empties the list");
}

// CStuckCarCheck: 0x03CC/0x072F add (AddCarToCheck), 0x06FC asks IsCarInStuckCarArray, 0x03CE
// IS_CAR_STUCK, CTheScripts::Process runs CStuckCarCheck::Process on the host world with
// CTimer::m_snTimeInMilliseconds, a warp car goes to the first free node, SET_CAR_COORDINATES
// clears the car's flag, 0x03CD removes it and CMissionCleanup::Process empties the list.
struct StuckCars : sa::scm::ScriptVehicles, sa::StuckCarServices {
    std::map<std::int32_t, sa::StuckCarVehicle> cars;
    std::vector<std::int32_t> warped;
    std::int32_t current{-1};
    bool world{true};
    sa::StuckCarServices* StuckCarWorld() override { return world ? this : nullptr; }
    void SetCoordinates(std::int32_t, sa::scm::Vec3) override {}
    sa::StuckCarVehicle* ResolveVehicle(std::int32_t handle) override {
        const auto found = cars.find(handle);
        current = handle;
        return found == cars.end() ? nullptr : &found->second;
    }
    bool IsUpsideDown(sa::StuckCarVehicle&) override { return false; }
    bool IsVehicleVisible(sa::StuckCarVehicle&) override { return false; }
    bool MirrorActive() const override { return false; }
    bool IsSphereVisible(const sa::Vector3&, float, bool) override { return false; }
    std::int16_t MissionEntitiesInCube(const sa::Vector3&, const sa::Vector3&) override { return 0; }
    sa::StuckCarPlacement BetweenNodes(std::uint32_t, std::uint32_t) override { return {}; }
    std::uint32_t NthClosestNode(const sa::Vector3&, std::uint8_t index) override { return index; }
    sa::StuckCarPlacement NodeCoordinates(std::uint32_t node) override {
        return {{100.0f + static_cast<float>(node), 0.0f, 0.0f}, 0.0f, node == 1};
    }
    float NodeHeading(std::uint32_t) override { return 90.0f; }
    void SetCoordinates(sa::StuckCarVehicle& vehicle, const sa::Vector3& position) override {
        vehicle.position = position;
        warped.push_back(current);
    }
    void SetHeading(sa::StuckCarVehicle&, float) override {}
};

void StuckCarCommands() {
    Fixture f;
    StuckCars w;
    f.vm.world.vehicles = &w;
    w.cars[0x100] = {{1.0f, 2.0f, 3.0f}, true};
    w.cars[0x200] = {{5.0f, 5.0f, 5.0f}, true};
    w.cars[0x300] = {{9.0f, 9.0f, 9.0f}, false};                       // no driver
    scmtest::Code c{{}, kCode};
    c.Op(0x03CC).I32(0x100).F(2.0f).I32(1000);                          // ADD_STUCK_CAR_CHECK
    c.Op(0x072F).I32(0x200).F(2.0f).I32(1000).I8(1).I8(0).I8(0).I8(3);  // ..._WITH_WARP
    c.Op(0x03CC).I32(0x300).F(2.0f).I32(1000);
    c.Op(0x03CC).I32(0x999).F(2.0f).I32(1000);                          // no such car: not added
    c.Op(0x06FC).I32(0x100);                                            // DOES_CAR_HAVE_STUCK_CAR_CHECK
    auto skip = (c.Op(0x004D), c.Label());
    c.Op(0x0004).G(8).I8(1);
    c.Patch(skip, static_cast<std::int32_t>(c.Here()));
    c.Op(0x06FC).I32(0x999);
    skip = (c.Op(0x004D), c.Label());
    c.Op(0x0004).G(12).I8(1);
    c.Patch(skip, static_cast<std::int32_t>(c.Here()));
    c.Op(0x004E);
    f.Run(c);
    Check(f.G(8) == 1 && f.G(12) == 0, "DOES_CAR_HAVE_STUCK_CAR_CHECK: the added car, not an unknown handle");
    Check(f.vm.stuckCars.At(1).warp && f.vm.stuckCars.At(1).warpIfStuck && f.vm.stuckCars.At(1).nodesToCheck == 3 &&
              !f.vm.stuckCars.At(0).warp && f.vm.stuckCars.At(3).handle == -1,
        "ADD_STUCK_CAR_CHECK_WITH_WARP keeps its flags and node count; a missing car is not added");
    f.time = 1000;                                                      // not past 0 + 1000 yet
    f.vm.Process();
    Check(!f.vm.stuckCars.HasCarBeenStuckForAWhile(0x100), "the check waits for its time");
    f.time = 1500;
    w.cars[0x300].position.x = 1000.0f;                                 // moves, but has no driver
    f.vm.Process();
    Check(f.vm.stuckCars.HasCarBeenStuckForAWhile(0x100), "a car with a driver that did not move is stuck");
    Check(w.warped.size() == 1 && w.warped[0] == 0x200 && w.cars[0x200].position.x == 101.0f,
        "a warp car out of view goes to the first node that has coordinates");
    Check(!f.vm.stuckCars.HasCarBeenStuckForAWhile(0x300) && f.vm.stuckCars.At(2).lastPosition.x == 1000.0f,
        "without a driver the position and time follow the car");
    scmtest::Code d{{}, kCode + 0x200};
    d.Op(0x03CE).I32(0x100);                                            // IS_CAR_STUCK
    skip = (d.Op(0x004D), d.Label());
    d.Op(0x0004).G(16).I8(1);
    d.Patch(skip, static_cast<std::int32_t>(d.Here()));
    d.Op(0x00AB).I32(0x100).F(0.0f).F(0.0f).F(0.0f);                    // SET_CAR_COORDINATES
    d.Op(0x03CE).I32(0x100);
    skip = (d.Op(0x004D), d.Label());
    d.Op(0x0004).G(20).I8(1);
    d.Patch(skip, static_cast<std::int32_t>(d.Here()));
    d.Op(0x03CD).I32(0x200);                                            // REMOVE_STUCK_CAR_CHECK
    d.Op(0x004E);
    f.Run(d);
    Check(f.G(16) == 1 && f.G(20) == 0, "IS_CAR_STUCK, then SET_CAR_COORDINATES clears the flag");
    Check(!f.vm.stuckCars.IsCarInStuckCarArray(0x200), "REMOVE_STUCK_CAR_CHECK empties the car's entry");
    w.cars.erase(0x300);
    f.vm.Process();
    Check(f.vm.stuckCars.At(2).handle == -1, "a car the host no longer has leaves its entry");
    f.vm.ProcessMissionCleanup();
    Check(!f.vm.stuckCars.IsCarInStuckCarArray(0x100), "CMissionCleanup::Process empties the list");
    w.world = false;
    scmtest::Code e{{}, kCode + 0x400};
    e.Op(0x03CC).I32(0x100).F(2.0f).I32(1000);                          // no host world: nothing
    e.Op(0x004E);
    f.Run(e);
    Check(!f.vm.stuckCars.IsCarInStuckCarArray(0x100), "without a host world nothing is added");
}

int main() {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    StoryLsCommands();
    Arithmetic();
    Conditions();
    GosubSwitchAndScripts();
    TimersAndWait();
    TimedMaths();
    ArraysAndLabels();
    Faults();
    MissionCleanupAndStreamedScripts();
    RandomRanges();
    StoryCommands();
    StoryPilotCommands();
    AirborneCommands();
    RangeCommands();
    UpsideDownCarCommands();
    StuckCarCommands();
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "script_vm_behavior: all checks passed\n";
    return 0;
}
