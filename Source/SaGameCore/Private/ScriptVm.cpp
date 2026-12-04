#include "ScriptVm.h"

#include "ExeTablesInternal.h"

#include <algorithm>
#include <bit>
#include <bitset>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <utility>

namespace sa::scm {
namespace {

constexpr int kCommandCount = 27 * 100;

std::array<CommandHandler, kCommandCount>& Handlers() {
    static std::array<CommandHandler, kCommandCount> table{}; // per-process: the handlers, filled once
    return table;
}

// Commands without a case in the executable's 27 handlers (the default case returns 0xFF). Read
// from the handlers' jump tables in the player's executable (ExeTables.h); none until then.
std::bitset<kCommandCount> gExecutableDefaults; // per-process: read once from the player's executable

// The switch of one handler, a hundred commands: `cmp reg, limit; ja default;
// [movzx reg, byte ptr [reg + cases];] jmp dword ptr [reg * 4 + targets]`, where reg is the
// command less the first case (`add eax, -first`, `lea reg, [command - first]`, or the command
// itself in the first handler). tools/scm_exe_commands.py walks the same switches.
bool ReadHandlerDefaults(ExeReader& reader, std::uint32_t handler, int index,
    std::bitset<kCommandCount>& defaults) {
    std::array<std::uint8_t, 192> code{};
    for (std::size_t i = 0; i < code.size(); ++i) {
        code[i] = reader.U8(handler + static_cast<std::uint32_t>(i));
    }
    const auto word = [&](std::size_t at) {
        return static_cast<std::uint32_t>(code[at]) | static_cast<std::uint32_t>(code[at + 1]) << 8 |
            static_cast<std::uint32_t>(code[at + 2]) << 16 | static_cast<std::uint32_t>(code[at + 3]) << 24;
    };
    std::size_t jump = 16;
    while (jump + 7 <= code.size() &&
        !(code[jump] == 0xFF && code[jump + 1] == 0x24 && (code[jump + 2] == 0x85 || code[jump + 2] == 0x8D))) {
        ++jump;
    }
    if (jump + 7 > code.size()) {
        return false;
    }
    const std::uint32_t targets = word(jump + 3);
    std::size_t after = jump; // the end of the ja
    std::uint32_t cases = 0;
    if (code[jump - 7] == 0x0F && code[jump - 6] == 0xB6 && (code[jump - 5] == 0x80 || code[jump - 5] == 0x89)) {
        cases = word(jump - 4);
        after = jump - 7;
    }
    if (after < 9 || code[after - 6] != 0x0F || code[after - 5] != 0x87) {
        return false;
    }
    const std::uint32_t fallback = handler + static_cast<std::uint32_t>(after) + word(after - 4);
    std::size_t compare = after - 9;
    while (compare > 0 && !(code[compare] == 0x83 && (code[compare + 1] == 0xF8 || code[compare + 1] == 0xF9))) {
        --compare;
    }
    if (compare == 0) {
        return false;
    }
    const int limit = code[compare + 2];
    const bool inEcx = code[compare + 1] == 0xF9;
    // The nearest instruction before the compare that takes a first case of this hundred away.
    int first = index == 0 ? 0 : -1;
    for (std::size_t at = compare; at-- > 0 && compare - at <= 24;) {
        std::int64_t value = -1;
        if (!inEcx && code[at] == 0x05 && at + 5 <= compare) {
            value = -static_cast<std::int64_t>(static_cast<std::int32_t>(word(at + 1)));
        } else if (!inEcx && code[at] == 0x83 && code[at + 1] == 0xC0 && at + 3 <= compare) {
            value = -static_cast<std::int64_t>(static_cast<std::int8_t>(code[at + 2]));
        } else if (code[at] == 0x8D && (code[at + 1] & 0xF8) == (inEcx ? 0x88 : 0x80) && at + 6 <= compare) {
            value = -static_cast<std::int64_t>(static_cast<std::int32_t>(word(at + 2)));
        }
        if (value >= index * 100 && value < index * 100 + 100) {
            first = static_cast<int>(value);
            break;
        }
    }
    if (first < 0) {
        return false;
    }
    for (int command = index * 100; command < index * 100 + 100; ++command) {
        const int row = command - first;
        bool isDefault = row < 0 || row > limit;
        if (!isDefault) {
            const std::uint32_t slot = cases ? reader.U8(cases + static_cast<std::uint32_t>(row))
                                             : static_cast<std::uint32_t>(row);
            isDefault = reader.U32(targets + 4 * slot) == fallback;
        }
        defaults[static_cast<std::size_t>(command)] = isDefault;
    }
    return reader.Ok();
}

std::uint32_t Load32(const std::uint8_t* p) {
    std::uint32_t value;
    std::memcpy(&value, p, 4);
    return value;
}

void Store32(std::uint8_t* p, std::uint32_t value) {
    std::memcpy(p, &value, 4);
}

// The CRT strncpy the executable calls (0x821F40): stops at a NUL and pads with zeros.
void StrNCopy(char* dst, const char* src, std::size_t count) {
    std::size_t i = 0;
    for (; i < count && src[i] != '\0'; ++i) {
        dst[i] = src[i];
    }
    for (; i < count; ++i) {
        dst[i] = '\0';
    }
}

}

std::string RunningScript::Name() const {
    return std::string(name.data(), strnlen(name.data(), name.size()));
}

struct ScriptVm::Defaults {
    ScriptGame game;
    ScriptPlayers players;
    ScriptPeds peds;
    ScriptVehicles vehicles;
    ScriptCamera camera;
    ScriptText text;
    ScriptCutscenes cutscenes;
    ScriptAudio audio;
    ScriptObjects objects;
    ScriptTasks tasks;
    ScriptEffects effects;
    ScriptShops shops;
    ScriptBrainEntities brains;
    ScriptShopScripts shopScripts;

