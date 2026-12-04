#pragma once

#include "SaCoreExport.h"
#include "ScriptBrains.h"
#include "ScriptDrawing.h"
#include "ScriptWorld.h"
#include "StuckCarCheck.h"
#include "VehicleCheckTransmission.h"

#include <array>
#include <bit>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// The mission script virtual machine: CTheScripts and CRunningScript, ported from the
// gta_sa.exe 1.0 US disassembly with gta-reversed as the map of names and addresses.
//
// Script memory is addressed with 32-bit script addresses instead of x86 pointers:
// [0, kScriptSpaceSize) is CTheScripts::ScriptSpace (main.scm's first 200 000 bytes and the
// 69 000-byte mission block), and each streamed script gets its own region at
// StreamedScriptAddress(index). Reads outside every region do not touch host memory: the
// script faults, is logged and stops (the executable would read or write unrelated memory).
namespace sa::scm {

constexpr std::uint32_t kMainScriptSize = 200000;
constexpr std::uint32_t kMissionScriptSize = 69000;
constexpr std::uint32_t kScriptSpaceSize = kMainScriptSize + kMissionScriptSize;
constexpr int kMaxScripts = 96;
constexpr int kMaxStackDepth = 8;
constexpr int kMaxLocalVars = 32;
constexpr int kNumTimers = 2;
constexpr int kTimerA = 32;
constexpr int kTimerB = 33;
constexpr int kMissionLocalVars = 1024;
constexpr int kMaxMissionScripts = 200;
constexpr int kMaxSwitchCases = 75;
constexpr int kMaxUsedObjects = 395;
constexpr std::uint32_t kStreamedScriptBase = 0x40000000u;
constexpr std::uint32_t kStreamedScriptStride = 0x00100000u;

constexpr std::uint32_t StreamedScriptAddress(int index) {
    return kStreamedScriptBase + static_cast<std::uint32_t>(index) * kStreamedScriptStride;
}

// eScriptParameterType.
enum ParamType : std::uint8_t {
    kEndOfArgs = 0,
    kInt32 = 1,
    kGlobalVar = 2,
    kLocalVar = 3,
    kInt8 = 4,
    kInt16 = 5,
    kFloat = 6,
    kGlobalArray = 7,
    kLocalArray = 8,
    kStaticShortString = 9,
    kGlobalShortStringVar = 10,
    kLocalShortStringVar = 11,
    kGlobalShortStringArray = 12,
    kLocalShortStringArray = 13,
    kPascalString = 14,
    kStaticLongString = 15,
    kGlobalLongStringVar = 16,
    kLocalLongStringVar = 17,
    kGlobalLongStringArray = 18,
    kLocalLongStringArray = 19,
};

// The value a command handler returns: 0 continue with the next command, 1 stop this script
// for the frame. The executable's default case returns 0xFF, which also stops the loop.
enum class OpcodeResult : std::uint8_t { Continue = 0, Wait = 1, Undefined = 0xFF };

// A resolved variable: the bytes of a global in script space or of a local slot, with the
// number of bytes available from there (string variables span several slots). A null
// reference is what the executable's readers return for a parameter of the wrong type.
struct VarRef {
    std::uint8_t* ptr{};
    std::size_t avail{};
    explicit operator bool() const { return ptr != nullptr; }
};

// CRunningScript (0xE0 bytes in the executable). Field order and meaning follow the
// executable; next/prev are indices into CTheScripts::ScriptsArray (-1 for null).
struct SA_CORE_API RunningScript {
    int next{-1};
    int prev{-1};
    std::array<char, 8> name{};
    std::uint32_t baseIp{};
    std::uint32_t ip{};
    std::array<std::uint32_t, kMaxStackDepth> ipStack{};
    std::uint16_t stackDepth{};
    std::array<std::int32_t, kMaxLocalVars + kNumTimers> locals{};
    bool isActive{};
    bool condResult{};
    bool usesMissionCleanup{};
    bool isExternal{};
    bool isTextBlockOverride{};
    std::int8_t externalType{-1};
    std::uint32_t wakeTime{};
    std::uint16_t andOrState{};
    bool notFlag{};
    bool isDeathArrestCheckEnabled{true};
    bool doneDeathArrest{};
    std::int32_t sceneSkipIp{};
    bool isMission{};
    // Port only: the script stopped on a fault or an unported command and never runs again.
    bool halted{};

