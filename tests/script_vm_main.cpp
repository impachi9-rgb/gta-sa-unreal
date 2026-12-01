#include "ScriptVm.h"
#include "ScmLayouts.h"
#include "script_story_pilot.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

// Runs the user's main.scm headless for a number of 20 ms frames and reports the scripts that
// run and the commands they reach that are not ported. With --require-none it fails when an
// unported command stops a script. With --survey <commands.tsv> (tools/scm_exe_commands.py)
// unported commands are skipped by their executable parameter layout and conditions answer
// false, so one run lists everything a stretch of the game reaches.
// Usage: script_vm_main <content dir> [frames] [options]
//   --require-none          fail when an unported command stops a script
//   --survey commands.tsv   skip unported commands by their layout (see above)
//   --live [--locate]       answer like a running game (see LivePlayers below)
//   --launch <id>@<frame>   launch a mission as the host -SaLaunchMission does (or SCM_LAUNCH=)
//   --expect-mission <name> fail unless a mission script of that name runs, not halted, at the end
//   --require-clean         fail when any script halted (a fault or an unported command)
//   --pilot                 the headless story pilot plays (tests/script_story_pilot.h)
//   --expect-passed <label> fail unless REGISTER_MISSION_PASSED <label> ran (with --pilot)
//   --forbid-big <key>      fail when PRINT_BIG <key> ran, M_FAIL for one (with --pilot)
//   --print-global <offset> print a global (byte offset, as scm_decode shows 2:<offset>) at the end
//   --print-local <index>   print a mission local (as scm_decode shows 3:<index>) at the end
// The last three make headless copies of game-launch scenarios (docs/notes/testing-flow.ru.md).
namespace {

std::map<int, std::vector<std::string>> LoadLayouts(const std::string& path) {
    std::map<int, std::vector<std::string>> layouts;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        const auto tab1 = line.find('\t');
        const auto tab2 = line.find('\t', tab1 + 1);
        const int opcode = std::stoi(line.substr(0, tab1), nullptr, 16);
        const std::string text = line.substr(tab2 + 1);
        if (text == "default") {
            continue;
        }
        const std::vector<std::string> events = scmtest::FirstAlternative(text);
        layouts[opcode] = events;
    }
    // Counts the static walk cannot resolve (see tools/scm_decode.py).
    layouts[0x0871] = {"C4", "C14"};
    layouts[0x0872] = {"C18"};
    layouts[0x08DB] = {"C2", "T", "T", "T", "T", "T", "T", "T", "T", "T", "T", "T", "T", "T"};
    layouts[0x05B6] = {"I128"};
    layouts[0x088A] = {"C1", "T", "T", "C8"};
    return layouts;
}

void SkipParam(sa::scm::ScriptVm& vm, sa::scm::RunningScript& s) {
    const std::uint8_t type = vm.Read8(s.ip++);
    static const int sizes[20] = {0, 4, 2, 2, 1, 2, 4, 6, 6, 8, 2, 2, 6, 6, -1, 16, 2, 2, 6, 6};
    if (type == 14) {
        s.ip += 1u + vm.Read8(s.ip);
    } else if (type < 20) {
        s.ip += static_cast<std::uint32_t>(sizes[type]);
    }
}

}

