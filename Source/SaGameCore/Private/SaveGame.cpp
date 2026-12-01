#include "SaveGame.h"

#include "Shopping.h"

#include "Cheat.h"
#include "PedPhysics.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>

namespace sa::save {
namespace {

template <typename T>
T Get(const std::uint8_t* raw, std::size_t offset) {
    T value;
    std::memcpy(&value, raw + offset, sizeof(T));
    return value;
}

template <typename T>
void Put(std::uint8_t* raw, std::size_t offset, T value) {
    std::memcpy(raw + offset, &value, sizeof(T));
}

template <typename T>
void Append(std::vector<std::uint8_t>& out, T value) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

void AppendBytes(std::vector<std::uint8_t>& out, const std::uint8_t* data, std::size_t size) {
    out.insert(out.end(), data, data + size);
}

// Addresses of the executable the saved CRunningScript images hold as pointers.
constexpr std::uint32_t kScriptSpaceAddress = 0xA49960; // CTheScripts::ScriptSpace
constexpr std::uint32_t kScriptsArrayAddress = 0xA8B430; // CTheScripts::ScriptsArray
constexpr std::size_t kRunningScriptSize = 0xE0;

// The scripts block after the globals (offsets from their end).
constexpr std::size_t kBrainsSize = 70 * 20;         // ScriptsForBrains (0xA90CF0)
constexpr std::size_t kOnAMissionOffset = kBrainsSize;         // OnAMissionFlag (0xA476AC)
constexpr std::size_t kLastMissionPassedOffset = kBrainsSize + 4; // LastMissionPassedTime (0xA476A8)
constexpr std::size_t kSwapsOffset = kBrainsSize + 8;          // BuildingSwapArray, 25 * 16
constexpr std::size_t kInvisibilityOffset = kSwapsOffset + 400; // InvisibilitySettingArray, 20 * 8
constexpr std::size_t kBlockedModelsOffset = kInvisibilityOffset + 160; // VehicleModelsBlockedByScript, 20 * 4
constexpr std::size_t kConnectLodsOffset = kBlockedModelsOffset + 80;   // ScriptConnectLodsObjects, 10 * 8
constexpr std::size_t kAnimGroupsOffset = kConnectLodsOffset + 80;      // ScriptAttachedAnimGroups, 8 * 20
constexpr std::size_t kFlagsOffset = kAnimGroupsOffset + 160;  // bUsingAMultiScriptFile, 0xA444A6
constexpr std::size_t kSizesOffset = kFlagsOffset + 2;         // five script sizes and counts, 16 bytes
constexpr std::size_t kScriptCountOffset = kSizesOffset + 16;
constexpr std::size_t kScriptsOffset = kScriptCountOffset + 4;
constexpr std::size_t kSavedScriptSize = 2 + kRunningScriptSize + 4 + 4 * scm::kMaxStackDepth;

constexpr std::size_t kPickupSize = 0x20;
constexpr std::size_t kPickupsTail = 2 + 1 + 4 * Pickups::kCollectedCount;

// The blocks a new game stands in for a system the port does not have: the state right after
// the system's Init, before any data file or script fills it (docs/notes/savegame.ru.md).
std::vector<std::uint8_t> NewGameBlock(int block) {
    std::vector<std::uint8_t> out;
    const auto zeros = [&out](std::size_t count) { out.insert(out.end(), count, 0); };
    switch (block) {
    case kSimpleVariables: {
        out.resize(SimpleVariables::kSize);
        SimpleVariables variables;
        variables.versionId = CurrentVersionNumber();
        variables.Write(out.data());
        break;
    }
    case kScripts: {
        Append<std::uint32_t>(out, 0);
        // An unused CScriptsForBrains entry: no streamed script, no model, active, radius 5.
        for (int i = 0; i < 70; ++i) {
            Append<std::int16_t>(out, -1);
            Append<std::int16_t>(out, -1);
            Append<std::uint32_t>(out, 1);
            Append<float>(out, 5.0f);
            zeros(8);
        }
        Append<std::uint32_t>(out, 0);
        Append<std::int32_t>(out, -1);
        for (int i = 0; i < 25; ++i) { // no building, models -1
            zeros(8);
            Append<std::int32_t>(out, -1);
            Append<std::int32_t>(out, -1);
        }
        zeros(160);
        out.insert(out.end(), 80 + 80, 0xFF);
        for (int i = 0; i < 8; ++i) {
            Append<std::int32_t>(out, -1);
            zeros(16);
        }
        out.push_back(1);
        out.push_back(0);
        zeros(16 + 4);
        break;
    }
    case kPools:
        zeros(8); // no peds, no objects
        break;
    case kGarages:
        zeros(39 + 4 * 20 * 0x40);
        break;
    case kGameLogic:
        zeros(4);
        out.push_back(1);
        out.push_back(1);
        zeros(5);
        break;
    case kPaths:
        zeros(4);
        break;
    case kPickups:
        zeros(Pickups::kCount * kPickupSize);
        for (int i = 0; i < Pickups::kCount; ++i) {
            Put<std::uint16_t>(out.data(), i * kPickupSize + 0x1A, 1); // CPickups::Init: every reference index is 1
        }
        Append<std::uint16_t>(out, 0);
        out.push_back(10);
        zeros(4 * Pickups::kCollectedCount);
        break;
    case kRestart:
        zeros(4 + 1 + 12);
        out.push_back(1);
        out.push_back(1);
        zeros(12 + 4 + 4 + 12 + 4 + 4);
        break;
    case kRadar:
        for (int i = 0; i < 175; ++i) { // an unused tRadarTrace
            zeros(20);
            Append<std::uint32_t>(out, 1);
            Append<float>(out, 1.0f);
            Append<std::uint32_t>(out, 1);
            zeros(4);
            Append<std::uint32_t>(out, 0x100);
        }
        break;
    case kZones:
        zeros(4 + 6 + 100 + 4);
        break;
    case kGangs:
        for (int i = 0; i < 10; ++i) {
            Append<std::uint32_t>(out, 0xFF);
            zeros(12);
        }
        break;
    case kCarGenerators:
        zeros(4);
        out.push_back(1);
        out.push_back(0);
        zeros(4);
        for (int i = 0; i < 15; ++i) {
            Append<std::int32_t>(out, -1);
            zeros(12);
        }
        break;
    case kPlayerInfo: {
        Append<std::uint32_t>(out, PlayerInfoSave::kSize);
        out.resize(4 + PlayerInfoSave::kSize);
        PlayerInfoSave().Write(out.data() + 4);
        break;
    }
    case kStats: {
        sa::Stats stats;
        stats.Init();
        out=stats.Save();
        break;
    }
    case kSetPieces:
        zeros(4 + 0x1A40);
        break;
    case kStreaming:
        out.assign(26316, 0xFF); // no model loaded
        break;
    case kPedTypes:
        zeros(640);
        break;
    case kTags:
        zeros(4);
        break;
    case kIpls:
        Append<std::uint32_t>(out, 0x100);
        zeros(255);
        break;
    case kShopping:
        zeros(8);
        break;
    case kGangWars:
        Append<std::uint32_t>(out, 0x58);
        zeros(0x58);
        Put<std::int32_t>(out.data(), 4 + 0x0C, -1);
        Put<std::int32_t>(out.data(), 4 + 0x10, -1);
        break;
    case kStuntJumps:
        zeros(4);
        break;
    case kEntryExits:
        zeros(4);
        Append<std::uint16_t>(out, 0xFFFF);
        break;
    case kRadioTracks:
        out.assign(14 * 272, 0xFF);
        zeros(28);
        break;
    case kUser3dMarkers:
        zeros(5 * 0x1C);
        break;
    default: // PHONEINFO, PED GENERATORS, AUDIO SCRIPT OBJECT: a tag and nothing else
        break;
    }
    return out;
}

// Reads a block as its Load function does, keeping every byte read.
struct BlockReader {
    SaveReader& in;
    std::vector<std::uint8_t>& out;
    bool ok{true};