    std::string Name() const;
};

// What the VM needs from the rest of the game. Every function has a neutral default so
// a headless test can run the VM alone.
class ScriptVm;
struct RunningScript;

struct ScriptHost {
    // CTimer::m_snTimeInMilliseconds (0xB7CB84) and ms_fTimeStep (0xB7CB5C).
    std::function<std::uint32_t()> timeInMilliseconds = [] { return 0u; };
    std::function<float()> timeStep = [] { return 1.0f; };
    // CTimer::ms_fTimeStepNonClipped, which the script timers advance by.
    std::function<float()> timeStepNonClipped = [] { return 1.0f; };
    // CTimer::ms_fOldTimeStep (0xB7CB54), which CTheScripts::IsVehicleStopped reads.
    std::function<float()> oldTimeStep = [] { return 1.0f; };
    // The CRT rand() the executable calls (CGeneral::GetRandomNumber, 0x821B1E).
    std::function<std::int32_t()> random;
    // CCutsceneMgr::IsCutsceneSkipButtonBeingPressed (0x4D5D10).
    std::function<bool()> cutsceneSkipPressed = [] { return false; };
    // CModelInfo::GetModelInfo(name, &index) for the used-object names of main.scm
    // (CTheScripts::UpdateObjectIndices, 0x486780); -1 when the model is unknown.
    std::function<std::int32_t(std::string_view)> modelIndexByName = [](std::string_view) { return -1; };
    // CPlayerInfo restart flags for CRunningScript::DoDeathArrestCheck (0x485A50).
    std::function<bool()> playerRestartingAfterDeathOrArrest = [] { return false; };
    // Survey aid: called for a command the port does not have before the script stops. A
    // handler that skips the parameters itself returns true and the script goes on.
    std::function<bool(ScriptVm&, RunningScript&, int command)> unported;
    // Optional per-command trace (script, command, address of the opcode).
    std::function<void(const RunningScript&, int command, std::uint32_t ip)> trace;
    // Diagnostics: faults, unported commands and other messages.
    std::function<void(std::string_view)> log = [](std::string_view) {};
};

class ScriptVm;

using CommandHandler = OpcodeResult (*)(ScriptVm& vm, RunningScript& script, int command);

// CTheScripts: script space, the script pool and lists, mission locals and switch state.
class SA_CORE_API ScriptVm {
public:
    explicit ScriptVm(ScriptHost host = {});
    ~ScriptVm();
    ScriptVm(const ScriptVm&) = delete;
    ScriptVm& operator=(const ScriptVm&) = delete;

    // The world the commands act on; members left null use the neutral defaults.
    void SetWorld(const ScriptWorld& world);
    ScriptWorld world;

    // CTheScripts::Init (0x468D50) with main.scm's bytes: the first kMainScriptSize bytes go to
    // script space; the header chunks set the used objects and mission offsets.
    bool Init(const std::vector<std::uint8_t>& mainScm);
    // Keep main.scm to load missions from it (LOAD_AND_LAUNCH_MISSION_INTERNAL).
    const std::vector<std::uint8_t>& MainScm() const { return mainScm_; }

    // Streamed scripts (script.img, Resource System content/scripts) by name, in the order
    // the main.scm chunk lists them.
    void SetStreamedScript(int index, std::vector<std::uint8_t> bytes);
    bool HasStreamedScript(int index) const;

    // CTheScripts::StartTestScript (0x464D40): the first script at the start of script space.
    RunningScript* StartTestScript() { return StartNewScript(0); }
    // CTheScripts::StartNewScript (0x464C20): takes the head of the idle list.
    RunningScript* StartNewScript(std::uint32_t ip);
    // The variant CTheScripts::Load uses (0x464C90, relocated to 0x156E210): that slot of the
    // script array when it is idle, otherwise null.
    RunningScript* StartNewScriptAt(std::uint32_t ip, std::uint16_t index);
    // CStreamedScripts::StartNewStreamedScript (0x470890, relocated to 0x156BFB0): a script at the
    // streamed script's first byte with that base, external, one more user, and CStreaming lets
    // the request go; null when the streamed script is not loaded (or no script is idle).
    RunningScript* StartNewStreamedScript(int index);
    // CTheScripts::Process (0x46A000), the part that runs scripts and their timers.
    void Process();
    // CRunningScript::Process (0x469F00).
    OpcodeResult ProcessScript(RunningScript& script);
    // CRunningScript::ProcessOneCommand (inlined at 0x469FB0).
    OpcodeResult ProcessOneCommand(RunningScript& script);