    ScriptMissionSystems missions;

    ScriptOddJobs oddJobs;
    ScriptAirborne airborne;

    ScriptStory story;
    ScriptVehicleMods vehicleMods;
};

ScriptVm::~ScriptVm() = default;

void ScriptVm::SetWorld(const ScriptWorld& w) {
    world = w;
    auto& d = *defaults_;
    world.game = world.game ? world.game : &d.game;
    world.players = world.players ? world.players : &d.players;
    world.peds = world.peds ? world.peds : &d.peds;
    world.vehicles = world.vehicles ? world.vehicles : &d.vehicles;
    world.objects = world.objects ? world.objects : &d.objects;
    world.camera = world.camera ? world.camera : &d.camera;
    world.text = world.text ? world.text : &d.text;
    world.cutscenes = world.cutscenes ? world.cutscenes : &d.cutscenes;
    world.audio = world.audio ? world.audio : &d.audio;
    world.tasks = world.tasks ? world.tasks : &d.tasks;
    world.effects = world.effects ? world.effects : &d.effects;
    world.shops = world.shops ? world.shops : &d.shops;
    world.brains = world.brains ? world.brains : &d.brains;
    world.shopScripts = world.shopScripts ? world.shopScripts : &d.shopScripts;

    world.missions = world.missions ? world.missions : &d.missions;

    world.oddJobs = world.oddJobs ? world.oddJobs : &d.oddJobs;
    world.airborne = world.airborne ? world.airborne : &d.airborne;

    world.story = world.story ? world.story : &d.story;
    world.vehicleMods = world.vehicleMods ? world.vehicleMods : &d.vehicleMods;
}

ScriptVm::ScriptVm(ScriptHost host) : host_(std::move(host)), defaults_(std::make_unique<Defaults>()) {
    HandlerOf(0); // registers the command families once
    for (ScriptWorldBase* base : std::initializer_list<ScriptWorldBase*>{&defaults_->game, &defaults_->players,
             &defaults_->peds, &defaults_->vehicles, &defaults_->camera, &defaults_->text, &defaults_->cutscenes,
             &defaults_->audio, &defaults_->objects, &defaults_->tasks, &defaults_->effects, &defaults_->shops,
             &defaults_->oddJobs, &defaults_->airborne, &defaults_->story, &defaults_->vehicleMods}) {
        base->sink = [this](std::string_view text) { host_.log(text); };
    }
    SetWorld({});
    if (!host_.random) {
        // MSVC rand() with its default seed of 1, as the CRT state starts.
        host_.random = [seed = std::uint32_t{1}]() mutable {
            seed = seed * 214013u + 2531011u;
            return static_cast<std::int32_t>((seed >> 16) & 0x7FFF);
        };
    }
    ResetLists();
}

void ScriptVm::Register(int command, CommandHandler handler) {
    if (command >= 0 && command < kCommandCount) {
        Handlers()[command] = handler;
    }
}

CommandHandler ScriptVm::HandlerOf(int command) {
    static const bool registered = [] {
        RegisterCoreCommands();
        RegisterMissionCommands();
        RegisterWorldCommands();
        RegisterPickupCommands();
        RegisterCharacterCommands();
        RegisterEntityCommands();
        RegisterTaskCommands();
        RegisterPresentationCommands();
        RegisterPedCommands();
        RegisterMapCommands();
        RegisterStoryCommands();
        RegisterStorySweetCommands();
        RegisterStoryLsCommands();
        RegisterShopCommands(); // it takes over 0x0793 STORE_CLOTHES_STATE
        RegisterShopScriptCommands();
        RegisterRangeCommands();

        RegisterMissionSystemCommands(); // last: it takes over the group commands

        RegisterInteriorCommands();
        RegisterShopCommands(); // last: it takes over 0x0793 STORE_CLOTHES_STATE

        RegisterOddJobCommands(); // after the shop scripts: it takes over the onscreen counters
        RegisterAirborneCommands();
        RegisterVehicleModCommands();

        // Last: takes over the text style commands of ScriptCommandsCharacters.cpp.
        RegisterScriptDrawingCommands();
        return true;
    }();
    (void)registered;
    return command >= 0 && command < kCommandCount ? Handlers()[command] : nullptr;
}

bool ScriptVm::ExecutableDefault(int command) {
    return command >= 0 && command < kCommandCount && gExecutableDefaults[static_cast<std::size_t>(command)];
}

// CRunningScript::Init (0x4648E0) for every script, then the idle list built backwards like
// CTheScripts::Init: ScriptsArray[95] is the idle head.
void ScriptVm::ResetLists() {
    int next = -1;
    for (int i = 0; i < kMaxScripts; ++i) {
        RunningScript& s = scripts[i];
        s = RunningScript{};
        std::memcpy(s.name.data(), "noname", 7);
        s.prev = -1;
        s.next = next;
        if (next >= 0) {
            scripts[next].prev = i;
        }
        next = i;
    }
    activeScripts = -1;
    idleScripts = next;
}

bool ScriptVm::Init(const std::vector<std::uint8_t>& mainScm) {
    scriptSpace.fill(0);
    missionLocals.fill(0);
    ResetLists();
    // CTheScripts::Init (0x468D50): StuckCars.Init() after the cleanup and upside-down cars.
    stuckCars.Init();
    brains.Init();
    drawing.Init();
    mainScm_ = mainScm;
    const std::size_t count = std::min<std::size_t>(mainScm.size(), kMainScriptSize);
    if (count < 1) {
        return false;
    }
    std::memcpy(scriptSpace.data(), mainScm.data(), count);
    onAMissionFlag = 0;
    failCurrentMission = 0;
    alreadyRunningAMissionScript = false;
    multiScriptArray.fill(0);
    usedObjects.clear();
    streamedScriptEntries.clear();

    // GetSCMChunk: up to six chunks, each a GOTO to the next one and an index byte.
    std::uint32_t at = 0;
    for (int i = 0; i < 6 && at + 8 <= kMainScriptSize; ++i) {
        if (scriptSpace[at] != 0x02 || scriptSpace[at + 1] != 0x00 || scriptSpace[at + 2] != 0x01) {
            break;
        }
        const std::uint32_t nextChunk = Load32(&scriptSpace[at + 3]);
        const std::uint8_t index = scriptSpace[at + 7];
        const std::uint8_t* body = &scriptSpace[at + 8];
        if (index == 0) {
            // ReadObjectNamesFromScript (0x486720). Model indices come from the host later.
            const std::uint32_t n = Load32(body);
            for (std::uint32_t k = 0; k < n && k < kMaxUsedObjects; ++k) {
                UsedObject object;
                std::memcpy(object.name.data(), body + 4 + 24 * k, 24);
                usedObjects.push_back(object);
            }
        } else if (index == 1) {
            // ReadMultiScriptFileOffsetsFromScript (0x4867C0).
            mainScriptSize = Load32(body);
            largestMissionScriptSize = Load32(body + 4);
            std::memcpy(&numberOfMissionScripts, body + 8, 2);
            std::memcpy(&numberOfExclusiveMissionScripts, body + 10, 2);
            largestNumberOfMissionScriptLocalVariables = Load32(body + 12);
            for (int k = 0; k < numberOfMissionScripts && k < kMaxMissionScripts; ++k) {
                multiScriptArray[k] = static_cast<std::int32_t>(Load32(body + 16 + 4 * k));
            }
        } else if (index == 2) {
            // CStreamedScripts::ReadStreamedScriptData (0x470750); the chunk may extend past
            // the 200 000 bytes loaded, so it is read from the whole file.
            const std::size_t file = at + 8;
            if (file + 8 <= mainScm.size()) {
                largestStreamedScriptSize = Load32(&mainScm[file]);
                const std::uint32_t n = Load32(&mainScm[file + 4]);
                for (std::uint32_t k = 0; k < n && file + 8 + 28 * (k + 1) <= mainScm.size(); ++k) {
                    const std::uint8_t* e = &mainScm[file + 8 + 28 * k];
                    StreamedScriptEntry entry;
                    entry.name.assign(reinterpret_cast<const char*>(e), strnlen(reinterpret_cast<const char*>(e), 20));
                    entry.offset = Load32(e + 20);
                    entry.size = Load32(e + 24);
                    streamedScriptEntries.push_back(entry);
                }
            }
        }
        at = nextChunk;
    }
    UpdateObjectIndices();
    streamedScripts.assign(streamedScriptEntries.size(), {});
    streamedScriptUsers.assign(streamedScriptEntries.size(), 0);
    ReinitialiseSwitchStatementData();
    return true;
}

void ScriptVm::UpdateObjectIndices() {
    // The first entry is empty and skipped.
    for (std::size_t i = 1; i < usedObjects.size(); ++i) {
        auto& o = usedObjects[i];
        o.modelIndex = host_.modelIndexByName(std::string_view(o.name.data(), strnlen(o.name.data(), o.name.size())));
    }
}

std::int32_t ScriptVm::ModelFromParam(RunningScript& s, std::int32_t value) {
    if (value >= 0) {
        return value;
    }
    const std::int64_t index = -static_cast<std::int64_t>(value);
    if (index >= static_cast<std::int64_t>(usedObjects.size())) {
        Fault(s, "used object index out of range");
        return -1;
    }
    return usedObjects[static_cast<std::size_t>(index)].modelIndex;
}

void ScriptVm::SetStreamedScript(int index, std::vector<std::uint8_t> bytes) {
    if (index < 0) {
        return;
    }
    if (static_cast<std::size_t>(index) >= streamedScripts.size()) {
        streamedScripts.resize(index + 1);
        streamedScriptUsers.resize(index + 1);
    }
    bytes.resize(std::min<std::size_t>(bytes.size(), kStreamedScriptStride));
    streamedScripts[index] = std::move(bytes);
}

bool ScriptVm::HasStreamedScript(int index) const {
    return index >= 0 && static_cast<std::size_t>(index) < streamedScripts.size() && !streamedScripts[index].empty();
}

std::uint8_t* ScriptVm::Resolve(std::uint32_t address, std::size_t size) {
    if (address < kScriptSpaceSize) {
        return address + size <= kScriptSpaceSize ? &scriptSpace[address] : nullptr;
    }
    if (address >= kStreamedScriptBase) {
        const std::uint32_t index = (address - kStreamedScriptBase) / kStreamedScriptStride;
        const std::uint32_t offset = (address - kStreamedScriptBase) % kStreamedScriptStride;
        if (index < streamedScripts.size() && offset + size <= streamedScripts[index].size()) {
            return &streamedScripts[index][offset];
        }
    }
    return nullptr;
}

std::uint8_t* ScriptVm::Bytes(std::uint32_t address, std::size_t size) {
    std::uint8_t* p = Resolve(address, size);
    if (!p) {
        fault_ = true;
    }
    return p;
}

std::uint8_t ScriptVm::Read8(std::uint32_t address) {
    const std::uint8_t* p = Bytes(address, 1);
    return p ? *p : 0;
}

std::uint16_t ScriptVm::Read16(std::uint32_t address) {
    const std::uint8_t* p = Bytes(address, 2);
    std::uint16_t value = 0;
    if (p) {
        std::memcpy(&value, p, 2);
    }
    return value;
}

std::uint32_t ScriptVm::Read32(std::uint32_t address) {
    const std::uint8_t* p = Bytes(address, 4);
    return p ? Load32(p) : 0;
}

std::int16_t ScriptVm::FetchInt16(RunningScript& s) {
    const auto v = static_cast<std::int16_t>(Read16(s.ip));
    s.ip += 2;
    return v;
}

std::int32_t ScriptVm::FetchInt32(RunningScript& s) {
    const auto v = static_cast<std::int32_t>(Read32(s.ip));
    s.ip += 4;
    return v;
}

void ScriptVm::Fault(RunningScript& s, std::string_view what) {
    fault_ = true;
    char line[200];
    std::snprintf(line, sizeof(line), "script %s, command %04X at %08X (IP now %08X): %.*s", s.Name().c_str(),
        currentCommand_, currentCommandIp_, s.ip, static_cast<int>(what.size()), what.data());
    host_.log(line);
}

VarRef ScriptVm::GlobalRef(std::uint32_t offset) {
    if (offset >= kScriptSpaceSize) {
        return {};
    }
    return {&scriptSpace[offset], kScriptSpaceSize - offset};
}

VarRef ScriptVm::LocalRef(RunningScript& s, std::int64_t index) {
    if (s.isMission) {
        if (index >= 0 && index < kMissionLocalVars) {
            return {reinterpret_cast<std::uint8_t*>(&missionLocals[index]),
                static_cast<std::size_t>(4 * (kMissionLocalVars - index))};
        }
    } else if (index >= 0 && index < static_cast<std::int64_t>(s.locals.size())) {
        return {reinterpret_cast<std::uint8_t*>(&s.locals[index]),
            static_cast<std::size_t>(4 * (static_cast<std::int64_t>(s.locals.size()) - index))};
    }
    return {};
}

std::int32_t ScriptVm::GetInt(const VarRef& ref) {
    if (!ref.ptr || ref.avail < 4) {
        fault_ = true;
        return 0;
    }
    return static_cast<std::int32_t>(Load32(ref.ptr));
}

void ScriptVm::SetInt(const VarRef& ref, std::int32_t value) {
    if (!ref.ptr || ref.avail < 4) {
        fault_ = true;
        return;
    }
    Store32(ref.ptr, static_cast<std::uint32_t>(value));
}

char* ScriptVm::VarBytes(const VarRef& ref, std::size_t size) {
    if (!ref.ptr || ref.avail < size) {
        fault_ = true;
        return nullptr;
    }
    return reinterpret_cast<char*>(ref.ptr);
}

// 0x156E350: base (u16), index variable (u16), size (u8), flags (u8: bit 7 = global index).
void ScriptVm::ReadArrayInformation(RunningScript& s, bool updateIp, std::uint16_t* base, std::int32_t* index) {
    const std::uint32_t ip = s.ip;
    *base = Read16(ip);
    const std::uint16_t indexVar = Read16(ip + 2);
    const std::uint8_t flags = Read8(ip + 5);
    *index = (flags & 0x80) ? GetGlobal(indexVar) : GetLocal(s, indexVar);
    if (updateIp) {
        s.ip = ip + 6;
    }
}

// 0x463CC0: base + (u16)index * size, in the current local block.
VarRef ScriptVm::LocalArrayElement(RunningScript& s, std::uint16_t base, std::int32_t index, std::uint8_t size) {
    const std::int64_t slot = static_cast<std::int64_t>(static_cast<std::uint16_t>(index)) * size + base;
    return LocalRef(s, slot);
}

// One numeric parameter as CollectParameters (0x464080) reads it. A local array index is
// truncated to 16 bits, a global array index is not.
bool ScriptVm::ReadNumber(RunningScript& s, std::int32_t& value) {
    const auto type = static_cast<std::uint8_t>(FetchInt8(s));
    switch (type) {
    case kInt32:
    case kFloat:
        value = FetchInt32(s);
        return true;
    case kGlobalVar:
        value = GetGlobal(static_cast<std::uint16_t>(FetchInt16(s)));
        return true;
    case kLocalVar:
        value = GetLocal(s, static_cast<std::uint16_t>(FetchInt16(s)));
        return true;
    case kInt8:
        value = FetchInt8(s);
        return true;
    case kInt16:
        value = FetchInt16(s);
        return true;
    case kGlobalArray: {
        std::uint16_t base;
        std::int32_t index;
        ReadArrayInformation(s, true, &base, &index);
        value = GetGlobal(base + static_cast<std::uint32_t>(index) * 4u);
        return true;
    }
    case kLocalArray: {
        std::uint16_t base;
        std::int32_t index;
        ReadArrayInformation(s, true, &base, &index);
        value = GetInt(LocalArrayElement(s, base, index, 1));
        return true;
    }
    default:
        return false;
    }
}

void ScriptVm::CollectParameters(RunningScript& s, int count) {
    for (int i = 0; i < count; ++i) {
        std::int32_t value = 0;
        if (ReadNumber(s, value)) {
            if (i < static_cast<int>(scriptParams.size())) {
                scriptParams[i] = value;
            } else {
                Fault(s, "more than 32 parameters");
            }
        }
    }
}

// 0x464250: returns -1 for a type it does not read and restores the IP.
std::int32_t ScriptVm::CollectNextParameterWithoutIncreasingPC(RunningScript& s) {
    const std::uint32_t ip = s.ip;
    std::int32_t value = -1;
    std::int32_t read = 0;
    if (ReadNumber(s, read)) {
        value = read;
    }
    s.ip = ip;
    return value;
}

// 0x464370: only variables and arrays are written; other types consume their type byte.
void ScriptVm::StoreParameters(RunningScript& s, int count) {
    for (int i = 0; i < count; ++i) {
        const std::int32_t value = i < static_cast<int>(scriptParams.size()) ? scriptParams[i] : 0;
        const auto type = static_cast<std::uint8_t>(FetchInt8(s));
        switch (type) {
        case kGlobalVar:
            SetGlobal(static_cast<std::uint16_t>(FetchInt16(s)), value);
            break;
        case kLocalVar:
            SetLocal(s, static_cast<std::uint16_t>(FetchInt16(s)), value);
            break;
        case kGlobalArray: {
            std::uint16_t base;
            std::int32_t index;
            ReadArrayInformation(s, true, &base, &index);
            SetGlobal(base + static_cast<std::uint32_t>(index) * 4u, value);
            break;
        }
        case kLocalArray: {
            std::uint16_t base;
            std::int32_t index;
            ReadArrayInformation(s, true, &base, &index);
            SetInt(LocalArrayElement(s, base, index, 1), value);
            break;
        }
        default:
            break;
        }
    }
}

// 0x464500: numeric values into the new script's locals until an end-of-arguments byte.
// The values are read in the context of the starting script (its mission flag). Other
// types consume their type byte and still take a slot.
void ScriptVm::ReadParametersForNewlyStartedScript(RunningScript& s, RunningScript& target) {
    std::size_t slot = 0;
    for (;;) {
        const std::uint32_t at = s.ip;
        if (Read8(at) == kEndOfArgs || fault_) {
            s.ip = at + 1;
            return;
        }
        std::int32_t value = 0;
        if (ReadNumber(s, value)) {
            if (slot < target.locals.size()) {
                target.locals[slot] = value;
            } else {
                Fault(s, "too many arguments for a new script");
                return;
            }
        }
        ++slot;
    }
}

// 0x463D50.
void ScriptVm::ReadTextLabelFromScript(RunningScript& s, char* buffer, std::uint8_t length) {
    const auto type = static_cast<std::uint8_t>(FetchInt8(s));
    const auto longLength = static_cast<std::size_t>(length < 16 ? length : 16);
    switch (type) {
    case kStaticShortString:
        for (int i = 0; i < 8; ++i) {
            buffer[i] = static_cast<char>(FetchInt8(s));
        }
        break;
    case kGlobalShortStringVar:
    case kLocalShortStringVar: {
        const auto index = static_cast<std::uint16_t>(FetchInt16(s));
        const VarRef ref = type == kGlobalShortStringVar ? GlobalRef(index) : LocalRef(s, index);
        if (const char* src = VarBytes(ref, 8)) {
            StrNCopy(buffer, src, 8);
        }
        break;
    }
    case kGlobalShortStringArray:
    case kGlobalLongStringArray: {
        std::uint16_t base;
        std::int32_t index;
        ReadArrayInformation(s, true, &base, &index);
        const bool shortString = type == kGlobalShortStringArray;
        const std::uint32_t size = shortString ? 8 : 16;
        const std::size_t count = shortString ? 8 : longLength;
        if (const char* src = VarBytes(GlobalRef(base + static_cast<std::uint32_t>(index) * size), count)) {
            StrNCopy(buffer, src, count);
        }
        break;
    }
    case kLocalShortStringArray:
    case kLocalLongStringArray: {
        std::uint16_t base;
        std::int32_t index;
        ReadArrayInformation(s, true, &base, &index);
        const bool shortString = type == kLocalShortStringArray;
        const std::size_t count = shortString ? 8 : longLength;
        if (const char* src = VarBytes(LocalArrayElement(s, base, index, shortString ? 2 : 4), count)) {
            StrNCopy(buffer, src, count);
        }
        break;
    }
    case kPascalString: {
        // The length byte is sign-extended: a length of 128 or more copies nothing. A string
        // longer than the buffer overruns the caller's stack buffer in the executable; here
        // the bytes past the buffer are read and dropped.
        const std::int16_t n = FetchInt8(s);
        for (std::int16_t i = 0; i < n; ++i) {
            const char c = static_cast<char>(FetchInt8(s));
            if (i < length) {
                buffer[i] = c;
            }
        }
        const auto low = static_cast<std::uint8_t>(n);
        if (low < length) {
            std::memset(buffer + low, 0, static_cast<std::size_t>(length - low));
        }
        break;
    }
    case kStaticLongString:
        if (length < 16) {
            for (std::uint8_t i = 0; i < length; ++i) {
                buffer[i] = static_cast<char>(FetchInt8(s));
            }
            s.ip += 16u - length;
        } else {
            for (int i = 0; i < 16; ++i) {
                buffer[i] = static_cast<char>(FetchInt8(s));
            }
        }
        break;
    case kGlobalLongStringVar:
    case kLocalLongStringVar: {
        const auto index = static_cast<std::uint16_t>(FetchInt16(s));
        const VarRef ref = type == kGlobalLongStringVar ? GlobalRef(index) : LocalRef(s, index);
        if (const char* src = VarBytes(ref, longLength)) {
            StrNCopy(buffer, src, longLength);
        }
        break;
    }
    default:
        break;
    }
}

// 0x464790. Types that are not variables return null.
VarRef ScriptVm::GetPointerToScriptVariable(RunningScript& s) {
    const auto type = static_cast<std::uint8_t>(FetchInt8(s));
    switch (type) {
    case kGlobalVar:
    case kGlobalShortStringVar:
    case kGlobalLongStringVar:
        return GlobalRef(static_cast<std::uint16_t>(FetchInt16(s)));
    case kLocalVar:
    case kLocalShortStringVar:
    case kLocalLongStringVar:
        return LocalRef(s, static_cast<std::uint16_t>(FetchInt16(s)));
    case kGlobalArray:
    case kGlobalShortStringArray:
    case kGlobalLongStringArray: {
        std::uint16_t base;
        std::int32_t index;
        ReadArrayInformation(s, true, &base, &index);
        const std::uint32_t size = type == kGlobalLongStringArray ? 16 : type == kGlobalShortStringArray ? 8 : 4;
        return GlobalRef(base + static_cast<std::uint32_t>(index) * size);
    }
    case kLocalArray:
    case kLocalShortStringArray:
    case kLocalLongStringArray: {
        std::uint16_t base;
        std::int32_t index;
        ReadArrayInformation(s, true, &base, &index);
        const std::uint8_t size = type == kLocalLongStringArray ? 4 : type == kLocalShortStringArray ? 2 : 1;
        return LocalArrayElement(s, base, index, size);
    }
    default:
        return {};
    }
}

// 0x464700 (relocated to 0x156F340): returned as 16 bits.
std::uint16_t ScriptVm::GetIndexOfGlobalVariable(RunningScript& s) {
    const auto type = static_cast<std::uint8_t>(FetchInt8(s));
    if (type == kGlobalVar) {
        return static_cast<std::uint16_t>(FetchInt16(s));
    }
    if (type == kGlobalArray) {
        std::uint16_t base;
        std::int32_t index;
        ReadArrayInformation(s, true, &base, &index);
        return static_cast<std::uint16_t>(base + static_cast<std::uint32_t>(index) * 4u);
    }
    // The executable returns the low word of the script's address here.
    Fault(s, "GetIndexOfGlobalVariable on a non-global parameter");
    return 0;
}

// 0x4859D0.
void ScriptVm::UpdateCompareFlag(RunningScript& s, bool state) {
    if (s.notFlag) {
        state = !state;
    }
    const std::uint16_t a = s.andOrState;
    if (a == 0) {
        s.condResult = state;
        return;
    }
    if (a >= 1 && a <= 8) {
        s.condResult = s.condResult && state;
        s.andOrState = a == 1 ? 0 : static_cast<std::uint16_t>(a - 1);
        return;
    }
    if (a >= 21 && a <= 28) {
        s.condResult = s.condResult || state;
        s.andOrState = a == 21 ? 0 : static_cast<std::uint16_t>(a - 1);
    }
}

// 0x464DA0 (relocated to 0x15620B0): a negative label is relative to the script's base.
void ScriptVm::UpdatePC(RunningScript& s, std::int32_t newIp) {
    s.ip = newIp >= 0 ? static_cast<std::uint32_t>(newIp) : s.baseIp - static_cast<std::uint32_t>(newIp);
}

bool ScriptVm::IsPlayerOnAMission() {
    return onAMissionFlag != 0 && GetGlobal(static_cast<std::uint32_t>(onAMissionFlag)) == 1;
}

// The IP stack unwinds to its first entry, as the executable's loop does.
static void ResetIp(RunningScript& s) {
    if (s.stackDepth > 1) {
        s.stackDepth = 1;
    }
    if (s.stackDepth == 1) {
        s.stackDepth = 0;
        s.ip = s.ipStack[0];
    }
}

// 0x485A50. CMessages::ClearSmallMessagesOnly is the host's (onDeathArrest).
void ScriptVm::DoDeathArrestCheck(RunningScript& s) {
    if (!s.isDeathArrestCheckEnabled || !IsPlayerOnAMission() || !host_.playerRestartingAfterDeathOrArrest()) {
        return;
    }
    SetGlobal(static_cast<std::uint32_t>(onAMissionFlag), 0);
    ResetIp(s);
    s.doneDeathArrest = true;
    s.wakeTime = 0;
}

// 0x465AA0: the script becomes inactive, a streamed script loses a user, and a brain script
// lets its ped or object go (ScriptBrains::ScriptShutDown) by the handle in its first local
// (the mission locals' for a mission script).
void ScriptVm::ShutdownThisScript(RunningScript& s) {
    s.isActive = false;
    if (s.isExternal && s.baseIp >= kStreamedScriptBase) {
        const std::uint32_t index = (s.baseIp - kStreamedScriptBase) / kStreamedScriptStride;
        if (index < streamedScriptUsers.size()) {
            --streamedScriptUsers[index];
        }
    }
    if (s.externalType >= 0) {
        brains.ScriptShutDown(*this, s.externalType, s.isMission ? missionLocals[0] : s.locals[0]);
    }
}

// 0x156BFB0.
RunningScript* ScriptVm::StartNewStreamedScript(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= streamedScriptUsers.size() || !HasStreamedScript(index)) {
        return nullptr;
    }
    RunningScript* started = StartNewScript(StreamedScriptAddress(index));
    if (!started) {
        return nullptr;
    }
    started->baseIp = StreamedScriptAddress(index);
    started->isExternal = true;
    ++streamedScriptUsers[static_cast<std::size_t>(index)];
    world.game->MarkStreamedScriptAsNoLongerNeeded(index);
    return started;
}