    bool Take(std::size_t size) {
        while (ok && size > 0) {
            const std::size_t part = std::min<std::size_t>(size, kWorkBufferSize);
            const std::size_t at = out.size();
            out.resize(at + part);
            ok = in.LoadDataFromWorkBuffer(out.data() + at, static_cast<std::int32_t>(part));
            size -= part;
        }
        return ok;
    }
    template <typename T>
    T Value() {
        const std::size_t at = out.size();
        if (!Take(sizeof(T))) {
            return T{};
        }
        return Get<T>(out.data(), at);
    }
    // A count the executable trusts; a corrupt one would read past the file, which fails here.
    bool Repeat(std::int64_t count, std::size_t size) {
        if (count < 0) {
            return ok;
        }
        if (static_cast<std::uint64_t>(count) * size > kSaveFileSize) {
            ok = false;
            return false;
        }
        return Take(static_cast<std::size_t>(count) * size);
    }
};

bool ReadBlock(int block, SaveReader& in, std::vector<std::uint8_t>& out) {
    BlockReader r{in, out};
    switch (block) {
    case kSimpleVariables:
        r.Take(SimpleVariables::kSize);
        break;
    case kScripts: // CTheScripts::Load (0x5D4FD0)
        r.Repeat(r.Value<std::uint32_t>(), 1);
        r.Take(kScriptCountOffset);
        r.Repeat(r.Value<std::uint32_t>(), kSavedScriptSize);
        break;
    case kPools: // CPools::LoadPedPool (0x5D2D70), LoadObjectPool (0x5D4A40)
        r.Repeat(r.Value<std::int32_t>(), PlayerPedSave::kSize);
        r.Repeat(r.Value<std::int32_t>(), 4 + 4 + 4 + 0x30);
        break;
    case kGarages: { // CGarages::Load (0x5D3270): the count, 35 bytes, 4 * 20 stored cars, the garages
        const auto count = r.Value<std::uint32_t>();
        r.Take(35 + 4 * 20 * 0x40);
        r.Repeat(count, 0x50);
        break;
    }
    case kGameLogic: { // CGameLogic::Load (0x5D3440)
        const auto count = r.Value<std::int32_t>();
        r.Take(7);
        r.Repeat(count, 12 + 4);
        break;
    }
    case kPaths: // CPathFind::Load (0x5D3500)
        r.Repeat(r.Value<std::int32_t>(), 0x1C);
        break;
    case kPickups: // CPickups::Load (0x5D35A0)
        r.Take(Pickups::kCount * kPickupSize + kPickupsTail);
        break;
    case kRestart: // CRestart::Load (0x5D3770)
        r.Repeat(r.Value<std::uint16_t>(), 12 + 4 + 4);
        r.Repeat(r.Value<std::uint16_t>(), 12 + 4 + 4);
        r.Take(1 + 12 + 1 + 1 + 12 + 4 + 4 + 12 + 4 + 4);
        break;
    case kRadar: // CRadar::Load (0x5D53C0)
        r.Take(175 * 0x28);
        break;
    case kZones: { // CTheZones::Load (0x5D2F40)
        r.Take(4);
        const auto navigation = r.Value<std::uint16_t>();
        const auto info = r.Value<std::uint16_t>();
        const auto map = r.Value<std::uint16_t>();
        r.Repeat(navigation, 0x20);
        r.Repeat(info, 0x11);
        r.Repeat(map, 0x20);
        r.Take(100 + 4);
        break;
    }
    case kGangs: // CGangs::Load (0x5D3A90)
        r.Take(10 * 0x10);
        break;
    case kCarGenerators: { // CTheCarGenerators::Load (0x5D39B0)
        const auto count = r.Value<std::uint32_t>();
        r.Take(2);
        r.Repeat(count, 2 + 0x20);
        r.Take(4 + 15 * 0x10);
        break;
    }
    case kPlayerInfo: // CPlayerInfo::Load (0x5D3B00): the size is read and not used
        r.Take(4 + PlayerInfoSave::kSize);
        break;
    case kStats: // CStats::Load (0x5D3BF0)
        r.Take(0x148 + 0x37C + 0x80 + 8 + 0x38 + 0x190 + 0x80);
        break;
    case kSetPieces:
        r.Take(4 + 0x1A40);
        break;
    case kStreaming: // CStreaming::Load (0x5D29E0): one byte for each of the 26316 models
        r.Take(26316);
        break;
    case kPedTypes:
        r.Take(32 * 5 * 4);
        break;
    case kTags:
        r.Repeat(r.Value<std::uint32_t>(), 1);
        break;
    case kIpls:
        r.Take(4 + 255);
        break;
    case kShopping:
        r.Repeat(r.Value<std::uint32_t>(), 8);
        r.Repeat(r.Value<std::uint32_t>(), 1);
        break;
    case kGangWars:
        r.Take(4 + 0x58);
        break;
    case kStuntJumps:
        r.Repeat(r.Value<std::uint32_t>(), 0x44);
        break;
    case kEntryExits: { // CEntryExitManager::Load (0x5D55C0)
        r.Repeat(r.Value<std::int32_t>(), 2);
        while (r.ok && r.Value<std::uint16_t>() != 0xFFFF) {
            r.Take(2 + 2);
        }
        break;
    }
    case kRadioTracks:
        r.Take(14 * (20 + 8 * 4 + 40 * 4 + 15 * 4) + 28);
        break;
    case kUser3dMarkers:
        r.Take(5 * 0x1C);
        break;
    default:
        break;
    }
    return r.ok;
}

std::uint32_t ScriptPointer(int index) {
    return index < 0 ? 0 : kScriptsArrayAddress + static_cast<std::uint32_t>(index) * kRunningScriptSize;
}

}

const char* BlockName(int block) {
    static const char* const names[kBlockCount] = {
        "SIMPLE_VARIABLES", "SCRIPTS", "POOLS", "GARAGES", "GAMELOGIC", "PATHS", "PICKUPS", "PHONEINFO", "RESTART",
        "RADAR", "ZONES", "GANGS", "CAR GENERATORS", "PED GENERATORS", "AUDIO SCRIPT OBJECT", "PLAYERINFO", "STATS",
        "SET PIECES", "STREAMING", "PED TYPES", "TAGS", "IPLS", "SHOPPING", "GANGWARS", "STUNTJUMPS", "ENTRY EXITS",
        "RADIOTRACKS", "USER3DMARKERS"};
    return block >= 0 && block < kBlockCount ? names[block] : "UNKNOWN";
}

std::uint32_t CurrentVersionNumber() {
    return CheatKey("Apr 28 200510:28:55");
}

SaveWriter::SaveWriter() : buffer_(kWorkBufferSize + 1) {}

bool SaveWriter::SaveDataToWorkBuffer(const void* data, std::int32_t size) {
    if (size <= 0) {
        return true;
    }
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    if (workBufferPos + static_cast<std::uint32_t>(size) > kWorkBufferSize) {
        const std::int32_t first = static_cast<std::int32_t>(kWorkBufferSize - workBufferPos);
        if (!SaveDataToWorkBuffer(bytes, first) || !SaveWorkBuffer(false)) {
            return false;
        }
        bytes += first;
        size -= first;
        // The executable copies the rest without another test; a caller never passes more than
        // one buffer at a time.
        if (static_cast<std::uint32_t>(size) > kWorkBufferSize) {
            return false;
        }
    }
    std::memcpy(buffer_.data() + workBufferPos, bytes, static_cast<std::size_t>(size));
    workBufferPos += static_cast<std::uint32_t>(size);
    return true;
}

bool SaveWriter::SaveWorkBuffer(bool includeChecksum) {
    if (workBufferPos == 0) {
        return true;
    }
    for (std::uint32_t i = 0; i < workBufferPos; ++i) {
        checkSum += buffer_[i];
    }
    if (includeChecksum) {
        // With no room for the sum the executable flushes first, which adds the same bytes to
        // the sum a second time. GenericSave never gets here: its last buffer holds 49148 bytes.
        if (workBufferPos > kWorkBufferSize - 4) {
            SaveWorkBuffer(false);
        }
        Put<std::uint32_t>(buffer_.data(), workBufferPos, checkSum);
        workBufferPos += 4;
    }
    file.insert(file.end(), buffer_.begin(), buffer_.begin() + workBufferPos);
    filePos += workBufferPos;
    workBufferPos = 0;
    return true;
}

bool SaveWriter::Finish() {
    while (workBufferPos + filePos < kSizeOfOneGame) {
        const std::uint32_t left = kSizeOfOneGame - workBufferPos - filePos;
        if (workBufferPos + left < kWorkBufferSize) {
            workBufferPos += left;
            break;
        }
        // A whole buffer, with whatever the earlier buffers left behind the data.
        workBufferPos = kWorkBufferSize;
        if (!SaveWorkBuffer(false)) {
            return false;
        }
    }
    return SaveWorkBuffer(true);
}

SaveReader::SaveReader(std::span<const std::uint8_t> file) : file_(file), buffer_(kWorkBufferSize + 1) {}

bool SaveReader::LoadWorkBuffer() {
    std::uint32_t size = kWorkBufferSize;
    if (filePos + kWorkBufferSize > file_.size()) {
        size = static_cast<std::uint32_t>(file_.size()) - filePos;
        if (size == 0) {
            return false;
        }
    }
    if (size != ((size + 3) & ~3u)) {
        return false;
    }
    std::memcpy(buffer_.data(), file_.data() + filePos, size);
    filePos += size;
    workBufferSize = size;
    workBufferPos = 0;
    return true;
}

bool SaveReader::LoadDataFromWorkBuffer(void* data, std::int32_t size) {
    if (size <= 0) {
        return true;
    }
    auto* bytes = static_cast<std::uint8_t*>(data);
    if (workBufferPos + static_cast<std::uint32_t>(size) > workBufferSize) {
        // The split is at the end of a full buffer even when the last one is shorter; the
        // executable then recurses without end. Here a read past the last buffer fails.
        if (workBufferSize != kWorkBufferSize) {
            return false;
        }
        const std::int32_t first = static_cast<std::int32_t>(kWorkBufferSize - workBufferPos);
        if (!LoadDataFromWorkBuffer(bytes, first) || !LoadWorkBuffer()) {
            return false;
        }
        bytes += first;
        size -= first;
        if (static_cast<std::uint32_t>(size) > workBufferSize) {
            return false;
        }
    }
    std::memcpy(bytes, buffer_.data() + workBufferPos, static_cast<std::size_t>(size));
    workBufferPos += static_cast<std::uint32_t>(size);
    return true;
}

bool CheckDataNotCorrupt(std::span<const std::uint8_t> file) {
    SaveReader reader(file);
    std::uint32_t sum = 0;
    while (reader.LoadWorkBuffer()) {
        for (std::uint32_t i = 0; i < reader.workBufferSize; ++i) {
            sum += reader.Buffer()[i];
        }
    }
    // Before the first LoadWorkBuffer the size is a full buffer of nothing: an empty file.
    if (reader.filePos == 0 || reader.workBufferSize < 4) {
        return false;
    }
    const std::uint8_t* last = reader.Buffer().data() + reader.workBufferSize - 4;
    for (int i = 0; i < 4; ++i) {
        sum -= last[i];
    }
    return sum == Get<std::uint32_t>(last, 0);
}

void SimpleVariables::Read(const std::uint8_t* raw) {
    versionId = Get<std::uint32_t>(raw, 0x00);
    std::memcpy(saveName.data(), raw + 0x04, saveName.size());
    saveNameSize = static_cast<std::uint8_t>(saveName.size());
    missionPackGame = raw[0x68];
    currLevel = Get<std::int32_t>(raw, 0x6C);
    cameraPosition = {Get<float>(raw, 0x70), Get<float>(raw, 0x74), Get<float>(raw, 0x78)};
    millisecondsPerGameMinute = Get<std::uint32_t>(raw, 0x7C);
    lastClockTick = Get<std::uint32_t>(raw, 0x80);
    gameMonth = raw[0x84];
    gameMonthDay = raw[0x85];
    gameHours = raw[0x86];
    gameMinutes = raw[0x87];
    gameDayOfWeek = raw[0x88];
    storedGameMonth = raw[0x89];
    storedGameMonthDay = raw[0x8A];
    storedGameHours = raw[0x8B];
    storedGameMinutes = raw[0x8C];
    clockHasBeenStored = raw[0x8D];
    padMode = Get<std::int16_t>(raw, 0x8E);
    hasPlayerCheated = raw[0x90];
    timeInMilliseconds = Get<std::uint32_t>(raw, 0x94);
    timeScale = Get<float>(raw, 0x98);
    timeStep = Get<float>(raw, 0x9C);
    timeStepNonClipped = Get<float>(raw, 0xA0);
    frameCounter = Get<std::uint32_t>(raw, 0xA4);
    oldWeatherType = Get<std::int16_t>(raw, 0xA8);
    newWeatherType = Get<std::int16_t>(raw, 0xAA);
    forcedWeatherType = Get<std::int16_t>(raw, 0xAC);
    weatherInterpolation = Get<float>(raw, 0xB0);
    weatherTypeInList = Get<std::uint32_t>(raw, 0xB4);
    rain = Get<float>(raw, 0xB8);
    cameraCarZoom = Get<std::uint32_t>(raw, 0xBC);
    cameraPedZoom = Get<std::uint32_t>(raw, 0xC0);
    currArea = Get<std::int32_t>(raw, 0xC4);
    invertLook4Pad = raw[0xC8];
    extraColour = Get<std::int32_t>(raw, 0xCC);
    extraColourOn = raw[0xD0];
    extraColourInter = Get<float>(raw, 0xD4);
    extraColourWeatherType = Get<std::int32_t>(raw, 0xD8);
    waterConfiguration = Get<std::uint32_t>(raw, 0xDC);
    laRiots = raw[0xE0];
    laRiotsNoPoliceCars = raw[0xE1];
    maximumWantedLevel = Get<std::uint32_t>(raw, 0xE4);
    maximumChaosLevel = Get<std::uint32_t>(raw, 0xE8);
    frenchGame = raw[0xEC];
    germanGame = raw[0xED];
    nastyGame = raw[0xEE];
    cineyCamMessageDisplayed = raw[0x11C];
    std::memcpy(&systemTime, raw + 0x11E, sizeof(SystemTime));
    targetBlipIndex = Get<std::int32_t>(raw, 0x130);
    hasDisplayedPlayerQuitEnterCarHelpText = raw[0x134];
    allTaxisHaveNitro = raw[0x135];
    prostitutesPayYou = raw[0x136];
}

void SimpleVariables::Write(std::uint8_t* raw) const {
    Put(raw, 0x00, versionId);
    std::memcpy(raw + 0x04, saveName.data(), std::min<std::size_t>(saveNameSize, saveName.size()));
    raw[0x68] = missionPackGame;
    Put(raw, 0x6C, currLevel);
    Put(raw, 0x70, cameraPosition.x);
    Put(raw, 0x74, cameraPosition.y);
    Put(raw, 0x78, cameraPosition.z);
    Put(raw, 0x7C, millisecondsPerGameMinute);
    Put(raw, 0x80, lastClockTick);
    raw[0x84] = gameMonth;
    raw[0x85] = gameMonthDay;
    raw[0x86] = gameHours;
    raw[0x87] = gameMinutes;
    raw[0x88] = gameDayOfWeek;
    raw[0x89] = storedGameMonth;
    raw[0x8A] = storedGameMonthDay;
    raw[0x8B] = storedGameHours;
    raw[0x8C] = storedGameMinutes;
    raw[0x8D] = clockHasBeenStored;
    Put(raw, 0x8E, padMode);
    raw[0x90] = hasPlayerCheated;
    Put(raw, 0x94, timeInMilliseconds);
    Put(raw, 0x98, timeScale);
    Put(raw, 0x9C, timeStep);
    Put(raw, 0xA0, timeStepNonClipped);
    Put(raw, 0xA4, frameCounter);
    Put(raw, 0xA8, oldWeatherType);
    Put(raw, 0xAA, newWeatherType);
    Put(raw, 0xAC, forcedWeatherType);
    Put(raw, 0xB0, weatherInterpolation);
    Put(raw, 0xB4, weatherTypeInList);
    Put(raw, 0xB8, rain);
    Put(raw, 0xBC, cameraCarZoom);
    Put(raw, 0xC0, cameraPedZoom);
    Put(raw, 0xC4, currArea);
    raw[0xC8] = invertLook4Pad;
    Put(raw, 0xCC, extraColour);
    raw[0xD0] = extraColourOn;
    Put(raw, 0xD4, extraColourInter);
    Put(raw, 0xD8, extraColourWeatherType);
    Put(raw, 0xDC, waterConfiguration);
    raw[0xE0] = laRiots;
    raw[0xE1] = laRiotsNoPoliceCars;
    Put(raw, 0xE4, maximumWantedLevel);
    Put(raw, 0xE8, maximumChaosLevel);
    raw[0xEC] = frenchGame;
    raw[0xED] = germanGame;
    raw[0xEE] = nastyGame;
    raw[0x11C] = cineyCamMessageDisplayed;
    std::memcpy(raw + 0x11E, &systemTime, sizeof(SystemTime));
    Put(raw, 0x130, targetBlipIndex);
    raw[0x134] = hasDisplayedPlayerQuitEnterCarHelpText;
    raw[0x135] = allTaxisHaveNitro;
    raw[0x136] = prostitutesPayYou;
}

void SimpleVariables::ApplyExtractRules() {
    clockHasBeenStored = clockHasBeenStored != 0;
    if (timeInMilliseconds > 0xF6C36300u) {
        timeInMilliseconds = 1;
        lastClockTick = 1;
    }
}

void SimpleVariables::SetSaveName(std::string_view text) {
    // GxtStringCopy of the text and a NUL at its length; then, for more than 22 characters,
    // the converted "...'" (three dots and a NUL arrive) from the nineteenth and a NUL at the
    // twenty-fourth. The characters after those stay in the buffer.
    const std::size_t length = std::min<std::size_t>(text.size(), saveName.size() - 1);
    std::memcpy(saveName.data(), text.data(), length);
    saveName[length] = 0;
    if (length > 0x16) {
        std::memcpy(saveName.data() + 0x12, "...", 4);
        saveName[0x17] = 0;
    }
    saveNameSize = static_cast<std::uint8_t>(length + 1);
}

std::string SimpleVariables::SaveName() const {
    return std::string(saveName.data(), strnlen(saveName.data(), saveName.size()));
}

void PlayerPedSave::Read(const std::uint8_t* raw) {
    poolRef = Get<std::int32_t>(raw, 0);
    modelIndex = Get<std::int32_t>(raw, 4);
    pedType = Get<std::int32_t>(raw, 8);
    const std::uint8_t* ped = raw + 16;
    position = {Get<float>(ped, 0), Get<float>(ped, 4), Get<float>(ped, 8)};
    health = Get<float>(ped, 0x0C);
    armour = Get<float>(ped, 0x10);
    for (std::size_t i = 0; i < weapons.size(); ++i) {
        const std::uint8_t* weapon = ped + 0x14 + 0x1C * i;
        weapons[i] = {Get<std::int32_t>(weapon, 0), Get<std::uint32_t>(weapon, 4), Get<std::uint32_t>(weapon, 8),
                      Get<std::uint32_t>(weapon, 0xC), Get<std::uint32_t>(weapon, 0x10), weapon[0x14], weapon[0x15],
                      Get<std::uint32_t>(weapon, 0x18)};
    }
    createdBy = ped[0x180];
    activeWeaponSlot = static_cast<std::int8_t>(ped[0x181]);
    areaCode = ped[0x182];
    entryExitIndex = Get<std::int32_t>(ped, 0x184);
    fightingStyle = ped[0x188];
    allowedAttackMoves = ped[0x189];
    const std::uint8_t* player = raw + 16 + 0x18C + 4;
    chaosLevel = Get<std::uint32_t>(player, 0);
    wantedLevel = player[4];
    std::memcpy(clothes.modelKeys.data(), player + 8, 40);
    std::memcpy(clothes.textureKeys.data(), player + 48, 72);
    clothes.fatStat = Get<float>(player, 0x78);
    clothes.muscleStat = Get<float>(player, 0x7C);
    chosenWeapon = static_cast<std::int8_t>(player[0x80]);
}

void PlayerPedSave::Write(std::uint8_t* raw) const {
    Put(raw, 0, poolRef);
    Put(raw, 4, modelIndex);
    Put(raw, 8, pedType);
    Put<std::uint32_t>(raw, 12, 0x18C);
    std::uint8_t* ped = raw + 16;
    Put(ped, 0, position.x);
    Put(ped, 4, position.y);
    Put(ped, 8, position.z);
    Put(ped, 0x0C, health);
    Put(ped, 0x10, armour);
    for (std::size_t i = 0; i < weapons.size(); ++i) {
        std::uint8_t* weapon = ped + 0x14 + 0x1C * i;
        Put(weapon, 0, weapons[i].type);
        Put(weapon, 4, weapons[i].state);
        Put(weapon, 8, weapons[i].ammoInClip);
        Put(weapon, 0xC, weapons[i].totalAmmo);
        Put(weapon, 0x10, weapons[i].timeForNextShot);
        weapon[0x14] = weapons[i].firstPerson;
        weapon[0x15] = weapons[i].dontPlaceInHand;
        Put(weapon, 0x18, weapons[i].fxSystem);
    }
    ped[0x180] = createdBy;
    ped[0x181] = static_cast<std::uint8_t>(activeWeaponSlot);
    ped[0x182] = areaCode;
    Put(ped, 0x184, entryExitIndex);
    ped[0x188] = fightingStyle;
    ped[0x189] = allowedAttackMoves;
    Put<std::uint32_t>(raw, 16 + 0x18C, 0x84);
    std::uint8_t* player = raw + 16 + 0x18C + 4;
    Put(player, 0, chaosLevel);
    player[4] = wantedLevel;
    std::memcpy(player + 8, clothes.modelKeys.data(), 40);
    std::memcpy(player + 48, clothes.textureKeys.data(), 72);
    Put(player, 0x78, clothes.fatStat);
    Put(player, 0x7C, clothes.muscleStat);
    player[0x80] = static_cast<std::uint8_t>(chosenWeapon);
}

void PlayerInfoSave::Read(const std::uint8_t* raw) {
    money = Get<std::int32_t>(raw, 0x00);
    carDensityForCurrentZone = Get<std::uint16_t>(raw, 0x04);
    playerState = raw[0x06];
    roadDensityAroundPlayer = Get<float>(raw, 0x08);
    displayMoney = Get<std::int32_t>(raw, 0x0C);
    numHoursDidntEat = raw[0x10];
    collectablesPickedUp = Get<std::uint32_t>(raw, 0x14);
    totalNumCollectables = Get<std::uint32_t>(raw, 0x18);
    doesNotGetTired = raw[0x1C];
    fastReload = raw[0x1D];
    fireProof = raw[0x1E];
    maxHealth = raw[0x1F];
    maxArmour = raw[0x20];
    getOutOfJailFree = raw[0x21];
    freeHealthCare = raw[0x22];
    canDoDriveBy = raw[0x23];
    bustedAudioStatus = raw[0x24];
    lastBustMessageNumber = Get<std::uint16_t>(raw, 0x26);
}

void PlayerInfoSave::Write(std::uint8_t* raw) const {
    Put(raw, 0x00, money);
    Put(raw, 0x04, carDensityForCurrentZone);
    raw[0x06] = playerState;
    Put(raw, 0x08, roadDensityAroundPlayer);
    Put(raw, 0x0C, displayMoney);
    raw[0x10] = numHoursDidntEat;
    Put(raw, 0x14, collectablesPickedUp);
    Put(raw, 0x18, totalNumCollectables);
    raw[0x1C] = doesNotGetTired;
    raw[0x1D] = fastReload;
    raw[0x1E] = fireProof;
    raw[0x1F] = maxHealth;
    raw[0x20] = maxArmour;
    raw[0x21] = getOutOfJailFree;
    raw[0x22] = freeHealthCare;
    raw[0x23] = canDoDriveBy;
    raw[0x24] = bustedAudioStatus;
    Put(raw, 0x26, lastBustMessageNumber);
}

SaveGame::SaveGame() {
    for (int block = 0; block < kBlockCount; ++block) {
        blocks[block] = NewGameBlock(block);
    }
}

bool SaveGame::Parse(std::span<const std::uint8_t> file, std::string* error) {
    const auto fail = [error](std::string text) {
        if (error) {
            *error = std::move(text);
        }
        return false;
    };
    SaveReader reader(file);
    std::array<std::vector<std::uint8_t>, kBlockCount> read;
    for (int block = 0; block < kBlockCount; ++block) {
        char tag[5];
        if (!reader.LoadDataFromWorkBuffer(tag, 5)) {
            return fail(std::string("the file ends before block ") + BlockName(block));
        }
        if (std::memcmp(tag, kBlockTag, 5) != 0) {
            // ReportError names the block before the missing tag.
            return fail(std::string("Loading error: ") + BlockName(block > 0 ? block - 1 : 0));
        }
        if (!ReadBlock(block, reader, read[block])) {
            return fail(std::string("Loading error: ") + BlockName(block));
        }
        if (block == kSimpleVariables && Get<std::uint32_t>(read[block].data(), 0) != CurrentVersionNumber()) {
            return fail("the save was made by another version of the game");
        }
    }
    blocks = std::move(read);
    return true;
}

std::vector<std::uint8_t> SaveGame::Write() const {
    SaveWriter writer;
    for (const auto& block : blocks) {
        writer.SaveDataToWorkBuffer(kBlockTag, 5);
        for (std::size_t at = 0; at < block.size(); at += kWorkBufferSize) {
            const std::size_t part = std::min<std::size_t>(block.size() - at, kWorkBufferSize);
            writer.SaveDataToWorkBuffer(block.data() + at, static_cast<std::int32_t>(part));
        }
    }
    writer.Finish();
    return std::move(writer.file);
}

SimpleVariables SaveGame::GetSimpleVariables() const {
    SimpleVariables variables;
    if (blocks[kSimpleVariables].size() >= SimpleVariables::kSize) {
        variables.Read(blocks[kSimpleVariables].data());
    }
    return variables;
}

void SaveGame::SetSimpleVariables(const SimpleVariables& variables) {
    blocks[kSimpleVariables].resize(SimpleVariables::kSize);
    variables.Write(blocks[kSimpleVariables].data());
}

bool SaveGame::GetPlayerPed(PlayerPedSave& ped) const {
    const auto& block = blocks[kPools];
    if (block.size() < 4 + PlayerPedSave::kSize || Get<std::int32_t>(block.data(), 0) < 1) {
        return false;
    }
    ped.Read(block.data() + 4);
    return true;
}

void SaveGame::SetPlayerPed(const PlayerPedSave& ped) {
    auto& block = blocks[kPools];
    const std::int32_t count = block.size() >= 4 ? Get<std::int32_t>(block.data(), 0) : 0;
    const std::size_t pedsEnd = 4 + static_cast<std::size_t>(std::max(count, 0)) * PlayerPedSave::kSize;
    std::vector<std::uint8_t> out;
    Append<std::int32_t>(out, 1);
    out.resize(4 + PlayerPedSave::kSize);
    if (count >= 1 && block.size() >= 4 + PlayerPedSave::kSize) {
        std::memcpy(out.data() + 4, block.data() + 4, PlayerPedSave::kSize);
    }
    ped.Write(out.data() + 4);
    if (pedsEnd < block.size()) {
        out.insert(out.end(), block.begin() + pedsEnd, block.end());
    } else {
        Append<std::int32_t>(out, 0);
    }
    block = std::move(out);
}

void ObjectSave::Extract(const std::uint8_t* s) {
    // DecompressIntoFullMatrix (0x59B9F0): FILD of the int8, FMUL by the float 1/127 (0x859BCC),
    // FSTP to float. The product of a 7-bit integer and a 24-bit mantissa is exact in x87, so
    // one float multiply rounds the same. Up is right x forward; Reorthogonalise overwrites it.
    constexpr float kScale = std::bit_cast<float>(0x3C010204u);
    const auto axis = [&](std::size_t at) {
        return Vector3{static_cast<float>(static_cast<std::int8_t>(s[at])) * kScale,
                       static_cast<float>(static_cast<std::int8_t>(s[at + 1])) * kScale,
                       static_cast<float>(static_cast<std::int8_t>(s[at + 2])) * kScale};
    };
    matrix.right = axis(0x0C);
    matrix.forward = axis(0x0F);
    const Vector3 r = matrix.right, f = matrix.forward;
    matrix.up = {r.y * f.z - r.z * f.y, r.z * f.x - r.x * f.z, r.x * f.y - r.y * f.x};
    matrix.position = {Get<float>(s, 0), Get<float>(s, 4), Get<float>(s, 8)};
    Reorthogonalise(matrix);
    field13D = s[0x18];
    field13E = Get<std::uint16_t>(s, 0x1A);
    field150 = Get<std::uint32_t>(s, 0x1C);
    entityFlags = Get<std::uint32_t>(s, 0x20);
    field140 = Get<std::uint32_t>(s, 0x28);
    objectType = s[0x2C];
    field144 = s[0x2D];
    field145 = s[0x2E];
    objectFlags = s[0x2F];
}

std::uint32_t ObjectSave::ApplyObjectFlags(std::uint32_t flags) const {
    // 0x5D2278..: each of the seven bits sets or clears its own bit of the flag word.
    constexpr std::uint32_t kBits[7] = {0x4u, 0x2000u, 0x40000u, 0x80000u, 0x100000u, 0x200000u, 0x800000u};
    for (int i = 0; i < 7; ++i) {
        flags = (objectFlags & (1u << i)) != 0 ? (flags | kBits[i]) : (flags & ~kBits[i]);
    }
    return flags;
}

std::vector<ObjectSave> SaveGame::GetObjects() const {
    std::vector<ObjectSave> objects;
    const auto& block = blocks[kPools];
    if (block.size() < 4) {
        return objects;
    }
    const std::int32_t peds = Get<std::int32_t>(block.data(), 0);
    std::size_t at = 4 + static_cast<std::size_t>(std::max(peds, 0)) * PlayerPedSave::kSize;
    if (at + 4 > block.size()) {
        return objects;
    }
    const std::int32_t count = Get<std::int32_t>(block.data(), at);
    at += 4;
    for (std::int32_t i = 0; i < count && at + ObjectSave::kSize <= block.size(); ++i, at += ObjectSave::kSize) {
        ObjectSave object;
        object.reference = Get<std::int32_t>(block.data(), at);
        object.model = Get<std::int32_t>(block.data(), at + 4);
        object.Extract(block.data() + at + 12);
        objects.push_back(object);
    }
    return objects;
}

PlayerInfoSave SaveGame::GetPlayerInfo() const {
    PlayerInfoSave info;
    if (blocks[kPlayerInfo].size() >= 4 + PlayerInfoSave::kSize) {
        info.Read(blocks[kPlayerInfo].data() + 4);
    }
    return info;
}

void SaveGame::SetPlayerInfo(const PlayerInfoSave& info) {
    auto& block = blocks[kPlayerInfo];
    block.resize(4 + PlayerInfoSave::kSize);
    Put<std::uint32_t>(block.data(), 0, PlayerInfoSave::kSize);
    info.Write(block.data() + 4);
}

void SaveGame::SaveScripts(const scm::ScriptVm& vm) {
    auto& block = blocks[kScripts];
    // What the VM does not keep comes from the block as it is.
    std::vector<std::uint8_t> rest = NewGameBlock(kScripts);
    rest.erase(rest.begin(), rest.begin() + 4);
    if (block.size() >= 4) {
        const std::size_t globals = Get<std::uint32_t>(block.data(), 0);
        if (block.size() >= 4 + globals + kScriptsOffset) {
            std::memcpy(rest.data(), block.data() + 4 + globals, kScriptCountOffset);
        }
    }
    // The size of the globals is the target of main.scm's first jump (ScriptSpace + 3).
    const std::uint32_t size = std::min<std::uint32_t>(Get<std::uint32_t>(vm.scriptSpace.data(), 3), scm::kScriptSpaceSize);
    Put<std::int32_t>(rest.data(), kOnAMissionOffset, vm.onAMissionFlag);
    Put<std::uint32_t>(rest.data(), kSizesOffset, vm.mainScriptSize);
    Put<std::uint32_t>(rest.data(), kSizesOffset + 4, vm.largestMissionScriptSize);
    Put<std::uint16_t>(rest.data(), kSizesOffset + 8, vm.numberOfMissionScripts);
    Put<std::uint16_t>(rest.data(), kSizesOffset + 10, vm.numberOfExclusiveMissionScripts);
    Put<std::uint32_t>(rest.data(), kSizesOffset + 12, vm.largestNumberOfMissionScriptLocalVariables);

    std::vector<std::uint8_t> out;
    Append(out, size);
    AppendBytes(out, vm.scriptSpace.data(), size);
    AppendBytes(out, rest.data(), kScriptCountOffset);

    // Scripts that are not external and not a brain, from the end of the active list to its
    // head, so that loading them in file order rebuilds the list.
    const auto saved = [](const scm::RunningScript& s) { return !s.isExternal && s.externalType == -1; };
    std::uint32_t count = 0;
    int last = -1;
    for (int i = vm.activeScripts; i >= 0; i = vm.scripts[i].next) {
        count += saved(vm.scripts[i]);
        last = i;
    }
    Append(out, count);
    for (int i = last; i >= 0; i = vm.scripts[i].prev) {
        const scm::RunningScript& s = vm.scripts[i];
        if (!saved(s)) {
            continue;
        }
        Append<std::uint16_t>(out, static_cast<std::uint16_t>(i));
        std::array<std::uint8_t, kRunningScriptSize> raw{};
        Put(raw.data(), 0x00, ScriptPointer(s.next));
        Put(raw.data(), 0x04, ScriptPointer(s.prev));
        std::memcpy(raw.data() + 0x08, s.name.data(), 8);
        Put<std::uint32_t>(raw.data(), 0x10, s.baseIp ? kScriptSpaceAddress + s.baseIp : 0);
        Put<std::uint32_t>(raw.data(), 0x14, kScriptSpaceAddress + s.ip);
        for (int k = 0; k < scm::kMaxStackDepth; ++k) {
            Put<std::uint32_t>(raw.data(), 0x18 + 4 * k, s.ipStack[k] ? kScriptSpaceAddress + s.ipStack[k] : 0);
        }
        Put(raw.data(), 0x38, s.stackDepth);
        std::memcpy(raw.data() + 0x3C, s.locals.data(), sizeof(s.locals));
        raw[0xC4] = s.isActive;
        raw[0xC5] = s.condResult;
        raw[0xC6] = s.usesMissionCleanup;
        raw[0xC7] = s.isExternal;
        raw[0xC8] = s.isTextBlockOverride;
        raw[0xC9] = static_cast<std::uint8_t>(s.externalType);
        Put(raw.data(), 0xCC, s.wakeTime);
        Put(raw.data(), 0xD0, s.andOrState);
        raw[0xD2] = s.notFlag;
        raw[0xD3] = s.isDeathArrestCheckEnabled;
        raw[0xD4] = s.doneDeathArrest;
        Put(raw.data(), 0xD8, s.sceneSkipIp);
        raw[0xDC] = s.isMission;
        AppendBytes(out, raw.data(), raw.size());
        Append<std::uint32_t>(out, s.ip);
        for (int k = 0; k < scm::kMaxStackDepth; ++k) {
            Append<std::uint32_t>(out, s.ipStack[k]);
        }
    }
    block = std::move(out);
}

bool SaveGame::LoadScripts(scm::ScriptVm& vm, std::string* error) const {
    const auto fail = [error](const char* text) {
        if (error) {
            *error = text;
        }
        return false;
    };
    const auto& block = blocks[kScripts];
    if (block.size() < 4) {
        return fail("the scripts block is empty");
    }
    const std::uint32_t size = Get<std::uint32_t>(block.data(), 0);
    if (size > scm::kScriptSpaceSize || block.size() < 4 + static_cast<std::size_t>(size) + kScriptsOffset) {
        return fail("the scripts block is short or its globals do not fit script space");
    }
    // CTheScripts::Init reads main.scm again. The streamed scripts belong to the streaming
    // system in the executable; here the VM holds them, so they are kept across Init.
    auto streamed = std::move(vm.streamedScripts);
    const std::vector<std::uint8_t> main = vm.MainScm();
    if (!vm.Init(main)) {
        return fail("main.scm is not loaded");
    }
    if (streamed.size() == vm.streamedScripts.size()) {
        vm.streamedScripts = std::move(streamed);
    }
    std::memcpy(vm.scriptSpace.data(), block.data() + 4, size);
    const std::uint8_t* rest = block.data() + 4 + size;
    vm.onAMissionFlag = Get<std::int32_t>(rest, kOnAMissionOffset);
    // The five sizes after the flags are read and dropped: Init has set them from main.scm.
    const std::uint32_t count = Get<std::uint32_t>(rest, kScriptCountOffset);
    if (block.size() < 4 + static_cast<std::size_t>(size) + kScriptsOffset + static_cast<std::size_t>(count) * kSavedScriptSize) {
        return fail("the scripts block ends inside its scripts");
    }
    const std::uint8_t* at = rest + kScriptsOffset;
    for (std::uint32_t n = 0; n < count; ++n, at += kSavedScriptSize) {
        scm::RunningScript* s = vm.StartNewScriptAt(0, Get<std::uint16_t>(at, 0));
        if (!s) {
            // The executable reads the image through the null pointer it gets here.
            return fail("a saved script names a slot that is not idle");
        }
        const std::uint8_t* raw = at + 2;
        const auto offset = [](std::uint32_t pointer) {
            return pointer >= kScriptSpaceAddress && pointer - kScriptSpaceAddress < scm::kScriptSpaceSize
                       ? pointer - kScriptSpaceAddress : 0u;
        };
        // The list links are the ones StartNewScript just made; the rest is the image.
        std::memcpy(s->name.data(), raw + 0x08, 8);
        s->baseIp = offset(Get<std::uint32_t>(raw, 0x10));
        s->stackDepth = Get<std::uint16_t>(raw, 0x38);
        std::memcpy(s->locals.data(), raw + 0x3C, sizeof(s->locals));
        s->isActive = raw[0xC4] != 0;
        s->condResult = raw[0xC5] != 0;
        s->usesMissionCleanup = raw[0xC6] != 0;
        s->isExternal = raw[0xC7] != 0;
        s->isTextBlockOverride = raw[0xC8] != 0;
        s->externalType = static_cast<std::int8_t>(raw[0xC9]);
        s->wakeTime = Get<std::uint32_t>(raw, 0xCC);
        s->andOrState = Get<std::uint16_t>(raw, 0xD0);
        s->notFlag = raw[0xD2] != 0;
        s->isDeathArrestCheckEnabled = raw[0xD3] != 0;
        s->doneDeathArrest = raw[0xD4] != 0;
        s->sceneSkipIp = Get<std::int32_t>(raw, 0xD8);
        s->isMission = raw[0xDC] != 0;
        s->ip = Get<std::uint32_t>(raw, kRunningScriptSize);
        for (int k = 0; k < scm::kMaxStackDepth; ++k) {
            s->ipStack[k] = Get<std::uint32_t>(raw, kRunningScriptSize + 4 + 4 * k);
        }
    }
    return true;
}

void SaveGame::SavePickups(const Pickups& pickups) {
    auto& block = blocks[kPickups];
    block.resize(Pickups::kCount * kPickupSize + kPickupsTail);
    for (int i = 0; i < Pickups::kCount; ++i) {
        const Pickup& pickup = pickups.pickups[i];
        std::uint8_t* raw = block.data() + i * kPickupSize;
        Put(raw, 0x00, pickup.revenueValue);
        // m_pObject: DoGameSpecificStuffBeforeSave has removed the objects (RemovePickupObjects).
        Put<std::uint32_t>(raw, 0x04, 0);
        Put(raw, 0x08, pickup.ammo);
        Put(raw, 0x0C, pickup.regenerationTime);
        std::memcpy(raw + 0x10, pickup.pos.data(), 6);
        Put(raw, 0x16, pickup.moneyPerDay);
        Put(raw, 0x18, pickup.model);
        Put(raw, 0x1A, pickup.referenceIndex);
        raw[0x1C] = pickup.type;
        raw[0x1D] = pickup.flags;
    }
    std::uint8_t* tail = block.data() + Pickups::kCount * kPickupSize;
    Put(tail, 0, pickups.collectedIndex);
    tail[2] = pickups.displayHelpMessage;
    std::memcpy(tail + 3, pickups.collected.data(), 4 * Pickups::kCollectedCount);
}

void SaveGame::LoadPickups(Pickups& pickups) const {
    const auto& block = blocks[kPickups];
    if (block.size() < Pickups::kCount * kPickupSize + kPickupsTail) {
        return;
    }
    for (int i = 0; i < Pickups::kCount; ++i) {
        Pickup& pickup = pickups.pickups[i];
        const std::uint8_t* raw = block.data() + i * kPickupSize;
        pickup.revenueValue = Get<float>(raw, 0x00);
        pickup.ammo = Get<std::uint32_t>(raw, 0x08);
        pickup.regenerationTime = Get<std::uint32_t>(raw, 0x0C);
        std::memcpy(pickup.pos.data(), raw + 0x10, 6);
        pickup.moneyPerDay = Get<std::uint16_t>(raw, 0x16);
        pickup.model = Get<std::int16_t>(raw, 0x18);
        pickup.referenceIndex = Get<std::uint16_t>(raw, 0x1A);
        pickup.type = raw[0x1C];
        pickup.flags = raw[0x1D];
        // A saved object pointer is stale: the pickup has no object and its flag 8 goes.
        if (pickup.type != 0 && Get<std::uint32_t>(raw, 0x04) != 0) {
            pickup.flags &= 0xF7;
        }
        pickups.objects[i] = PickupObject{};
    }
    const std::uint8_t* tail = block.data() + Pickups::kCount * kPickupSize;
    pickups.collectedIndex = Get<std::uint16_t>(tail, 0);
    pickups.displayHelpMessage = tail[2];
    std::memcpy(pickups.collected.data(), tail + 3, 4 * Pickups::kCollectedCount);
}

int PassTime(GameClock& clock, Pickups& pickups, std::uint32_t minutes, std::uint32_t now) {
    std::uint32_t hours = clock.State().hours;
    std::uint32_t minute = clock.State().minutes + minutes;
    std::uint32_t weekday = clock.State().weekday;
    int days = 0;
    if (minute >= 60) {
        hours += minute / 60;
        minute %= 60;
        if (hours >= 24) {
            days = static_cast<int>(hours / 24);
            hours %= 24;
            for (int day = 0; day < days; ++day) {
                if (++weekday > 7) {
                    weekday = 1;
                }
            }
        }
    }
    clock.SetTime(static_cast<std::uint8_t>(hours), static_cast<std::uint8_t>(minute), static_cast<std::uint8_t>(weekday), now);
    pickups.PassTime(minutes * 1000);
    return days;
}

SlotInfo ReadSlotInfo(std::span<const std::uint8_t> file) {
    SlotInfo info;
    static constexpr char kNotValid[] = "THIS FILE IS NOT VALID YET"; // 0x8D2BE4
    if (file.size() < 5 + SimpleVariables::kSize ||
        std::memcmp(file.data() + 5 + 4, kNotValid, sizeof(kNotValid) - 1) == 0) {
        return info;
    }
    if (!CheckDataNotCorrupt(file)) {
        info.state = SlotInfo::State::Corrupt;
        return info;
    }
    SimpleVariables variables;
    variables.Read(file.data() + 5);
    info.state = SlotInfo::State::Valid;
    // The slot keeps 48 bytes of the name and ends them at the twenty-fifth.
    info.name = variables.SaveName().substr(0, 24);
    info.time = variables.systemTime;
    return info;
}

std::string SlotFileName(int slot) {
    return "GTASAsf" + std::to_string(slot + 1) + ".b";
}

std::string SlotDate(const SystemTime& time, std::string_view month) {
    char text[96];
    std::snprintf(text, sizeof(text), "%02d %.*s %04d %02d:%02d:%02d", time.day, static_cast<int>(month.size()), month.data(),
                  time.year, time.hour, time.minute, time.second);
    return text;
}

void SaveGame::SaveStats(sa::Stats& stats) { blocks[kStats]=stats.Save(); }
bool SaveGame::LoadStats(sa::Stats& stats) const { return stats.Load(blocks[kStats]); }
void SaveGame::SaveShopping(const sa::Shopping& shopping) { blocks[kShopping] = shopping.Save(); }
bool SaveGame::LoadShopping(sa::Shopping& shopping) const {
    const std::vector<std::uint8_t>& block = blocks[kShopping];
    return shopping.Load(block.data(), block.size()) == block.size();
}


// The loaders return the bytes they used; a block the loader reads only in part is still one
// the executable would load (the rest is what the next block's walk starts from there), but the
// port cuts blocks by the file's own counts, so the whole block is expected.
void SaveGame::SaveRestart(const sa::Restart& restart) { blocks[kRestart] = restart.Save(); }
bool SaveGame::LoadRestart(sa::Restart& restart) const {
    const std::vector<std::uint8_t>& block = blocks[kRestart];
    return restart.Load(block.data(), block.size()) == block.size();
}
void SaveGame::SaveGameLogic(const sa::GameLogic& logic) { blocks[kGameLogic] = logic.Save(); }
bool SaveGame::LoadGameLogic(sa::GameLogic& logic) const {
    const std::vector<std::uint8_t>& block = blocks[kGameLogic];
    return logic.Load(block.data(), block.size()) == block.size();
}
void SaveGame::SaveGangWars(const sa::GangWars& gangWars, const sa::TheZones& zones) {
    blocks[kGangWars] = gangWars.Save(static_cast<std::int32_t>(zones.ZoneInfos().size()),
                                      static_cast<std::int32_t>(zones.NavigationZones().size()));
}
bool SaveGame::LoadGangWars(sa::GangWars& gangWars) const {
    const std::vector<std::uint8_t>& block = blocks[kGangWars];
    return gangWars.Load(block.data(), block.size()) == block.size();
}
void SaveGame::SaveGangs(const sa::Gangs& gangs) { blocks[kGangs] = gangs.Save(); }
bool SaveGame::LoadGangs(sa::Gangs& gangs) const {
    const std::vector<std::uint8_t>& block = blocks[kGangs];
    return gangs.Load(block.data(), block.size()) == block.size();
}
void SaveGame::SavePedTypes(const sa::PedTypes& types) { blocks[kPedTypes] = types.Save(); }
bool SaveGame::LoadPedTypes(sa::PedTypes& types) const {
    const std::vector<std::uint8_t>& block = blocks[kPedTypes];
    return types.Load(block.data(), block.size()) == block.size();
}
void SaveGame::SaveGarages(sa::garages::Garages& garages, sa::garages::GarageWorld* world) {
    if (world) {
        garages.CloseHideOutGaragesBeforeSave(*world);
    }
    blocks[kGarages] = garages.Save();
}
bool SaveGame::LoadGarages(sa::garages::Garages& garages, sa::garages::GarageWorld* world) const {
    return garages.Load(blocks[kGarages], world);
}
void SaveGame::SaveCarGenerators(const sa::CarGenerators& generators) { blocks[kCarGenerators] = generators.Save(); }
bool SaveGame::LoadCarGenerators(sa::CarGenerators& generators) const {
    const std::vector<std::uint8_t>& block = blocks[kCarGenerators];
    return generators.Load(block.data(), block.size()) == block.size();
}
void SaveGame::SaveRadioTracks(const sa::AudioRadioTrackManager& radio) { blocks[kRadioTracks] = radio.Save(); }
bool SaveGame::LoadRadioTracks(sa::AudioRadioTrackManager& radio) const {
    const std::vector<std::uint8_t>& block = blocks[kRadioTracks];
    return radio.Load(block.data(), block.size()) == block.size();
}
void SaveGame::SaveStuntJumps(const sa::StuntJumps& jumps) { blocks[kStuntJumps] = jumps.Save(); }
bool SaveGame::LoadStuntJumps(sa::StuntJumps& jumps) const {
    const std::vector<std::uint8_t>& block = blocks[kStuntJumps];
    return jumps.Load(block.data(), block.size()) == block.size();
}
void SaveGame::SaveUser3dMarkers(const sa::User3dMarkers& markers) { blocks[kUser3dMarkers] = markers.Save(); }
bool SaveGame::LoadUser3dMarkers(sa::User3dMarkers& markers) const {
    const std::vector<std::uint8_t>& block = blocks[kUser3dMarkers];
    return markers.Load(block.data(), block.size()) == block.size();
}
void SaveGame::SaveZones(const sa::TheZones& zones) { blocks[kZones] = zones.Save(); }
bool SaveGame::LoadZones(sa::TheZones& zones) const {
    const std::vector<std::uint8_t>& block = blocks[kZones];
    return zones.Load(block.data(), block.size()) == block.size();
}
void SaveGame::SaveTags(const sa::TagManager& tags) { blocks[kTags] = tags.Save(); }
bool SaveGame::LoadTags(sa::TagManager& tags) const {
    // The map's tag count is read, not the file's (CTagManager::Load); a file of another map
    // holds a different number of alphas.
    const std::vector<std::uint8_t>& block = blocks[kTags];
    return tags.Load(block.data(), block.size()) != 0;
}
void SaveGame::SaveEntryExits(const sa::EntryExitManager& entryExits) { blocks[kEntryExits] = entryExits.Save(); }
bool SaveGame::LoadEntryExits(sa::EntryExitManager& entryExits) const {
    const std::vector<std::uint8_t>& block = blocks[kEntryExits];
    return entryExits.Load(block.data(), block.size()) == block.size();
}

}