    // Command registry. Unported commands stop the script with a log line.
    static void Register(int command, CommandHandler handler);
    static CommandHandler HandlerOf(int command);
    static bool IsPorted(int command) { return HandlerOf(command) != nullptr; }
    // Commands the executable has no case for (the default case of its 27 handlers).
    static bool ExecutableDefault(int command);

    // Parameter readers (CRunningScript), all ported from the executable.
    void CollectParameters(RunningScript& s, int count);                     // 0x464080
    std::int32_t CollectNextParameterWithoutIncreasingPC(RunningScript& s);  // 0x464250
    void StoreParameters(RunningScript& s, int count);                       // 0x464370
    void ReadParametersForNewlyStartedScript(RunningScript& s, RunningScript& target); // 0x464500
    void ReadTextLabelFromScript(RunningScript& s, char* buffer, std::uint8_t length); // 0x463D50
    VarRef GetPointerToScriptVariable(RunningScript& s);                     // 0x464790
    std::uint16_t GetIndexOfGlobalVariable(RunningScript& s);                // 0x464700
    void UpdateCompareFlag(RunningScript& s, bool state);                    // 0x4859D0
    void UpdatePC(RunningScript& s, std::int32_t newIp);                     // 0x464DA0
    void DoDeathArrestCheck(RunningScript& s);                               // 0x485A50
    void ShutdownThisScript(RunningScript& s);                               // 0x465AA0

    // A model parameter: a negative value names UsedObjectArray[-value] (the exe's handlers
    // that take object models do this).
    std::int32_t ModelFromParam(RunningScript& s, std::int32_t value);
    // CTheScripts::UpdateObjectIndices (0x486780) through the host.
    void UpdateObjectIndices();

    // Variables. A null or short reference faults the running command.
    std::int32_t GetInt(const VarRef& ref);
    void SetInt(const VarRef& ref, std::int32_t value);
    float GetFloat(const VarRef& ref) { return std::bit_cast<float>(GetInt(ref)); }
    void SetFloat(const VarRef& ref, float value) { SetInt(ref, std::bit_cast<std::int32_t>(value)); }
    // A text label variable: 8 (short) or 16 (long) bytes from the variable onwards.
    char* VarBytes(const VarRef& ref, std::size_t size);
    VarRef GlobalRef(std::uint32_t offset);
    // CRunningScript::GetPointerToLocalVariable (0x463CA0): the script's own locals, or
    // LocalVariablesForCurrentMission for a mission script.
    VarRef LocalRef(RunningScript& s, std::int64_t index);
    std::int32_t GetGlobal(std::uint32_t offset) { return GetInt(GlobalRef(offset)); }
    void SetGlobal(std::uint32_t offset, std::int32_t value) { SetInt(GlobalRef(offset), value); }
    std::int32_t GetLocal(RunningScript& s, std::int64_t index) { return GetInt(LocalRef(s, index)); }
    void SetLocal(RunningScript& s, std::int64_t index, std::int32_t value) { SetInt(LocalRef(s, index), value); }

    // Script memory.
    std::uint8_t Read8(std::uint32_t address);
    std::uint16_t Read16(std::uint32_t address);
    std::uint32_t Read32(std::uint32_t address);
    std::uint8_t* Bytes(std::uint32_t address, std::size_t size);
    std::int8_t FetchInt8(RunningScript& s) { return static_cast<std::int8_t>(Read8(s.ip++)); }
    std::int16_t FetchInt16(RunningScript& s);
    std::int32_t FetchInt32(RunningScript& s);

    void Fault(RunningScript& s, std::string_view what);
    bool Faulted() const { return fault_; }
    void Log(std::string_view text) { host_.log(text); }
    ScriptHost& Host() { return host_; }