// 0x464C00 (relocated to 0x1561990).
void ScriptVm::AddScriptToList(RunningScript& s, int& list) {
    const int self = IndexOf(s);
    s.next = list;
    s.prev = -1;
    if (list >= 0) {
        scripts[list].prev = self;
    }
    list = self;
}

// 0x464BD0 (relocated to 0x156DD60). The script keeps its own links.
void ScriptVm::RemoveScriptFromList(RunningScript& s, int& list) {
    if (s.prev >= 0) {
        scripts[s.prev].next = s.next;
    } else {
        list = s.next;
    }
    if (s.next >= 0) {
        scripts[s.next].prev = s.prev;
    }
}

// 0x464C20 (relocated to 0x156A2A0): the idle head, then CRunningScript::Init.
RunningScript* ScriptVm::StartNewScript(std::uint32_t ip) {
    if (idleScripts < 0) {
        host_.log("StartNewScript: no idle script left");
        return nullptr;
    }
    RunningScript& s = scripts[idleScripts];
    RemoveScriptFromList(s, idleScripts);
    // CRunningScript::Init (0x4648E0, relocated to 0x15626B0) copies "noname" with its NUL,
    // seven bytes: the eighth name byte keeps the previous script's value.
    const char lastNameByte = s.name[7];
    s = RunningScript{};
    std::memcpy(s.name.data(), "noname", 7);
    s.name[7] = lastNameByte;
    s.ip = ip;
    AddScriptToList(s, activeScripts);
    s.isActive = true;
    return &s;
}