// --live answers like a running game: player 0 is playing, entities get handles and stay
// alive, streaming finishes at once, scripted tasks and car playbacks are done, cutscenes end
// after 6 s. The player stays where he is (locates fail) unless --locate is given, when every
// locate succeeds as if he went wherever a script sends him.
std::int32_t g_nextHandle = 0x1000;
bool g_locate = false;
struct LivePlayers : sa::scm::ScriptPlayers {
    void CreatePlayer(int, sa::scm::Vec3) override {}
    std::int32_t GetPlayerChar(int player) override { return 0x100 + player; }
    std::int32_t GetPlayerGroup(int player) override { return player; }
    bool IsPlayerPlaying(int player) override { return player == 0; }
    bool IsPlayerControlOn(int) override { return true; }
    bool CanPlayerStartMission(int) override { return true; }
};
struct LivePeds : sa::scm::ScriptPeds {
    bool IsDead(std::int32_t) override { return false; }
    void SetHeading(std::int32_t, float) override {}
    bool Locate(std::int32_t, sa::scm::Vec3, sa::scm::Vec3, bool, int, bool) override { return g_locate; }
    bool LocateChar(std::int32_t, std::int32_t, sa::scm::Vec3, bool, int, bool) override { return g_locate; }
    bool LocateCar(std::int32_t, std::int32_t, sa::scm::Vec3, bool, int, bool) override { return g_locate; }
    bool LocateObject(std::int32_t, std::int32_t, sa::scm::Vec3, bool, int, bool) override { return g_locate; }
    bool IsInArea2D(std::int32_t, float, float, float, float, bool) override { return g_locate; }
    bool IsInArea3D(std::int32_t, sa::scm::Vec3, sa::scm::Vec3, bool) override { return g_locate; }
    bool IsInCar(std::int32_t, std::int32_t) override { return true; }
    bool IsSittingInCar(std::int32_t, std::int32_t) override { return true; }
    std::int32_t Create(int, int, sa::scm::Vec3, bool) override { return g_nextHandle++; }
    std::int32_t CreateInsideCar(std::int32_t, int, int, bool) override { return g_nextHandle++; }
    std::int32_t CreateAsPassenger(std::int32_t, int, int, int, bool) override { return g_nextHandle++; }
    std::int32_t CreateRandomAsDriver(std::int32_t, bool) override { return g_nextHandle++; }
    float GetHealth(std::int32_t) override { return 100.0f; }
    std::int32_t GetCarCharIsIn(std::int32_t) override { return 0x2000; }
};
struct LiveVehicles : sa::scm::ScriptVehicles {
    bool IsDead(std::int32_t) override { return false; }
    bool Exists(std::int32_t) override { return true; }
    std::int32_t Create(int, sa::scm::Vec3, bool) override { return g_nextHandle++; }
    bool Locate(std::int32_t, sa::scm::Vec3, sa::scm::Vec3, bool, bool) override { return g_locate; }
    bool IsOnAllWheels(std::int32_t) override { return true; }
    int GetCreatedBy(std::int32_t) override { return 2; }
};
struct LiveObjects : sa::scm::ScriptObjects {
    std::int32_t Create(int, sa::scm::Vec3, bool) override { return g_nextHandle++; }
    bool Exists(std::int32_t) override { return true; }
    bool Locate(std::int32_t, sa::scm::Vec3, sa::scm::Vec3, bool, bool) override { return g_locate; }
};
struct LiveGame : sa::scm::ScriptGame {
    bool HasModelLoaded(int) override { return true; }
    bool HasSpecialCharacterLoaded(int) override { return true; }
    bool HasAnimationLoaded(std::string_view) override { return true; }
    bool HasCarRecordingBeenLoaded(int) override { return true; }
    std::int32_t AddBlipForCar(std::int32_t, std::int32_t) override { return g_nextHandle++; }
    std::int32_t AddBlipForChar(std::int32_t, std::int32_t) override { return g_nextHandle++; }
    std::int32_t AddBlipForCoord(sa::scm::Vec3, std::int32_t) override { return g_nextHandle++; }
    bool DoesBlipExist(std::int32_t) override { return true; }
    bool HasStreamedScriptLoaded(int) override { return true; }
    float GetGroundZFor3DCoord(sa::scm::Vec3) override { return 20.0f; }
};
struct LiveTasks : sa::scm::ScriptTasks {
    std::int32_t OpenSequence(std::int32_t, bool) override { return g_nextHandle++; }
    int GetScriptTaskStatus(std::int32_t, int) override { return 7; }
};
struct LiveAudio : sa::scm::ScriptAudio {
    bool HasMissionAudioLoaded(int) override { return true; }
    bool HasMissionAudioFinished(int) override { return true; }
    int GetBeatTrackStatus() override { return 2; }
};
// A cutscene loads at once and finishes 300 frames (6 s) after it starts.
struct LiveCutscenes : sa::scm::ScriptCutscenes {
    int* frame{};
    int started{-1};
    void Load(std::string_view) override { started = -1; }
    bool HasLoaded() override { return true; }
    void Start() override { started = *frame; }
    bool HasFinished() override { return started >= 0 && *frame - started >= 300; }
    void Clear() override { started = -1; }
};

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: script_vm_main <content dir> [frames] [--require-none | --survey commands.tsv]\n";
        return 2;
    }
    const std::string content = argv[1];
    const int frames = argc > 2 ? std::atoi(argv[2]) : 600;
    bool requireNone = false;
    bool survey = false;
    bool live = false;
    bool requireClean = false;
    std::string surveyPath;
    std::string launchSpec = std::getenv("SCM_LAUNCH") ? std::getenv("SCM_LAUNCH") : "";
    std::string expectMission;
    storypilot::World pilotWorld;
    bool pilot = false;
    std::vector<std::string> expectPassed;
    std::vector<std::string> forbidBig;
    std::vector<std::uint32_t> printGlobals;
    std::vector<int> printLocals;
    for (int i = 3; i < argc; ++i) {
        const std::string arg = argv[i];
        const bool hasValue = i + 1 < argc;
        if (arg == "--require-none") {
            requireNone = true;
        } else if (arg == "--survey" && hasValue) {
            survey = true;
            surveyPath = argv[++i];
        } else if (arg == "--live") {
            live = true;
        } else if (arg == "--locate") {
            g_locate = true;
        } else if (arg == "--launch" && hasValue) {
            launchSpec = argv[++i];
        } else if (arg == "--expect-mission" && hasValue) {
            expectMission = argv[++i];
        } else if (arg == "--pilot") {
            pilot = true;
        } else if (arg == "--expect-passed" && hasValue) {
            expectPassed.emplace_back(argv[++i]);
        } else if (arg == "--print-global" && hasValue) {
            printGlobals.push_back(static_cast<std::uint32_t>(std::atoi(argv[++i])));
        } else if (arg == "--print-local" && hasValue) {
            printLocals.push_back(std::atoi(argv[++i]));
        } else if (arg == "--forbid-big" && hasValue) {
            forbidBig.emplace_back(argv[++i]);
        } else if (arg == "--require-clean") {
            requireClean = true;
        } else {
            std::cerr << "unknown option " << arg << '\n';
            return 2;
        }
    }
    LivePlayers livePlayers;
    LivePeds livePeds;
    LiveVehicles liveVehicles;
    LiveObjects liveObjects;
    LiveGame liveGame;
    LiveTasks liveTasks;
    LiveAudio liveAudio;
    int frame = 0;
    LiveCutscenes liveCutscenes;
    liveCutscenes.frame = &frame;
    const auto layouts = survey ? LoadLayouts(surveyPath) : std::map<int, std::vector<std::string>>{};
    std::map<int, int> skipped;
    std::ifstream file(content + "/data/script/main.scm", std::ios::binary);
    if (!file) {
        std::cerr << "no main.scm under " << content << "/data/script\n";
        return 2;
    }
    const std::vector<std::uint8_t> mainScm{std::istreambuf_iterator<char>(file), {}};

    std::uint32_t time = 0;
    std::vector<std::string> log;
    sa::scm::ScriptHost host;
    host.timeInMilliseconds = [&] { return time; };
    host.log = [&](std::string_view text) { log.emplace_back(text); };
    // SCM_TRACE=<script name> prints every command that script runs. A script that runs a
    // million commands in one frame never waits (the executable would hang there): it faults,
    // stops and is named in the log.
    const char* traced = std::getenv("SCM_TRACE");
    long commandsThisFrame = 0;
    sa::scm::ScriptVm* runningVm = nullptr;
    host.trace = [traced, &commandsThisFrame, &runningVm, &pilotWorld, &pilot](const sa::scm::RunningScript& s, int command, std::uint32_t ip) {
        if (pilot) {
            pilotWorld.state.OnCommand(command);
        }
        if (traced && s.Name() == traced) {
            std::printf("trace %s %08X %s%04X\n", traced, ip, s.notFlag ? "!" : " ", command);
        }
        if (++commandsThisFrame > 1000000) {
            commandsThisFrame = 0;
            runningVm->Fault(const_cast<sa::scm::RunningScript&>(s), "never waits");
        }
    };
    if (survey) {
        host.unported = [&](sa::scm::ScriptVm& vm, sa::scm::RunningScript& s, int command) {
            const auto it = layouts.find(command);
            if (it == layouts.end()) {
                return false;
            }
            ++skipped[command];
            for (const std::string& e : it->second) {
                const int n = e.size() > 1 ? std::atoi(e.c_str() + 1) : 1;
                if (e[0] == 'C' || e[0] == 'S') {
                    for (int i = 0; i < n; ++i) {
                        SkipParam(vm, s);
                    }
                } else if (e[0] == 'T' || e[0] == 'V' || e[0] == 'G') {
                    SkipParam(vm, s);
                } else if (e[0] == 'A') {
                    while (vm.Read8(s.ip) != 0) {
                        SkipParam(vm, s);
                    }
                    ++s.ip;
                } else if (e[0] == 'I') {
                    s.ip += static_cast<std::uint32_t>(n);
                }
            }
            vm.UpdateCompareFlag(s, false);
            return true;
        };
    }
    pilotWorld.state.time = &time;
    sa::scm::ScriptVm vm(host);
    runningVm = &vm;
    pilotWorld.state.vm = &vm;
    if (pilot) {
        pilotWorld.state.LoadEntryExits(content);
        vm.SetWorld(pilotWorld.world);
    } else if (live) {
        sa::scm::ScriptWorld world;
        world.players = &livePlayers;
        world.peds = &livePeds;
        world.vehicles = &liveVehicles;
        world.objects = &liveObjects;
        world.game = &liveGame;
        world.tasks = &liveTasks;
        world.audio = &liveAudio;
        world.cutscenes = &liveCutscenes;
        vm.SetWorld(world);
    }
    if (!vm.Init(mainScm)) {
        std::cerr << "main.scm could not be read\n";
        return 1;
    }
    // Streamed scripts by the names main.scm lists, from <content>/scripts as the game host reads them.
    int streamed = 0;
    for (int i = 0; i < static_cast<int>(vm.streamedScriptEntries.size()); ++i) {
        std::string name = vm.streamedScriptEntries[i].name;
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
        std::ifstream scm(content + "/scripts/" + name + ".scm", std::ios::binary);
        if (scm) {
            vm.SetStreamedScript(i, std::vector<std::uint8_t>{std::istreambuf_iterator<char>(scm), {}});
            ++streamed;
        }
    }
    std::cout << streamed << " of " << vm.streamedScriptEntries.size() << " streamed scripts loaded\n";
    vm.StartTestScript();
    // The frame each script name first runs at, in order (missions show when they start).
    std::vector<std::pair<std::string, int>> started;
    // SCM_LAUNCH=<mission id>@<frame>: a test launch as the game host's -SaLaunchMission does it
    // (the trigger threads' $1636 = 1, then LOAD_AND_LAUNCH_MISSION_INTERNAL) when no mission runs.
    int launchId = -1;
    int launchFrame = 0;
    if (!launchSpec.empty()) {
        launchId = std::atoi(launchSpec.c_str());
        if (const char* at = std::strchr(launchSpec.c_str(), '@')) {
            launchFrame = std::atoi(at + 1);
        }
    }
    for (frame = 0; frame < frames; ++frame) {
        time += 20;
        commandsThisFrame = 0;
        if (frame == launchFrame && launchId >= 0) {
            if (vm.alreadyRunningAMissionScript) {
                std::cout << "SCM_LAUNCH: a mission is already running at frame " << frame << '\n';
            } else {
                vm.SetGlobal(1636, 1);
                vm.LoadAndLaunchMission(launchId);
            }
        }
        vm.Process();
        if (pilot) {
            pilotWorld.state.Step();
        }
        for (int i = vm.activeScripts; i >= 0; i = vm.scripts[i].next) {
            const std::string name = vm.scripts[i].Name();
            if (std::none_of(started.begin(), started.end(), [&](const auto& e) { return e.first == name; })) {
                started.emplace_back(name, frame);
            }
        }
    }
    for (const auto& line : log) {
        if (!survey || line.find("unported command") == std::string::npos) {
            std::cout << line << '\n';
        }
    }
    for (const std::uint32_t offset : printGlobals) {
        std::cout << "global " << offset << " = " << vm.GetGlobal(offset) << '\n';
    }
    for (const int index : printLocals) {
        std::cout << "mission local " << index << " = " << vm.missionLocals[static_cast<std::size_t>(index)] << '\n';
    }
    if (pilot) {
        for (const auto& line : pilotWorld.state.actions) {
            std::cout << line << '\n';
        }
        std::cout << "big prints:";
        for (const auto& key : pilotWorld.state.bigPrints) {
            std::cout << ' ' << key;
        }
        std::cout << "\nmissions passed:";
        for (const auto& label : pilotWorld.state.passed) {
            std::cout << ' ' << label;
        }
        std::cout << '\n';
    }
    if (survey) {
        std::cout << "skipped (command:times):";
        for (const auto& [c, n] : skipped) {
            char text[24];
            std::snprintf(text, sizeof(text), " %04X:%d", c, n);
            std::cout << text;
        }
        std::cout << '\n';
    }
    std::cout << "scripts started (name@frame):";
    for (const auto& [name, at] : started) {
        std::cout << ' ' << name << '@' << at;
    }
    std::cout << '\n';
    std::map<std::string, int> running;
    int active = 0;
    for (int i = vm.activeScripts; i >= 0; i = vm.scripts[i].next) {
        ++active;
        ++running[vm.scripts[i].Name() + (vm.scripts[i].halted ? " (halted)" : "")];
    }
    std::cout << active << " active scripts after " << frames << " frames:";
    for (const auto& [name, count] : running) {
        std::cout << ' ' << name << (count > 1 ? "x" + std::to_string(count) : "");
    }
    // Where each mission script stands (addresses as scm_decode.py --mission shows them).
    for (int i = vm.activeScripts; i >= 0; i = vm.scripts[i].next) {
        if (vm.scripts[i].isMission) {
            char text[80];
            std::snprintf(text, sizeof(text), "\nmission %s at %08X%s", vm.scripts[i].Name().c_str(),
                static_cast<unsigned>(vm.scripts[i].ip), vm.scripts[i].halted ? " (halted)" : "");
            std::cout << text;
        }
    }
    std::cout << '\n' << vm.UnportedSeen().size() << " unported commands reached:";
    for (int c : vm.UnportedSeen()) {
        char text[8];
        std::snprintf(text, sizeof(text), " %04X", c);
        std::cout << text;
    }
    std::cout << '\n';
    int result = requireNone && !vm.UnportedSeen().empty() ? 1 : 0;
    if (!expectMission.empty()) {
        bool found = false;
        for (int i = vm.activeScripts; i >= 0; i = vm.scripts[i].next) {
            found = found || (vm.scripts[i].isMission && !vm.scripts[i].halted && vm.scripts[i].Name() == expectMission);
        }
        if (!found) {
            std::cout << "FAIL: no running mission " << expectMission << " after " << frames << " frames\n";
            result = 1;
        }
    }
    for (const auto& label : expectPassed) {
        const auto& passed = pilotWorld.state.passed;
        if (std::find(passed.begin(), passed.end(), label) == passed.end()) {
            std::cout << "FAIL: mission " << label << " not passed after " << frames << " frames\n";
            result = 1;
        }
    }
    for (const auto& key : forbidBig) {
        const auto& prints = pilotWorld.state.bigPrints;
        if (std::find(prints.begin(), prints.end(), key) != prints.end()) {
            std::cout << "FAIL: PRINT_BIG " << key << " ran\n";
            result = 1;
        }
    }
    if (requireClean) {
        int halted = 0;
        for (int i = vm.activeScripts; i >= 0; i = vm.scripts[i].next) {
            halted += vm.scripts[i].halted ? 1 : 0;
        }
        if (halted > 0 || !vm.UnportedSeen().empty()) {
            std::cout << "FAIL: " << halted << " halted scripts, " << vm.UnportedSeen().size()
                      << " unported commands\n";
            result = 1;
        }
    }
    return result;
}