    // CTheScripts state.
    std::array<std::uint8_t, kScriptSpaceSize> scriptSpace{};
    std::array<std::int32_t, 32> scriptParams{};                       // ScriptParams 0xA43C78
    std::array<std::int32_t, kMissionLocalVars> missionLocals{};       // 0xA48960
    std::array<RunningScript, kMaxScripts> scripts{};                  // ScriptsArray
    int activeScripts{-1};                                             // pActiveScripts 0xA8B42C
    int idleScripts{-1};                                               // pIdleScripts 0xA8B428
    std::array<std::int32_t, kMaxMissionScripts> multiScriptArray{};   // 0xA444C8
    struct SwitchCase { std::int32_t value; std::int32_t label; };
    std::array<SwitchCase, kMaxSwitchCases> switchJumpTable{};         // 0xA43CF8
    std::uint16_t numberOfEntriesInSwitchTable{};                      // 0xA43F50
    std::uint16_t numberOfEntriesStillToReadForSwitch{};              // 0xA43F60
    std::int32_t valueToCheckInSwitchStatement{};                      // 0xA43F5C
    bool switchDefaultExists{};                                        // 0xA43F58
    std::int32_t switchDefaultAddress{};                               // 0xA43F54
    std::uint16_t commandsExecuted{};                                  // 0xA447F4
    std::uint16_t scriptsUpdated{};                                    // 0xA447F8
    std::int32_t onAMissionFlag{};                                     // 0xA476AC (offset)
    std::int8_t failCurrentMission{};                                  // 0xA444B0
    bool alreadyRunningAMissionScript{};                               // 0xA444B1
    bool scriptHasFadedOut{};                                          // bScriptHasFadedOut 0xA4448A
    std::uint8_t useTextCommands{};                                    // UseTextCommands 0xA44B67
    // STORE_CAR_CHAR_IS_IN: the stored car and whether the command took it from traffic.
    std::int32_t storeVehicleIndex{-1};                                // StoreVehicleIndex 0xA447EC
    bool storeVehicleWasRandom{true};                                  // StoreVehicleWasRandom 0xA447F0
    // CTheScripts::MissionCleanUp (0xA90850): 75 entries and the count at +0x258.
    static constexpr int kMissionCleanupSize = 75;
    std::array<MissionCleanupEntry, kMissionCleanupSize> missionCleanup{};
    std::uint8_t missionCleanupCount{};
    bool miniGameInProgress{};                                         // bMiniGameInProgress 0xA444A8
    bool displayNonMiniGameHelpMessages{true};                         // 0xA444A7
    bool addNextMessageToPreviousBriefs{true};                          // 0xA4448B
    std::uint32_t mainScriptSize{};
    std::uint32_t largestMissionScriptSize{};
    std::uint16_t numberOfMissionScripts{};
    std::uint16_t numberOfExclusiveMissionScripts{};
    std::uint32_t largestNumberOfMissionScriptLocalVariables{};
    struct UsedObject { std::array<char, 24> name{}; std::int32_t modelIndex{}; };
    std::vector<UsedObject> usedObjects;                               // UsedObjectArray
    struct StreamedScriptEntry { std::string name; std::uint32_t offset{}; std::uint32_t size{}; };
    std::vector<StreamedScriptEntry> streamedScriptEntries;
    std::uint32_t largestStreamedScriptSize{};
    std::vector<std::vector<std::uint8_t>> streamedScripts;
    std::vector<std::uint8_t> streamedScriptUsers;                     // CStreamedScriptInfo::m_NumberOfUsers
    ScriptBrains brains;                                               // ScriptsForBrains 0xA90CF0 and the waiting array
    // CTheScripts::UpsideDownCars (CUpsideDownCarCheck, six cars): ADD/REMOVE_UPSIDEDOWN_CAR_CHECK
    // (0x0190/0x0191) fill it, IS_CAR_STUCK_ON_ROOF (0x018F) reads it, Process counts the time
    // each car spends on its roof through world.vehicles->IsCarUpsideDown. Init (CTheScripts::Init
    // and CMissionCleanup::Process) empties it. Not in the save, as in the executable.
    UpsideDownCarTimers upsideDownCars{};
    // CTheScripts::StuckCars (CStuckCarCheck, 16 cars, StuckCarCheck.h): ADD_STUCK_CAR_CHECK
    // (0x03CC), ..._WITH_WARP (0x072F), REMOVE_STUCK_CAR_CHECK (0x03CD), IS_CAR_STUCK (0x03CE),
    // DOES_CAR_HAVE_STUCK_CAR_CHECK (0x06FC); SET_CAR_COORDINATES clears a car's flag
    // (CCarCtrl::SetCoordsOfScriptCar). Process runs in ScriptVm::Process on the world of
    // world.vehicles->StuckCarWorld(). Init and CMissionCleanup::Process empty it; not saved.
    StuckCarCheck stuckCars{};
    // IntroTextLines, IntroRectangles and ScriptSprites (ScriptDrawing.h). The commands turn
    // 640x448 units into pixels of `screen` (RsGlobal.maximumWidth/Height), which the host keeps
    // current.
    ScriptDrawing drawing;
    ui::Screen screen{};