// 0x464C90 (relocated to 0x156E210): the idle list is searched for that slot.
RunningScript* ScriptVm::StartNewScriptAt(std::uint32_t ip, std::uint16_t index) {
    int found = idleScripts;
    while (found >= 0 && found != index) {
        found = scripts[found].next;
    }
    if (found < 0) {
        return nullptr;
    }
    RunningScript& s = scripts[found];
    RemoveScriptFromList(s, idleScripts);
    const char lastNameByte = s.name[7];
    s = RunningScript{};
    std::memcpy(s.name.data(), "noname", 7);
    s.name[7] = lastNameByte;
    s.ip = ip;
    AddScriptToList(s, activeScripts);
    s.isActive = true;
    return &s;
}

// 0x470370.
void ScriptVm::ReinitialiseSwitchStatementData() {
    numberOfEntriesStillToReadForSwitch = 0;
    valueToCheckInSwitchStatement = 0;
    switchDefaultExists = false;
    switchDefaultAddress = 0;
    numberOfEntriesInSwitchTable = 0;
}

// 0x470390.
void ScriptVm::AddToSwitchJumpTable(std::int32_t value, std::int32_t label) {
    if (numberOfEntriesInSwitchTable < kMaxSwitchCases) {
        switchJumpTable[numberOfEntriesInSwitchTable] = {value, label};
    }
    ++numberOfEntriesInSwitchTable;
}

// 0x4703C0 (body 0x1561B80): the cases are sorted by value. The executable halves the range
// [first, last] with byte indices until the two ends are adjacent, taking a case whose value
// equals the switch value at once (signed compare: below goes to the upper end, above to the
// lower one); then it tries the upper end, then the lower end, and otherwise jumps to the default
// label. Every way out clears the switch state. A table with no cases or more than 75 gets the
// default here; the executable would search its byte indices past the 75 cases.
std::int32_t ScriptVm::UseSwitchJumpTable() {
    std::int32_t target = switchDefaultAddress;
    const std::uint32_t last = static_cast<std::uint32_t>(numberOfEntriesInSwitchTable) - 1u;
    if (last < static_cast<std::uint32_t>(kMaxSwitchCases)) {
        const std::int32_t value = valueToCheckInSwitchStatement;
        std::uint32_t first = 0;
        std::uint32_t upper = last;
        bool matched = false;
        while (!matched && upper - first > 1u) {
            const std::uint32_t middle = (upper + first) >> 1;
            const SwitchCase& probe = switchJumpTable[middle];
            if (probe.value == value) {
                target = probe.label;
                matched = true;
            } else if (value < probe.value) {
                upper = middle;
            } else {
                first = middle;
            }
        }
        if (!matched) {
            if (switchJumpTable[upper].value == value) {
                target = switchJumpTable[upper].label;
            } else if (switchJumpTable[first].value == value) {
                target = switchJumpTable[first].label;
            }
        }
    }
    ReinitialiseSwitchStatementData();
    return target;
}