    // CTheScripts::ReinitialiseSwitchStatementData (0x470370) and the jump table (0x470390,
    // 0x4703C0).
    void ReinitialiseSwitchStatementData();
    void AddToSwitchJumpTable(std::int32_t value, std::int32_t label);
    std::int32_t UseSwitchJumpTable();
    // LOAD_AND_LAUNCH_MISSION_INTERNAL's load (0x489921) for mission id in range: the mission
    // block from main.scm, mission locals wiped, the mission script started.
    void LoadAndLaunchMission(std::int32_t id);
    // CMissionCleanup::AddEntityToList (0x1565D40) and RemoveEntityFromList (0x156E810).
    void AddToMissionCleanup(std::int32_t handle, std::uint8_t type);
    void RemoveFromMissionCleanup(std::int32_t handle, std::uint8_t type);
    // CMissionCleanup::Process through the game, then CMissionCleanup::Init.
    void ProcessMissionCleanup();
    // CTheScripts::IsPlayerOnAMission (0x464D50).
    bool IsPlayerOnAMission();

    // CRunningScript::AddScriptToList / RemoveScriptFromList (0x464C00, 0x464BD0).
    void AddScriptToList(RunningScript& s, int& list);
    void RemoveScriptFromList(RunningScript& s, int& list);
    int IndexOf(const RunningScript& s) const { return static_cast<int>(&s - scripts.data()); }

    // Unported commands met so far (logged once each).
    const std::vector<int>& UnportedSeen() const { return unportedSeen_; }
    // The script whose command runs now (CTheScripts::pActiveScript's role), null between
    // commands. For hosts that tell a mission's questions from other scripts'.
    const RunningScript* CurrentScript() const { return currentScript_; }

private:
    void ResetLists();
    std::uint8_t* Resolve(std::uint32_t address, std::size_t size);
    // CRunningScript::ReadArrayInformation (0x463CF0, relocated to 0x156E350).
    void ReadArrayInformation(RunningScript& s, bool updateIp, std::uint16_t* base, std::int32_t* index);
    // CRunningScript::GetPointerToLocalArrayElement (0x463CC0).
    VarRef LocalArrayElement(RunningScript& s, std::uint16_t base, std::int32_t index, std::uint8_t size);
    // Reads one numeric parameter (the CollectParameters cases) into value; false for a type
    // byte the reader ignores.
    bool ReadNumber(RunningScript& s, std::int32_t& value);

    ScriptHost host_;
    struct Defaults;
    std::unique_ptr<Defaults> defaults_;
    std::vector<std::uint8_t> mainScm_;
    bool fault_{};
    int currentCommand_{};
    std::uint32_t currentCommandIp_{};
    const RunningScript* currentScript_{};
    std::vector<int> unportedSeen_;
};

// Registration of the command families, called once by ScriptVm's constructor.
void RegisterCoreCommands();
void RegisterMissionCommands();
void RegisterWorldCommands();
void RegisterPickupCommands();
void RegisterShopCommands();
void RegisterShopScriptCommands();

void RegisterMissionSystemCommands();

void RegisterInteriorCommands(); // ScriptCommandsInteriors.cpp

void RegisterOddJobCommands(); // ScriptCommandsOddJobs.cpp
void RegisterCharacterCommands();
void RegisterEntityCommands();
void RegisterTaskCommands();
void RegisterPresentationCommands();
void RegisterPedCommands();
void RegisterMapCommands();
void RegisterStoryCommands();
void RegisterStorySweetCommands(); // ScriptCommandsStorySweet.cpp (story pilot runs)
void RegisterAirborneCommands();   // ScriptCommandsAirborne.cpp (the parachute scripts)
void RegisterVehicleModCommands(); // ScriptCommandsVehicleMods.cpp (the mod garages)

void RegisterStoryLsCommands(); // ScriptCommandsStoryLs.cpp (story missions after SWEET4)
void RegisterRangeCommands(); // ScriptCommandsRange.cpp (bug 205: SHRANGE)

// ScriptCommandsDrawing.cpp: the script text and sprite commands (bug 306, the arcade games).
void RegisterScriptDrawingCommands();

}