OpcodeResult ScriptVm::ProcessOneCommand(RunningScript& s) {
    ++commandsExecuted;
    currentCommandIp_ = s.ip;
    currentScript_ = &s;
    const std::uint16_t word = Read16(s.ip);
    s.ip += 2;
    const int command = word & 0x7FFF;
    currentCommand_ = command;
    s.notFlag = (word & 0x8000) != 0;
    if (host_.trace) {
        host_.trace(s, command, currentCommandIp_);
    }
    if (fault_) {
        Fault(s, "instruction outside script memory");
        return OpcodeResult::Wait;
    }
    if (const CommandHandler handler = HandlerOf(command)) {
        const OpcodeResult result = handler(*this, s, command);
        if (fault_) {
            Fault(s, "memory fault in a command");
            return OpcodeResult::Wait;
        }
        return result;
    }
    if (command >= kCommandCount || ExecutableDefault(command)) {
        return OpcodeResult::Undefined;
    }
    if (std::find(unportedSeen_.begin(), unportedSeen_.end(), command) == unportedSeen_.end()) {
        unportedSeen_.push_back(command);
    }
    if (host_.unported && host_.unported(*this, s, command)) {
        return fault_ ? OpcodeResult::Wait : OpcodeResult::Continue;
    }
    char text[64];
    std::snprintf(text, sizeof(text), "unported command %04X", command);
    s.ip -= 2;
    Fault(s, text);
    return OpcodeResult::Wait;
}

// 0x469F00.
OpcodeResult ScriptVm::ProcessScript(RunningScript& s) {
    if (s.halted) {
        return OpcodeResult::Continue;
    }
    if (s.sceneSkipIp != 0 && host_.cutsceneSkipPressed()) {
        // CHud::m_BigMessage[1][0] = 0 is the host's.
        UpdatePC(s, s.sceneSkipIp);
        s.sceneSkipIp = 0;
        s.wakeTime = 0;
    }
    if (s.usesMissionCleanup) {
        DoDeathArrestCheck(s);
    }
    if (s.isMission && failCurrentMission == 1) {
        ResetIp(s);
    }
    ReinitialiseSwitchStatementData();
    if (host_.timeInMilliseconds() >= s.wakeTime) {
        fault_ = false;
        while (ProcessOneCommand(s) == OpcodeResult::Continue) {
        }
        if (fault_) {
            s.halted = true;
            fault_ = false;
        }
    }
    return OpcodeResult::Continue;
}

// 0x1565D40: the first free entry (type 0) takes the entity; a full list drops it.
void ScriptVm::AddToMissionCleanup(std::int32_t handle, std::uint8_t type) {
    for (MissionCleanupEntry& entry : missionCleanup) {
        if (entry.type == 0) {
            entry.handle = handle;
            entry.type = type;
            ++missionCleanupCount;
            return;
        }
    }
}

// 0x156E810: every matching entry is emptied and counted down, empty entries included when a
// command passes type 0.
void ScriptVm::RemoveFromMissionCleanup(std::int32_t handle, std::uint8_t type) {
    for (MissionCleanupEntry& entry : missionCleanup) {
        if (entry.type != type || entry.handle != handle) {
            continue;
        }
        if (type >= 1 && type <= 3) {
            world.game->ReleaseMissionEntity(type, handle);
        }
        entry = {};
        --missionCleanupCount;
    }
}

void ScriptVm::ProcessMissionCleanup() {
    std::vector<MissionCleanupEntry> entries;
    for (const MissionCleanupEntry& entry : missionCleanup) {
        if (entry.type != 0) {
            entries.push_back(entry);
        }
    }
    // CMissionCleanup::Process (0x468C91): type 13 is LOAD_TEXTURE_DICTIONARY's.
    for (const MissionCleanupEntry& entry : entries) {
        if (entry.type == 13) {
            drawing.RemoveScriptTextureDictionary();
        }
    }
    world.game->MissionCleanup(entries);
    missionCleanup.fill({});
    missionCleanupCount = 0;
    // CMissionCleanup::Process: CTheScripts::UpsideDownCars.Init() and StuckCars.Init().
    upsideDownCars = {};
    stuckCars.Init();
}

// 0x46A000, the script part, CUpsideDownCarCheck::UpdateTimers and CStuckCarCheck::Process. The
// other per-frame work (mission cleanup collision, spheres, searchlights, intro text) belongs to those
// systems.
void ScriptVm::Process() {
    commandsExecuted = 0;
    scriptsUpdated = 0;
    // The timers use CTimer::ms_fTimeStepNonClipped (0xB7CB58), not ms_fTimeStep.
    float step = host_.timeStepNonClipped() * 0.02f;
    step = step * 1000.0f;
    const auto stepMs = static_cast<std::int32_t>(static_cast<std::int64_t>(step));
    // UpsideDownCars.UpdateTimers (0x4655E0, called first): ms_fTimeStep (0xB7CB5C), not the
    // unclipped step. A negative handle names no vehicle (CPool::GetAt would read before the
    // pool's flag array; the slots it is called for are the empty ones).
    UpdateUpsideDownCarTimers(upsideDownCars, host_.timeStep(), [this](std::int32_t car) -> std::optional<bool> {
        if (car < 0) {
            return std::nullopt;
        }
        return world.vehicles->IsCarUpsideDown(car);
    });
    // StuckCars.Process (0x465680), after UpdateTimers, with CTimer::m_snTimeInMilliseconds. Without a host
    // world (headless runs) the check does not run; AddCarToCheck added nothing then either.
    if (StuckCarServices* stuckWorld = world.vehicles->StuckCarWorld()) {
        stuckCars.Process(host_.timeInMilliseconds(), *stuckWorld);
    }
    // 0x46A067, after the upside-down and stuck car checks, the cleanup and the searchlights.
    brains.ProcessWaitingForScriptBrainArray(*this);
    if (failCurrentMission > 0) {
        --failCurrentMission;
    }
    // The script text of the last frame is dropped while text commands are on; state 1 turns
    // them off after this frame (0x46A07C).
    if (useTextCommands != 0) {
        drawing.ClearFrame();
        if (useTextCommands == 1) {
            useTextCommands = 0;
        }
    }
    missionLocals[kTimerA] += stepMs;
    missionLocals[kTimerB] += stepMs;
    int index = activeScripts;
    while (index >= 0) {
        ++scriptsUpdated;
        RunningScript& s = scripts[index];
        const int next = s.next;
        s.locals[kTimerA] += stepMs;
        s.locals[kTimerB] += stepMs;
        ProcessScript(s);
        if (next < 0 || !scripts[next].isActive) {
            break;
        }
        index = next;
    }
}

}

namespace sa::exe_tables {

bool LoadScriptCommandDefaults(ExeReader& reader) {
    std::bitset<scm::kCommandCount> defaults;
    for (int index = 0; index < scm::kCommandCount / 100; ++index) {
        // The 27 handlers, one per hundred commands (table at 0x8A6168).
        const std::uint32_t handler = reader.U32(0x8A6168 + 4 * static_cast<std::uint32_t>(index));
        if (!reader.Ok() || !scm::ReadHandlerDefaults(reader, handler, index, defaults)) {
            return false;
        }
    }
    scm::gExecutableDefaults = defaults;
    return true;
}

}
