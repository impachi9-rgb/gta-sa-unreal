#include "SaveGame.h"
#include "PathFind.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// Saved games (docs/notes/savegame.ru.md): the work buffer, padding and checksum, the block
// walk and the blocks the port writes from its own state, against expectations read from the
// gta_sa.exe 1.0 US disassembly and, with a fixture of tools/prepare_save_oracle.py as the
// argument, against the executable itself.
namespace {

using Bytes = std::vector<std::uint8_t>;
using namespace sa;
using namespace sa::save;

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (failures < 40) {
            std::cerr << "FAILED: " << what << '\n';
        }
        ++failures;
    }
}

Bytes FromHex(const std::string& text) {
    Bytes out;
    if (text == "-") {
        return out;
    }
    out.reserve(text.size() / 2);
    const auto nibble = [](char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; };
    for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
        out.push_back(static_cast<std::uint8_t>(nibble(text[i]) << 4 | nibble(text[i + 1])));
    }
    return out;
}

// A cursor over one of the oracle's packed records.
struct Cursor {
    const Bytes& data;
    std::size_t at{};
    template <typename T>
    T Take() {
        T value{};
        if (at + sizeof(T) <= data.size()) {
            std::memcpy(&value, data.data() + at, sizeof(T));
        }
        at += sizeof(T);
        return value;
    }
    void Copy(void* out, std::size_t size) {
        if (at + size <= data.size()) {
            std::memcpy(out, data.data() + at, size);
        }
        at += size;
    }
    bool Done() const { return at == data.size(); }
};

float Float(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

std::uint32_t Bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return bits;
}

// The bytes a Write function sets, found by writing over zeros and over ones: where both
// results agree the function wrote. The executable's bytes must equal them there and the
// function must not have written anywhere else that the count does not expect.
template <typename WriteFn>
void CheckWrite(const Bytes& expected, std::size_t fieldBytes, const std::string& what, WriteFn write) {
    Bytes zeros(expected.size(), 0x00), ones(expected.size(), 0xFF);
    write(zeros.data());
    write(ones.data());
    std::size_t written = 0;
    bool equal = true;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        if (zeros[i] == ones[i]) {
            ++written;
            equal = equal && zeros[i] == expected[i];
        }
    }
    Check(equal, what + ": bytes differ from the executable's");
    Check(written == fieldBytes, what + ": " + std::to_string(written) + " bytes written, " + std::to_string(fieldBytes) +
                                     " expected");
}

// SIMPLE of the oracle: the fields in SimpleVariables' order, floats as their bits.
SimpleVariables SimpleFromCanon(const Bytes& canon) {
    Cursor c{canon};
    SimpleVariables v;
    v.versionId = c.Take<std::uint32_t>();
    v.missionPackGame = c.Take<std::uint8_t>();
    v.currLevel = c.Take<std::int32_t>();
    v.cameraPosition.x = c.Take<float>();
    v.cameraPosition.y = c.Take<float>();
    v.cameraPosition.z = c.Take<float>();
    v.millisecondsPerGameMinute = c.Take<std::uint32_t>();
    v.lastClockTick = c.Take<std::uint32_t>();
    v.gameMonth = c.Take<std::uint8_t>();
    v.gameMonthDay = c.Take<std::uint8_t>();
    v.gameHours = c.Take<std::uint8_t>();
    v.gameMinutes = c.Take<std::uint8_t>();
    v.gameDayOfWeek = c.Take<std::uint8_t>();
    v.storedGameMonth = c.Take<std::uint8_t>();
    v.storedGameMonthDay = c.Take<std::uint8_t>();
    v.storedGameHours = c.Take<std::uint8_t>();
    v.storedGameMinutes = c.Take<std::uint8_t>();
    v.clockHasBeenStored = c.Take<std::uint8_t>();
    v.padMode = c.Take<std::int16_t>();
    v.hasPlayerCheated = c.Take<std::uint8_t>();
    v.timeInMilliseconds = c.Take<std::uint32_t>();
    v.timeScale = Float(c.Take<std::uint32_t>());
    v.timeStep = Float(c.Take<std::uint32_t>());
    v.timeStepNonClipped = Float(c.Take<std::uint32_t>());
    v.frameCounter = c.Take<std::uint32_t>();
    v.oldWeatherType = c.Take<std::int16_t>();
    v.newWeatherType = c.Take<std::int16_t>();
    v.forcedWeatherType = c.Take<std::int16_t>();
    v.weatherInterpolation = Float(c.Take<std::uint32_t>());
    v.weatherTypeInList = c.Take<std::uint32_t>();
    v.rain = Float(c.Take<std::uint32_t>());
    v.cameraCarZoom = c.Take<std::uint32_t>();
    v.cameraPedZoom = c.Take<std::uint32_t>();
    v.currArea = c.Take<std::int32_t>();
    v.invertLook4Pad = c.Take<std::uint8_t>();
    v.extraColour = c.Take<std::int32_t>();
    v.extraColourOn = c.Take<std::uint8_t>();
    v.extraColourInter = Float(c.Take<std::uint32_t>());
    v.extraColourWeatherType = c.Take<std::int32_t>();
    v.waterConfiguration = c.Take<std::uint32_t>();
    v.laRiots = c.Take<std::uint8_t>();
    v.laRiotsNoPoliceCars = c.Take<std::uint8_t>();
    v.maximumWantedLevel = c.Take<std::uint32_t>();
    v.maximumChaosLevel = c.Take<std::uint32_t>();
    v.frenchGame = c.Take<std::uint8_t>();
    v.germanGame = c.Take<std::uint8_t>();
    v.nastyGame = c.Take<std::uint8_t>();
    v.cineyCamMessageDisplayed = c.Take<std::uint8_t>();
    c.Copy(&v.systemTime, 16);
    v.targetBlipIndex = c.Take<std::int32_t>();
    v.hasDisplayedPlayerQuitEnterCarHelpText = c.Take<std::uint8_t>();
    v.allTaxisHaveNitro = c.Take<std::uint8_t>();
    v.prostitutesPayYou = c.Take<std::uint8_t>();
    Check(c.Done(), "simple variables record size");
    return v;
}

// The same pack from a structure, for comparing what Read gives.
Bytes SimpleToCanon(const SimpleVariables& v) {
    Bytes out;
    const auto put = [&out](const void* data, std::size_t size) {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        out.insert(out.end(), bytes, bytes + size);
    };
#define PUT(field) put(&v.field, sizeof(v.field))
    PUT(versionId); PUT(missionPackGame); PUT(currLevel); PUT(cameraPosition.x); PUT(cameraPosition.y);
    PUT(cameraPosition.z); PUT(millisecondsPerGameMinute); PUT(lastClockTick); PUT(gameMonth); PUT(gameMonthDay);
    PUT(gameHours); PUT(gameMinutes); PUT(gameDayOfWeek); PUT(storedGameMonth); PUT(storedGameMonthDay);
    PUT(storedGameHours); PUT(storedGameMinutes); PUT(clockHasBeenStored); PUT(padMode); PUT(hasPlayerCheated);
    PUT(timeInMilliseconds); PUT(timeScale); PUT(timeStep); PUT(timeStepNonClipped); PUT(frameCounter);
    PUT(oldWeatherType); PUT(newWeatherType); PUT(forcedWeatherType); PUT(weatherInterpolation); PUT(weatherTypeInList);
    PUT(rain); PUT(cameraCarZoom); PUT(cameraPedZoom); PUT(currArea); PUT(invertLook4Pad); PUT(extraColour);
    PUT(extraColourOn); PUT(extraColourInter); PUT(extraColourWeatherType); PUT(waterConfiguration); PUT(laRiots);
    PUT(laRiotsNoPoliceCars); PUT(maximumWantedLevel); PUT(maximumChaosLevel); PUT(frenchGame); PUT(germanGame);
    PUT(nastyGame); PUT(cineyCamMessageDisplayed);
    put(&v.systemTime, 16);
    PUT(targetBlipIndex); PUT(hasDisplayedPlayerQuitEnterCarHelpText); PUT(allTaxisHaveNitro); PUT(prostitutesPayYou);
#undef PUT
    return out;
}

// One script as the oracle's script_record packs it.
constexpr std::size_t kStateSpace = 0x10000;

void ScriptFromRecord(Cursor& c, scm::RunningScript& s) {
    c.Copy(s.name.data(), 8);
    s.baseIp = c.Take<std::uint32_t>();
    s.ip = c.Take<std::uint32_t>();
    for (auto& entry : s.ipStack) {
        entry = c.Take<std::uint32_t>();
    }
    s.stackDepth = c.Take<std::uint16_t>();
    c.Copy(s.locals.data(), sizeof(s.locals));
    s.isActive = c.Take<std::uint8_t>() != 0;
    s.condResult = c.Take<std::uint8_t>() != 0;
    s.usesMissionCleanup = c.Take<std::uint8_t>() != 0;
    s.isExternal = c.Take<std::uint8_t>() != 0;
    s.isTextBlockOverride = c.Take<std::uint8_t>() != 0;
    s.externalType = c.Take<std::int8_t>();
    s.wakeTime = c.Take<std::uint32_t>();
    s.andOrState = c.Take<std::uint16_t>();
    s.notFlag = c.Take<std::uint8_t>() != 0;
    s.isDeathArrestCheckEnabled = c.Take<std::uint8_t>() != 0;
    s.doneDeathArrest = c.Take<std::uint8_t>() != 0;
    s.sceneSkipIp = c.Take<std::int32_t>();
    s.isMission = c.Take<std::uint8_t>() != 0;
}

void ScriptToRecord(Bytes& out, const scm::RunningScript& s) {
    const auto put = [&out](const void* data, std::size_t size) {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        out.insert(out.end(), bytes, bytes + size);
    };
    const auto flag = [&out](bool value) { out.push_back(value); };
    put(s.name.data(), 8);
    put(&s.baseIp, 4);
    put(&s.ip, 4);
    put(s.ipStack.data(), 32);
    put(&s.stackDepth, 2);
    put(s.locals.data(), sizeof(s.locals));
    flag(s.isActive);
    flag(s.condResult);
    flag(s.usesMissionCleanup);
    flag(s.isExternal);
    flag(s.isTextBlockOverride);
    out.push_back(static_cast<std::uint8_t>(s.externalType));
    put(&s.wakeTime, 4);
    put(&s.andOrState, 2);
    flag(s.notFlag);
    flag(s.isDeathArrestCheckEnabled);
    flag(s.doneDeathArrest);
    put(&s.sceneSkipIp, 4);
    flag(s.isMission);
}

// scripts_state of the oracle: the mission flag, the start of script space, both lists from
// their heads, and the active scripts.
Bytes ScriptsState(const scm::ScriptVm& vm) {
    Bytes out;
    const auto put = [&out](const void* data, std::size_t size) {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        out.insert(out.end(), bytes, bytes + size);
    };
    put(&vm.onAMissionFlag, 4);
    put(vm.scriptSpace.data(), kStateSpace);
    std::vector<int> active;
    for (int head : {vm.activeScripts, vm.idleScripts}) {
        std::vector<int> order;
        for (int i = head; i >= 0 && order.size() <= scm::kMaxScripts; i = vm.scripts[i].next) {
            order.push_back(i);
        }
        const auto count = static_cast<std::uint16_t>(order.size());
        put(&count, 2);
        for (int i : order) {
            out.push_back(static_cast<std::uint8_t>(i));
        }
        if (head == vm.activeScripts && active.empty()) {
            active = order;
        }
    }
    for (int i : active) {
        ScriptToRecord(out, vm.scripts[i]);
    }
    return out;
}

void SetScriptsState(scm::ScriptVm& vm, const Bytes& state) {
    Cursor c{state};
    vm.onAMissionFlag = c.Take<std::int32_t>();
    c.Copy(vm.scriptSpace.data(), kStateSpace);
    for (auto& s : vm.scripts) {
        s.next = s.prev = -1;
    }
    std::vector<int> active;
    for (int* head : {&vm.activeScripts, &vm.idleScripts}) {
        const auto count = c.Take<std::uint16_t>();
        int previous = -1;
        *head = -1;
        for (int n = 0; n < count; ++n) {
            const int i = c.Take<std::uint8_t>();
            vm.scripts[i].prev = previous;
            if (previous >= 0) {
                vm.scripts[previous].next = i;
            } else {
                *head = i;
            }
            previous = i;
            if (head == &vm.activeScripts) {
                active.push_back(i);
            }
        }
    }
    for (int i : active) {
        ScriptFromRecord(c, vm.scripts[i]);
    }
    Check(c.Done(), "scripts state record size");
}

// Where two records first differ, for a failure's message.
std::string FirstDifference(const Bytes& a, const Bytes& b) {
    std::size_t i = 0;
    while (i < a.size() && i < b.size() && a[i] == b[i]) {
        ++i;
    }
    return " (sizes " + std::to_string(a.size()) + " and " + std::to_string(b.size()) + ", first difference at " +
           std::to_string(i) + ")";
}

PlayerPedSave PedFromCanon(const Bytes& canon) {
    Cursor c{canon};
    PlayerPedSave ped;
    ped.position = {c.Take<float>(), c.Take<float>(), c.Take<float>()};
    ped.health = c.Take<float>();
    ped.armour = c.Take<float>();
    for (auto& weapon : ped.weapons) {
        weapon.type = c.Take<std::int32_t>();
        weapon.state = c.Take<std::uint32_t>();
        weapon.ammoInClip = c.Take<std::uint32_t>();
        weapon.totalAmmo = c.Take<std::uint32_t>();
        weapon.timeForNextShot = c.Take<std::uint32_t>();
        weapon.firstPerson = c.Take<std::uint8_t>();
        weapon.dontPlaceInHand = c.Take<std::uint8_t>();
        weapon.fxSystem = c.Take<std::uint32_t>();
    }
    ped.createdBy = c.Take<std::uint8_t>();
    ped.activeWeaponSlot = c.Take<std::int8_t>();
    ped.areaCode = c.Take<std::uint8_t>();
    ped.entryExitIndex = c.Take<std::int32_t>();
    ped.fightingStyle = c.Take<std::uint8_t>();
    ped.allowedAttackMoves = c.Take<std::uint8_t>();
    ped.chaosLevel = c.Take<std::uint32_t>();
    ped.wantedLevel = c.Take<std::uint8_t>();
    c.Copy(ped.clothes.modelKeys.data(), 40);
    c.Copy(ped.clothes.textureKeys.data(), 72);
    ped.clothes.fatStat = c.Take<float>();
    ped.clothes.muscleStat = c.Take<float>();
    ped.chosenWeapon = c.Take<std::int8_t>();
    Check(c.Done(), "player ped record size");
    return ped;
}

PlayerInfoSave InfoFromCanon(const Bytes& canon) {
    Cursor c{canon};
    PlayerInfoSave info;
    info.money = c.Take<std::int32_t>();
    info.carDensityForCurrentZone = c.Take<std::uint16_t>();
    info.playerState = c.Take<std::uint8_t>();
    info.roadDensityAroundPlayer = Float(c.Take<std::uint32_t>());
    info.displayMoney = c.Take<std::int32_t>();
    info.numHoursDidntEat = c.Take<std::uint8_t>();
    info.collectablesPickedUp = c.Take<std::uint32_t>();
    info.totalNumCollectables = c.Take<std::uint32_t>();
    info.doesNotGetTired = c.Take<std::uint8_t>();
    info.fastReload = c.Take<std::uint8_t>();
    info.fireProof = c.Take<std::uint8_t>();
    info.maxHealth = c.Take<std::uint8_t>();
    info.maxArmour = c.Take<std::uint8_t>();
    info.getOutOfJailFree = c.Take<std::uint8_t>();
    info.freeHealthCare = c.Take<std::uint8_t>();
    info.canDoDriveBy = c.Take<std::uint8_t>();
    info.bustedAudioStatus = c.Take<std::uint8_t>();
    info.lastBustMessageNumber = c.Take<std::uint16_t>();
    Check(c.Done(), "player info record size");
    return info;
}

Bytes InfoToCanon(const PlayerInfoSave& info) {
    Bytes out;
    const auto put = [&out](const void* data, std::size_t size) {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        out.insert(out.end(), bytes, bytes + size);
    };
#define PUT(field) put(&info.field, sizeof(info.field))
    PUT(money); PUT(carDensityForCurrentZone); PUT(playerState); PUT(roadDensityAroundPlayer); PUT(displayMoney);
    PUT(numHoursDidntEat); PUT(collectablesPickedUp); PUT(totalNumCollectables); PUT(doesNotGetTired); PUT(fastReload);
    PUT(fireProof); PUT(maxHealth); PUT(maxArmour); PUT(getOutOfJailFree); PUT(freeHealthCare); PUT(canDoDriveBy);
    PUT(bustedAudioStatus); PUT(lastBustMessageNumber);
#undef PUT
    return out;
}

constexpr std::size_t kSimpleFieldBytes = 4 + 1 + 4 + 12 + 4 + 4 + 10 + 2 + 1 + 20 + 6 + 4 + 4 + 4 + 4 + 4 + 4 + 1 + 4 + 1 +
                                          4 + 4 + 4 + 2 + 4 + 4 + 3 + 1 + 16 + 4 + 3;
constexpr std::size_t kPedFieldBytes = 12 + 4 + 4 + 13 * 26 + 3 + 4 + 2 + 4 + 1 + 0x78 + 1;
constexpr std::size_t kInfoFieldBytes = 4 + 2 + 1 + 4 + 4 + 1 + 4 + 4 + 9 + 2;
constexpr std::size_t kPickupFieldBytes = 4 + 4 + 4 + 4 + 6 + 2 + 2 + 2 + 1 + 1;

// RESTART of the oracle: CRestart's globals in that table's order.
Restart RestartFromPack(const Bytes& pack) {
    Cursor c{pack};
    Restart r;
    const auto points = [&c](auto& points, auto& headings, auto& when) {
        for (auto& p : points) c.Copy(&p, 12);
        for (auto& h : headings) h = c.Take<float>();
        for (auto& w : when) w = c.Take<std::int32_t>();
    };
    r.numberOfHospitalRestarts = c.Take<std::uint16_t>();
    points(r.hospitalRestartPoints, r.hospitalRestartHeadings, r.hospitalRestartWhenToUse);
    r.numberOfPoliceRestarts = c.Take<std::uint16_t>();
    points(r.policeRestartPoints, r.policeRestartHeadings, r.policeRestartWhenToUse);
    r.overrideRestart = c.Take<std::uint8_t>() != 0;
    c.Copy(&r.overridePosition, 12);
    r.overrideHeading = c.Take<float>();
    r.fadeInAfterNextDeath = c.Take<std::uint8_t>() != 0;
    r.fadeInAfterNextArrest = c.Take<std::uint8_t>() != 0;
    r.overrideRespawnBasePointForMission = c.Take<std::uint8_t>() != 0;
    c.Copy(&r.overrideRespawnBasePointForMissionPoint, 12);
    c.Copy(&r.extraHospitalRestartCoors, 12);
    r.extraHospitalRestartRadius = c.Take<float>();
    r.extraHospitalRestartHeading = c.Take<float>();
    c.Copy(&r.extraPoliceStationRestartCoors, 12);
    r.extraPoliceStationRestartRadius = c.Take<float>();
    r.extraPoliceStationRestartHeading = c.Take<float>();
    Check(c.Done(), "the restart pack's size");
    return r;
}

template <typename T>
void Put(Bytes& out, const T& value) {
    const auto* p = reinterpret_cast<const std::uint8_t*>(&value);
    out.insert(out.end(), p, p + sizeof(T));
}

Bytes RestartToPack(const Restart& r) {
    Bytes out;
    const auto points = [&out](const auto& points, const auto& headings, const auto& when) {
        for (const auto& p : points) Put(out, p);
        for (const auto& h : headings) Put(out, h);
        for (const auto& w : when) Put(out, w);
    };
    Put(out, r.numberOfHospitalRestarts);
    points(r.hospitalRestartPoints, r.hospitalRestartHeadings, r.hospitalRestartWhenToUse);
    Put(out, r.numberOfPoliceRestarts);
    points(r.policeRestartPoints, r.policeRestartHeadings, r.policeRestartWhenToUse);
    Put(out, static_cast<std::uint8_t>(r.overrideRestart));
    Put(out, r.overridePosition);
    Put(out, r.overrideHeading);
    Put(out, static_cast<std::uint8_t>(r.fadeInAfterNextDeath));
    Put(out, static_cast<std::uint8_t>(r.fadeInAfterNextArrest));
    Put(out, static_cast<std::uint8_t>(r.overrideRespawnBasePointForMission));
    Put(out, r.overrideRespawnBasePointForMissionPoint);
    Put(out, r.extraHospitalRestartCoors);
    Put(out, r.extraHospitalRestartRadius);
    Put(out, r.extraHospitalRestartHeading);
    Put(out, r.extraPoliceStationRestartCoors);
    Put(out, r.extraPoliceStationRestartRadius);
    Put(out, r.extraPoliceStationRestartHeading);
    return out;
}

// A block over globals: "<name>_save state block" (the system's Save from that state) and
// "<name>_load before block after" (its Load over another state). from fills a system from the
// pack of the oracle's table, to packs it back.
template <typename T, typename From, typename To>
bool GlobalsCase(const std::string& kind, const std::string& name, const std::vector<std::string>& parts,
                 const std::string& label, From from, To to) {
    if (kind == name + "_save") {
        T system{};
        from(FromHex(parts[0]), system);
        const Bytes got = system.Save(), expected = FromHex(parts[1]);
        Check(got == expected, label + ": the block differs from the executable's Save" + FirstDifference(got, expected));
        return true;
    }
    if (kind == name + "_load") {
        T system{};
        from(FromHex(parts[0]), system);
        const Bytes block = FromHex(parts[1]), expected = FromHex(parts[2]);
        Check(system.Load(block.data(), block.size()) == block.size(), label + ": the block is not read whole");
        const Bytes got = to(system);
        Check(got == expected, label + ": the state differs from the executable's Load" + FirstDifference(got, expected));
        return true;
    }
    return false;
}

// GAMELOGIC of the oracle.
void GameLogicFromPack(const Bytes& pack, GameLogic& g) {
    Cursor c{pack};
    g.numAfterDeathStartPoints = c.Take<std::int32_t>();
    g.penaltyForDeathApplies = c.Take<std::uint8_t>() != 0;
    g.penaltyForArrestApplies = c.Take<std::uint8_t>() != 0;
    g.state = static_cast<GameLogicState>(c.Take<std::uint8_t>());
    g.timeOfLastEvent = c.Take<std::uint32_t>();
    for (auto& p : g.afterDeathStartPoints) c.Copy(&p, 12);
    for (auto& h : g.afterDeathStartPointOrientations) h = c.Take<float>();
    Check(c.Done(), "the game logic pack's size");
}
Bytes GameLogicToPack(const GameLogic& g) {
    Bytes out;
    Put(out, g.numAfterDeathStartPoints);
    Put(out, static_cast<std::uint8_t>(g.penaltyForDeathApplies));
    Put(out, static_cast<std::uint8_t>(g.penaltyForArrestApplies));
    Put(out, static_cast<std::uint8_t>(g.state));
    Put(out, g.timeOfLastEvent);
    for (const auto& p : g.afterDeathStartPoints) Put(out, p);
    for (const auto& h : g.afterDeathStartPointOrientations) Put(out, h);
    return out;
}

// GANGWARS of the oracle: the two zone counts, then the globals; the fought-over zone info and
// navigation zone are pointers there (0 or an entry of 0xBA1DF0 / 0xBA3798), indices here.
struct GangWarsPack {
    std::uint16_t infoCount{}, navigationCount{};
    GangWars wars;
};
constexpr std::uint32_t kZoneInfoAddress = 0xBA1DF0, kNavigationZoneAddress = 0xBA3798;
GangWarsPack GangWarsFromPack(const Bytes& pack) {
    Cursor c{pack};
    GangWarsPack p;
    p.infoCount = c.Take<std::uint16_t>();
    p.navigationCount = c.Take<std::uint16_t>();
    GangWarsState& s = p.wars.State();
    s.gangWarsActive = c.Take<std::uint8_t>() != 0;
    s.state = c.Take<std::int32_t>();
    s.timeStarted = c.Take<std::uint32_t>();
    const auto info = c.Take<std::uint32_t>(), navigation = c.Take<std::uint32_t>();
    s.zoneInfoToFightOver = info ? static_cast<std::int32_t>((info - kZoneInfoAddress) / 0x11) : -1;
    s.zoneToFightOver = navigation ? static_cast<std::int32_t>((navigation - kNavigationZoneAddress) / 0x20) : -1;
    c.Copy(&s.coorsOfPlayerAtStartOfWar, 12);
    s.gang1 = c.Take<std::int32_t>();
    s.gang2 = c.Take<std::int32_t>();
    s.warFerocity = c.Take<std::int32_t>();
    s.lastTimeInArea = c.Take<std::uint32_t>();
    s.state2 = c.Take<std::int32_t>();
    s.timeTillNextAttack = c.Take<float>();
    c.Copy(&s.pointOfAttack, 12);
    s.fightTimer = c.Take<std::int32_t>();
    s.radarBlip = c.Take<std::int32_t>();
    s.playerIsCloseby = c.Take<std::uint8_t>() != 0;
    s.territoryUnderControlPercentage = c.Take<float>();
    s.difficulty = c.Take<float>();
    Check(c.Done(), "the gang wars pack's size");
    return p;
}
Bytes GangWarsToPack(const GangWarsPack& p) {
    Bytes out;
    const GangWarsState& s = p.wars.State();
    Put(out, p.infoCount);
    Put(out, p.navigationCount);
    Put(out, static_cast<std::uint8_t>(s.gangWarsActive));
    Put(out, s.state);
    Put(out, s.timeStarted);
    Put(out, s.zoneInfoToFightOver < 0 ? 0u : kZoneInfoAddress + static_cast<std::uint32_t>(s.zoneInfoToFightOver) * 0x11);
    Put(out, s.zoneToFightOver < 0 ? 0u : kNavigationZoneAddress + static_cast<std::uint32_t>(s.zoneToFightOver) * 0x20);
    Put(out, s.coorsOfPlayerAtStartOfWar);
    Put(out, s.gang1);
    Put(out, s.gang2);
    Put(out, s.warFerocity);
    Put(out, s.lastTimeInArea);
    Put(out, s.state2);
    Put(out, s.timeTillNextAttack);
    Put(out, s.pointOfAttack);
    Put(out, s.fightTimer);
    Put(out, s.radarBlip);
    Put(out, static_cast<std::uint8_t>(s.playerIsCloseby));
    Put(out, s.territoryUnderControlPercentage);
    Put(out, s.difficulty);
    return out;
}

// GANGS of the oracle: the ten CGangInfo as they lie in memory, which is the block itself.
void GangsFromPack(const Bytes& pack, Gangs& g) {
    Check(g.Load(pack.data(), pack.size()) == pack.size(), "the gangs pack's size");
}
Bytes GangsToPack(const Gangs& g) { return g.Save(); }

// PED TYPES of the oracle: the 32 * 5 masks as they lie in memory, the block's own layout.
void PedTypesFromPack(const Bytes& pack, PedTypes& t) {
    Check(t.Load(pack.data(), pack.size()) == pack.size(), "the ped types pack's size");
}
Bytes PedTypesToPack(const PedTypes& t) { return t.Save(); }

// CAR GENERATORS of the oracle: the globals in the table's order.
void CarGeneratorsFromPack(const Bytes& pack, CarGenerators& g) {
    Cursor c{pack};
    g.numOfCarGenerators = c.Take<std::int32_t>();
    g.processCounter = c.Take<std::uint8_t>();
    g.generateEvenIfPlayerIsCloseCounter = c.Take<std::uint8_t>();
    for (auto& plate : g.plates) {
        plate.carGenId = c.Take<std::int32_t>();
        c.Copy(plate.text.data(), 12);
    }
    g.plateCount = c.Take<std::uint32_t>();
    for (auto& generator : g.generators) {
        std::uint8_t raw[CarGenerator::kSize];
        c.Copy(raw, sizeof raw);
        generator = CarGenerator::Read(raw);
    }
    Check(c.Done(), "the car generators pack's size");
}
Bytes CarGeneratorsToPack(const CarGenerators& g) {
    Bytes out;
    Put(out, g.numOfCarGenerators);
    Put(out, g.processCounter);
    Put(out, g.generateEvenIfPlayerIsCloseCounter);
    for (const auto& plate : g.plates) {
        Put(out, plate.carGenId);
        Put(out, plate.text);
    }
    Put(out, g.plateCount);
    for (const auto& generator : g.generators) {
        std::uint8_t raw[CarGenerator::kSize];
        generator.Write(raw);
        out.insert(out.end(), raw, raw + sizeof raw);
    }
    return out;
}

// RADIOTRACKS of the oracle: the globals in Save's order, the block's own layout.
void RadioFromPack(const Bytes& pack, AudioRadioTrackManager& r) {
    Check(r.Load(pack.data(), pack.size()) == pack.size(), "the radio pack's size");
}
Bytes RadioToPack(const AudioRadioTrackManager& r) { return r.Save(); }

// USER3DMARKERS of the oracle: the five records, the block's own layout.
void MarkersFromPack(const Bytes& pack, User3dMarkers& m) {
    Check(m.Load(pack.data(), pack.size()) == pack.size(), "the markers pack's size");
}
Bytes MarkersToPack(const User3dMarkers& m) { return m.Save(); }

// STUNTJUMPS of the oracle: m_iNumJumps, the pool's byte map (bit 7: free) and its 256 records.
void JumpsFromPack(const Bytes& pack, StuntJumps& j) {
    Check(pack.size() == 4 + 256 + 256 * 0x44, "the stunt jumps pack's size");
    std::memcpy(&j.numJumps, pack.data(), 4);
    for (std::size_t i = 0; i < 256; ++i) {
        j.used[i] = (pack[4 + i] & 0x80) == 0;
    }
    // The records through Load's reader: a block of 256 of them.
    StuntJumps all;
    Bytes records(4);
    const std::int32_t n = 256;
    std::memcpy(records.data(), &n, 4);
    records.insert(records.end(), pack.begin() + 4 + 256, pack.end());
    Check(all.Load(records.data(), records.size()) == records.size(), "the stunt jump records");
    j.slots = all.slots;
}
Bytes JumpsToPack(const StuntJumps& j) {
    Bytes out;
    Put(out, j.numJumps);
    for (std::size_t i = 0; i < 256; ++i) out.push_back(j.used[i] ? 0 : 0x80);
    StuntJumps all = j;
    all.used.fill(true);
    const Bytes records = all.Save();
    out.insert(out.end(), records.begin() + 4, records.end());
    return out;
}

// IPLS of the oracle: per slot used, loaded (+0x2D), disableDynamicStreaming (+0x2F) and
// ignoreWhenDeleted (+0x30).
std::vector<IplSaveSlot> IplsFromPack(const Bytes& pack) {
    std::vector<IplSaveSlot> slots(256);
    for (std::size_t i = 0; i < 256; ++i) {
        slots[i] = {pack[4 * i] != 0, pack[4 * i + 1] != 0, pack[4 * i + 2] != 0, pack[4 * i + 3] != 0};
    }
    return slots;
}

// PATHS of the oracle: m_nNumNodeSwitches and the whole table of 64; the port keeps the first
// count entries, the rest of the table is the state the case started with.
struct PathsPack {
    Bytes table;
    PathFind paths;
};
PathsPack PathsFromPack(const Bytes& pack) {
    PathsPack p;
    std::uint32_t count;
    std::memcpy(&count, pack.data(), 4);
    p.table.assign(pack.begin() + 4, pack.end());
    Bytes block(pack.begin(), pack.begin() + 4 + std::min<std::uint32_t>(count, 64) * 0x1C);
    Check(p.paths.LoadSwitches(block.data(), block.size()) == block.size(), "the paths pack");
    return p;
}
Bytes PathsToPack(const PathsPack& p) {
    Bytes out = p.paths.SaveSwitches();
    out.insert(out.end(), p.table.begin() + static_cast<std::ptrdiff_t>(out.size() - 4), p.table.end());
    return out;
}

// ZONES of the oracle: what CTheZones::Save writes from that memory (the counted entries only).
constexpr std::size_t kNavigationAt = 10, kInfoAt = kNavigationAt + 380 * 0x20, kMapAt = kInfoAt + 380 * 0x11,
                      kVisitedAt = kMapAt + 39 * 0x20;
Bytes ZonesBlockOfPack(const Bytes& pack) {
    std::uint16_t navigation, info, map;
    std::memcpy(&navigation, pack.data() + 4, 2);
    std::memcpy(&info, pack.data() + 6, 2);
    std::memcpy(&map, pack.data() + 8, 2);
    Bytes out(pack.begin(), pack.begin() + 10);
    out.insert(out.end(), pack.begin() + kNavigationAt, pack.begin() + kNavigationAt + 0x20 * navigation);
    out.insert(out.end(), pack.begin() + kInfoAt, pack.begin() + kInfoAt + 0x11 * info);
    out.insert(out.end(), pack.begin() + kMapAt, pack.begin() + kMapAt + 0x20 * map);
    out.insert(out.end(), pack.begin() + kVisitedAt, pack.end());
    return out;
}

// ENEX of the oracle: the stack position, four stack slots and 400 x (flag byte, flags, link).
void EnexFromPack(const Bytes& pack, EntryExitManager& manager) {
    Cursor c{pack};
    const std::int32_t position = c.Take<std::int32_t>();
    std::array<std::int32_t, 4> stack{};
    for (auto& entry : stack) entry = c.Take<std::int16_t>();
    manager.SetStack(position, stack);
    auto& pool = manager.MutableEntryExits();
    pool.assign(400, EntryExit{});
    for (EntryExit& enex : pool) {
        enex.deleted = (c.Take<std::uint8_t>() & 0x80) != 0;
        const std::uint16_t flags = c.Take<std::uint16_t>();
        enex.flags = static_cast<std::uint16_t>(flags & ~kEnexEnableAccess);
        enex.enableAccess = (flags & kEnexEnableAccess) != 0;
        enex.link = c.Take<std::int16_t>();
    }
}

Bytes EnexToPack(const EntryExitManager& manager, const Bytes& flagBytesFrom) {
    Bytes out;
    Put(out, manager.StackPosition());
    for (std::int32_t i = 0; i < 4; ++i) Put(out, static_cast<std::int16_t>(manager.StackAt(i)));
    for (std::size_t i = 0; i < manager.EntryExits().size(); ++i) {
        const EntryExit& enex = manager.EntryExits()[i];
        out.push_back(flagBytesFrom[12 + 5 * i]);
        Put(out, static_cast<std::uint16_t>(enex.flags | (enex.enableAccess ? kEnexEnableAccess : 0)));
        Put(out, static_cast<std::int16_t>(enex.link));
    }
    return out;
}

void Behavior() {
    Check(CurrentVersionNumber() == 0x35DA8175u, "the version key of the 1.0 US executable");
    Check(std::string(BlockName(kCarGenerators)) == "CAR GENERATORS" && std::string(BlockName(28)) == "UNKNOWN", "block names");
    Check(SlotFileName(0) == "GTASAsf1.b" && SlotFileName(7) == "GTASAsf8.b", "slot file names");
    Check(SlotDate({2005, 6, 2, 7, 9, 5, 3, 0}, "June") == "07 June 2005 09:05:03", "slot date line");

    // A new game: the file has the original's size, passes the checksum and parses back.
    SaveGame game;
    const Bytes file = game.Write();
    Check(file.size() == kSaveFileSize, "a saved game is 202752 bytes");
    Check(CheckDataNotCorrupt(file), "a written file passes CheckDataNotCorrupt");
    Check(std::memcmp(file.data(), "BLOCK", 5) == 0, "the file starts with a block tag");
    SaveGame parsed;
    std::string error;
    Check(parsed.Parse(file, &error), "a written file parses: " + error);
    Check(parsed.blocks == game.blocks, "the parsed blocks are the written ones");
    Bytes broken = file;
    broken[1000] ^= 0x10;
    Check(!CheckDataNotCorrupt(broken), "a changed byte fails the checksum");
    Check(!CheckDataNotCorrupt(Bytes()), "an empty file is not valid");
    Check(!CheckDataNotCorrupt(Bytes(file.begin(), file.begin() + 1001)), "a size that is not a multiple of four is not valid");
    broken = file;
    broken[0] = 'X';
    Check(!parsed.Parse(broken, &error) && error.find("SIMPLE_VARIABLES") != std::string::npos, "a missing tag stops the load");
    broken = file;
    broken[5] ^= 1;
    Check(!parsed.Parse(broken, &error), "another version is refused");
    Check(!parsed.Parse(Bytes(file.begin(), file.begin() + 4000), &error), "a short file is refused");

    // The padding repeats what the buffer held: the bytes 51200 before.
    Check(file[200000] == file[200000 - kWorkBufferSize], "the padding is the previous buffer's bytes");

    // Simple variables, the player and the player info keep their values through a file.
    SimpleVariables variables = game.GetSimpleVariables();
    variables.gameHours = 22;
    variables.gameMinutes = 41;
    variables.timeInMilliseconds = 123456;
    variables.cameraPosition = {2495.0f, -1687.5f, 13.5f};
    variables.SetSaveName("In the beginning");
    game.SetSimpleVariables(variables);
    PlayerPedSave ped;
    ped.position = {2488.5f, -1666.75f, 13.34375f};
    ped.health = 176.0f;
    ped.armour = 50.0f;
    ped.weapons[5] = {30, 0, 17, 240, 0, 0, 0, 0};
    ped.activeWeaponSlot = 5;
    game.SetPlayerPed(ped);
    PlayerInfoSave info;
    info.money = 250350;
    info.displayMoney = 250350;
    game.SetPlayerInfo(info);
    Check(parsed.Parse(game.Write(), &error), "a filled game parses: " + error);
    const SimpleVariables back = parsed.GetSimpleVariables();
    Check(back.gameHours == 22 && back.gameMinutes == 41 && back.timeInMilliseconds == 123456 &&
              back.cameraPosition.y == -1687.5f && back.SaveName() == "In the beginning",
          "simple variables round trip");
    PlayerPedSave pedBack;
    Check(parsed.GetPlayerPed(pedBack) && pedBack.health == 176.0f && pedBack.armour == 50.0f &&
              pedBack.position.x == 2488.5f && pedBack.weapons[5].type == 30 && pedBack.weapons[5].ammoInClip == 17 &&
              pedBack.weapons[5].totalAmmo == 240 && pedBack.activeWeaponSlot == 5,
          "player ped round trip");
    Check(parsed.GetPlayerInfo().money == 250350, "player info round trip");
    Check(parsed.blocks[kPools].size() == 4 + PlayerPedSave::kSize + 4, "one ped and no objects in the pools block");
    SaveGame empty;
    Check(!empty.GetPlayerPed(pedBack), "a new game's pools block has no ped");

    // A long save name: three dots from the nineteenth character, NULs at 22 and 24.
    SimpleVariables named;
    named.SetSaveName("A mission with a very long name");
    Check(named.SaveName() == "A mission with a v..." && named.saveName[22] == 'l' && named.saveName[23] == 0,
          "a long save name is cut as Construct cuts it");
    SimpleVariables late;
    late.timeInMilliseconds = 0xF6C36301u;
    late.lastClockTick = 77;
    late.ApplyExtractRules();
    Check(late.timeInMilliseconds == 1 && late.lastClockTick == 1, "a timer near its wrap restarts at 1");

    // Scripts: the globals, the mission flag and the threads survive; external scripts and
    // brains are not saved; the active list keeps its order.
    Bytes main(4000, 0);
    const std::uint32_t globals = 400;
    std::memcpy(main.data() + 3, &globals, 4);
    // On the heap: a ScriptVm holds the 269 KB script space and the scripts' drawing state,
    // and two in one frame overflow the 1 MB stack.
    const auto vmOwner = std::make_unique<scm::ScriptVm>();
    scm::ScriptVm& vm = *vmOwner;
    Check(vm.Init(main), "the test main.scm loads");
    vm.SetGlobal(8, 1234567);
    vm.onAMissionFlag = 1636;
    scm::RunningScript* first = vm.StartNewScript(900);
    scm::RunningScript* external = vm.StartNewScript(1000);
    scm::RunningScript* second = vm.StartNewScript(1100);
    std::memcpy(first->name.data(), "main\0\0\0", 8);
    first->locals[3] = -5;
    first->wakeTime = 5000;
    external->isExternal = true;
    std::memcpy(second->name.data(), "oddveh\0", 8);
    second->ipStack[0] = 950;
    second->stackDepth = 1;
    second->locals[scm::kTimerA] = 777;
    const int firstIndex = vm.IndexOf(*first), secondIndex = vm.IndexOf(*second);
    game.SaveScripts(vm);
    Check(parsed.Parse(game.Write(), &error), "a game with scripts parses: " + error);
    // On the heap: a ScriptVm holds the 269 KB script space and the scripts' drawing state,
    // and two in one frame overflow the 1 MB stack.
    const auto loadedOwner = std::make_unique<scm::ScriptVm>();
    scm::ScriptVm& loaded = *loadedOwner;
    Check(loaded.Init(main), "the second VM loads main.scm");
    loaded.StartNewScript(0); // whatever ran before the load is gone after it
    Check(parsed.LoadScripts(loaded, &error), "scripts load: " + error);
    Check(loaded.GetGlobal(8) == 1234567 && loaded.onAMissionFlag == 1636, "globals and the mission flag are loaded");
    Check(loaded.activeScripts == secondIndex && loaded.scripts[secondIndex].next == firstIndex &&
              loaded.scripts[firstIndex].next == -1,
          "the saved threads are active in their order, the external one is gone");
    Check(loaded.scripts[firstIndex].ip == 900 && loaded.scripts[firstIndex].locals[3] == -5 &&
              loaded.scripts[firstIndex].wakeTime == 5000 && loaded.scripts[firstIndex].Name() == "main",
          "a thread keeps its address, locals and wake time");
    Check(loaded.scripts[secondIndex].ipStack[0] == 950 && loaded.scripts[secondIndex].stackDepth == 1 &&
              loaded.scripts[secondIndex].locals[scm::kTimerA] == 777,
          "a thread keeps its stack and timers");

    // Pickups.
    Pickups pool;
    pool.pickups[7].type = 2;
    pool.pickups[7].model = 1240;
    pool.pickups[7].pos = {19960, -13328, 108};
    pool.pickups[7].referenceIndex = 9;
    pool.pickups[7].flags = 0x08;
    pool.objects[7].present = true;
    pool.collectedIndex = 3;
    pool.collected[2] = 0x90007;
    game.SavePickups(pool);
    Check(parsed.Parse(game.Write(), &error), "a game with pickups parses: " + error);
    Pickups poolBack;
    parsed.LoadPickups(poolBack);
    Check(poolBack.pickups[7].type == 2 && poolBack.pickups[7].model == 1240 && poolBack.pickups[7].pos[1] == -13328 &&
              poolBack.pickups[7].referenceIndex == 9 && !poolBack.objects[7].present && poolBack.collectedIndex == 3 &&
              poolBack.collected[2] == 0x90007,
          "pickups round trip");

    // PassTime: six hours from 22:30 on a Saturday is 04:30 on Sunday, one day passed.
    GameClock clock;
    clock.State().hours = 22;
    clock.State().minutes = 30;
    clock.State().weekday = 7;
    Check(PassTime(clock, pool, 360, 1000) == 1 && clock.State().hours == 4 && clock.State().minutes == 30 &&
              clock.State().weekday == 1,
          "six hours pass over midnight");

    // The load menu's line for a slot.
    Check(ReadSlotInfo(Bytes()).state == SlotInfo::State::Empty, "a missing file is an empty slot");
    const SlotInfo slot = ReadSlotInfo(parsed.Write());
    Check(slot.state == SlotInfo::State::Valid && slot.name == "In the beginning", "a slot shows its save name");
    broken = parsed.Write();
    broken[90000] ^= 1;
    Check(ReadSlotInfo(broken).state == SlotInfo::State::Corrupt, "a damaged slot is reported");
}

int Fixture(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::cerr << "cannot open " << path << '\n';
        return 2;
    }
    std::string line;
    int cases = 0;
    Bytes realFile;
    while (std::getline(in, line)) {
        std::istringstream row(line);
        std::string kind;
        row >> kind;
        std::vector<std::string> parts;
        for (std::string part; row >> part;) {
            parts.push_back(std::move(part));
        }
        const std::string label = kind + " case " + std::to_string(cases);
        ++cases;
        if (kind == "construct") {
            const Bytes text = FromHex(parts[0]), produced = FromHex(parts[2]);
            SimpleVariables v = SimpleFromCanon(FromHex(parts[1]));
            v.SetSaveName(std::string_view(reinterpret_cast<const char*>(text.data()), text.size()));
            CheckWrite(produced, kSimpleFieldBytes + text.size() + 1, label, [&v](std::uint8_t* raw) { v.Write(raw); });
        } else if (kind == "extract") {
            SimpleVariables v;
            v.Read(FromHex(parts[0]).data());
            v.ApplyExtractRules();
            const Bytes canon = SimpleToCanon(v), expected = FromHex(parts[1]);
            Check(canon == expected, label + ": the extracted values differ" + FirstDifference(canon, expected));
        } else if (kind == "scripts_save") {
            const Bytes state = FromHex(parts[0]), sizes = FromHex(parts[1]), block = FromHex(parts[2]);
            // On the heap: a ScriptVm holds the 269 KB script space and the scripts' drawing state,
            // and two in one frame overflow the 1 MB stack.
            const auto vmOwner = std::make_unique<scm::ScriptVm>();
            scm::ScriptVm& vm = *vmOwner;
            SetScriptsState(vm, state);
            Cursor c{sizes};
            vm.mainScriptSize = c.Take<std::uint32_t>();
            vm.largestMissionScriptSize = c.Take<std::uint32_t>();
            vm.numberOfMissionScripts = c.Take<std::uint16_t>();
            vm.numberOfExclusiveMissionScripts = c.Take<std::uint16_t>();
            vm.largestNumberOfMissionScriptLocalVariables = c.Take<std::uint32_t>();
            // The block before the save: the executable's bytes for what the VM does not keep,
            // other values where the VM's must arrive, and no scripts.
            std::uint32_t globals;
            std::memcpy(&globals, block.data(), 4);
            const std::size_t rest = 4 + globals;
            SaveGame game;
            Bytes& before = game.blocks[kScripts];
            before.assign(block.begin(), block.begin() + rest + 2306);
            std::fill(before.begin() + 4, before.begin() + rest, std::uint8_t{0x5A});
            std::fill(before.begin() + rest + 1400, before.begin() + rest + 1404, std::uint8_t{0x5A});
            std::fill(before.begin() + rest + 2290, before.begin() + rest + 2306, std::uint8_t{0x5A});
            before.insert(before.end(), 4, 0);
            game.SaveScripts(vm);
            Check(game.blocks[kScripts] == block, label + ": the block differs from CTheScripts::Save");
        } else if (kind == "scripts_load") {
            const Bytes main = FromHex(parts[0]);
            // On the heap: a ScriptVm holds the 269 KB script space and the scripts' drawing state,
            // and two in one frame overflow the 1 MB stack.
            const auto vmOwner = std::make_unique<scm::ScriptVm>();
            scm::ScriptVm& vm = *vmOwner;
            vm.Init(main);
            vm.StartNewScript(0);
            SaveGame game;
            game.blocks[kScripts] = FromHex(parts[1]);
            std::string error;
            Check(game.LoadScripts(vm, &error), label + ": " + error);
            const Bytes state = ScriptsState(vm), expected = FromHex(parts[2]);
            Check(state == expected, label + ": the state differs from CTheScripts::Load" + FirstDifference(state, expected));
        } else if (kind == "pickups_save") {
            const Bytes block = FromHex(parts[0]);
            SaveGame game;
            game.blocks[kPickups] = block;
            Pickups pool;
            game.LoadPickups(pool);
            CheckWrite(block, Pickups::kCount * kPickupFieldBytes + 83, label, [&pool](std::uint8_t* raw) {
                SaveGame out;
                out.blocks[kPickups].assign(raw, raw + Pickups::kCount * 0x20 + 83);
                out.SavePickups(pool);
                std::memcpy(raw, out.blocks[kPickups].data(), out.blocks[kPickups].size());
            });
        } else if (kind == "pickups_load") {
            const Bytes memory = FromHex(parts[1]), tail = FromHex(parts[2]);
            SaveGame game;
            game.blocks[kPickups] = FromHex(parts[0]);
            Pickups pool;
            pool.objects[3].present = true;
            game.LoadPickups(pool);
            bool equal = true;
            for (int i = 0; i < Pickups::kCount; ++i) {
                const std::uint8_t* raw = memory.data() + 0x20 * i;
                const Pickup& p = pool.pickups[i];
                std::uint32_t object;
                std::memcpy(&object, raw + 4, 4);
                // The executable clears a loaded object pointer only on a pickup in use.
                equal = equal && Bits(p.revenueValue) == *reinterpret_cast<const std::uint32_t*>(raw) &&
                        std::memcmp(&p.ammo, raw + 8, 4) == 0 && std::memcmp(&p.regenerationTime, raw + 0xC, 4) == 0 &&
                        std::memcmp(p.pos.data(), raw + 0x10, 6) == 0 && std::memcmp(&p.moneyPerDay, raw + 0x16, 2) == 0 &&
                        std::memcmp(&p.model, raw + 0x18, 2) == 0 && std::memcmp(&p.referenceIndex, raw + 0x1A, 2) == 0 &&
                        p.type == raw[0x1C] && p.flags == raw[0x1D] && !pool.objects[i].present &&
                        (object == 0 || p.type == 0);
            }
            Check(equal, label + ": the pool differs from CPickups::Load");
            Check(std::memcmp(&pool.collectedIndex, tail.data(), 2) == 0 && pool.displayHelpMessage == tail[2] &&
                      std::memcmp(pool.collected.data(), tail.data() + 3, 80) == 0,
                  label + ": the collected list differs");
        } else if (kind == "player_ped") {
            const PlayerPedSave ped = PedFromCanon(FromHex(parts[0]));
            Bytes expected(12, 0);
            const Bytes block = FromHex(parts[1]);
            expected.insert(expected.end(), block.begin(), block.end());
            Check(expected.size() == PlayerPedSave::kSize, label + ": size");
            PlayerPedSave header = ped;
            header.poolRef = header.modelIndex = header.pedType = 0;
            CheckWrite(expected, 12 + 4 + 4 + kPedFieldBytes, label, [&header](std::uint8_t* raw) { header.Write(raw); });
            PlayerPedSave read;
            read.Read(expected.data());
            Bytes again(PlayerPedSave::kSize), first(PlayerPedSave::kSize);
            read.Write(again.data());
            header.Write(first.data());
            Check(again == first, label + ": Read does not give the fields back");
        } else if (kind == "player_info") {
            const PlayerInfoSave info = InfoFromCanon(FromHex(parts[0]));
            CheckWrite(FromHex(parts[1]), kInfoFieldBytes, label, [&info](std::uint8_t* raw) { info.Write(raw); });
        } else if (kind == "object_extract") {
            ObjectSave object;
            object.Extract(FromHex(parts[0]).data());
            const auto flagsBefore = FromHex(parts[1]);
            std::uint32_t before = 0;
            std::memcpy(&before, flagsBefore.data(), 4);
            const auto want = FromHex(parts[2]);
            std::vector<std::uint8_t> got;
            const auto put = [&got](const void* p, std::size_t n) {
                const auto* b = static_cast<const std::uint8_t*>(p);
                got.insert(got.end(), b, b + n);
            };
            for (const Vector3* v : {&object.matrix.right, &object.matrix.forward, &object.matrix.up,
                                     &object.matrix.position}) {
                put(&v->x, 4);
                put(&v->y, 4);
                put(&v->z, 4);
            }
            put(&object.entityFlags, 4);
            const std::uint32_t flags = object.ApplyObjectFlags(before);
            put(&flags, 4);
            // CObject +0x13C..+0x145: type, 13D, 13E (u16), 140 (u32), 144, 145.
            put(&object.objectType, 1);
            put(&object.field13D, 1);
            put(&object.field13E, 2);
            put(&object.field140, 4);
            put(&object.field144, 1);
            put(&object.field145, 1);
            put(&object.field150, 4);
            Check(got == want, label + ": CObjectSaveStructure::Extract differs");
        } else if (kind == "player_info_extract") {
            PlayerInfoSave info;
            info.Read(FromHex(parts[0]).data());
            Check(InfoToCanon(info) == FromHex(parts[1]) && FromHex(parts[2])[0] == 0, label + ": the loaded values differ");
        } else if (kind == "pass_time") {
            std::vector<std::uint32_t> n;
            for (const auto& part : parts) {
                n.push_back(static_cast<std::uint32_t>(std::stoull(part)));
            }
            GameClock clock;
            auto& state = clock.State();
            state.month = static_cast<std::uint8_t>(n[0]);
            state.day = static_cast<std::uint8_t>(n[1]);
            state.hours = static_cast<std::uint8_t>(n[2]);
            state.minutes = static_cast<std::uint8_t>(n[3]);
            state.weekday = static_cast<std::uint8_t>(n[4]);
            state.seconds = 33;
            Pickups pool;
            const int days = PassTime(clock, pool, n[6], n[5]);
            Check(state.month == n[7] && state.day == n[8] && state.hours == n[9] && state.minutes == n[10] &&
                      state.weekday == n[11] && state.seconds == n[12] && state.lastTick == n[13] &&
                      static_cast<std::uint32_t>(days) == n[14] && n[15] == n[6] * 1000,
                  label + ": the clock differs from CGameLogic::PassTime");
        } else if (kind == "restart_save") {
            const Restart r = RestartFromPack(FromHex(parts[0]));
            Check(r.Save() == FromHex(parts[1]), label + ": the block differs from CRestart::Save");
        } else if (kind == "restart_load") {
            Restart r = RestartFromPack(FromHex(parts[0]));
            const Bytes block = FromHex(parts[1]), expected = FromHex(parts[2]);
            Check(r.Load(block.data(), block.size()) == block.size(), label + ": the block is not read whole");
            const Bytes got = RestartToPack(r);
            Check(got == expected, label + ": the state differs from CRestart::Load" + FirstDifference(got, expected));
        } else if (kind == "zones_save") {
            const Bytes block = FromHex(parts[1]);
            Check(ZonesBlockOfPack(FromHex(parts[0])) == block, label + ": CTheZones::Save writes another layout");
            TheZones zones;
            Check(zones.Load(block.data(), block.size()) == block.size(), label + ": the block is not read whole");
            Check(zones.Save() == block, label + ": the block differs from CTheZones::Save");
        } else if (kind == "zones_load") {
            const Bytes block = FromHex(parts[0]), memory = FromHex(parts[1]);
            TheZones zones;
            Check(zones.Load(block.data(), block.size()) == block.size(), label + ": the block is not read whole");
            const Bytes got = zones.Save(), expected = ZonesBlockOfPack(memory);
            Check(got == expected, label + ": the zones differ from CTheZones::Load" + FirstDifference(got, expected));
        } else if (kind == "tags_save") {
            const Bytes count = FromHex(parts[0]), alphas = FromHex(parts[1]);
            std::uint32_t n;
            std::memcpy(&n, count.data(), 4);
            TagManager tags;
            tags.tags.resize(n);
            for (std::uint32_t i = 0; i < n; ++i) tags.tags[i].alpha = alphas[i];
            Check(tags.Save() == FromHex(parts[2]), label + ": the block differs from CTagManager::Save");
        } else if (kind == "tags_load") {
            const Bytes count = FromHex(parts[0]), before = FromHex(parts[1]), block = FromHex(parts[2]),
                        after = FromHex(parts[3]);
            std::uint32_t n;
            std::memcpy(&n, count.data(), 4);
            TagManager tags;
            tags.tags.resize(n);
            for (std::uint32_t i = 0; i < n; ++i) tags.tags[i].alpha = before[i];
            Check(tags.Load(block.data(), block.size()) == block.size(), label + ": the block is not read whole");
            bool equal = true;
            for (std::uint32_t i = 0; i < n; ++i) equal = equal && tags.tags[i].alpha == after[i];
            Check(equal && std::equal(before.begin() + n, before.end(), after.begin() + n),
                  label + ": the alphas differ from CTagManager::Load");
        } else if (kind == "enex_save") {
            EntryExitManager manager;
            EnexFromPack(FromHex(parts[0]), manager);
            const Bytes got = manager.Save(), expected = FromHex(parts[1]);
            Check(got == expected, label + ": the block differs from CEntryExitManager::Save" + FirstDifference(got, expected));
        } else if (kind == "enex_load") {
            const Bytes before = FromHex(parts[0]), block = FromHex(parts[1]), expected = FromHex(parts[2]);
            EntryExitManager manager;
            EnexFromPack(before, manager);
            Check(manager.Load(block.data(), block.size()) == block.size(), label + ": the block is not read whole");
            const Bytes got = EnexToPack(manager, before);
            Check(got == expected, label + ": the state differs from CEntryExitManager::Load" + FirstDifference(got, expected));
        } else if (GlobalsCase<GameLogic>(kind, "gamelogic", parts, label, GameLogicFromPack, GameLogicToPack)) {
        } else if (GlobalsCase<Gangs>(kind, "gangs", parts, label, GangsFromPack, GangsToPack)) {
        } else if (GlobalsCase<PedTypes>(kind, "pedtypes", parts, label, PedTypesFromPack, PedTypesToPack)) {
        } else if (kind == "gangs_initialise") {
            Gangs g;
            GangsFromPack(FromHex(parts[0]), g);
            g.Initialise();
            Check(g.Save() == FromHex(parts[1]), label + ": the gangs differ from CGangs::Initialise");
        } else if (kind == "garages_round_trip") {
            const Bytes block = FromHex(parts[0]), expected = FromHex(parts[1]);
            sa::garages::Garages loaded;
            Check(loaded.Load(block, nullptr), label + ": the block does not load");
            sa::garages::Garages zeroed = loaded;
            zeroed.saveRecords = {}; // the exe's stack bytes are zeros in the fixture
            const Bytes got = zeroed.Save();
            Check(got == expected, label + ": the block differs from CGarages::Load then Save" + FirstDifference(got, expected));
            Check(loaded.Save() == block, label + ": the loaded block is not written back bit for bit");
        } else if (GlobalsCase<CarGenerators>(kind, "cargens", parts, label, CarGeneratorsFromPack, CarGeneratorsToPack)) {
        } else if (kind == "cargens_create") {
            CarGenerators g;
            CarGeneratorsFromPack(FromHex(parts[0]), g);
            const Bytes a = FromHex(parts[1]), result = FromHex(parts[2]), expected = FromHex(parts[3]);
            Cursor c{a};
            const auto now = c.Take<std::uint32_t>();
            std::uint32_t v[14];
            for (auto& x : v) x = c.Take<std::uint32_t>();
            const std::int32_t got = g.CreateCarGenerator(
                Float(v[0]), Float(v[1]), Float(v[2]), Float(v[3]), static_cast<std::int32_t>(v[4]),
                static_cast<std::int16_t>(v[5]), static_cast<std::int16_t>(v[6]), static_cast<std::uint8_t>(v[7]),
                static_cast<std::uint8_t>(v[8]), static_cast<std::uint8_t>(v[9]), static_cast<std::uint16_t>(v[10]),
                static_cast<std::uint16_t>(v[11]), static_cast<std::uint8_t>(v[12]), static_cast<std::uint8_t>(v[13]), now);
            std::int32_t want;
            std::memcpy(&want, result.data(), 4);
            Check(got == want, label + ": the index differs from CreateCarGenerator");
            const Bytes after = CarGeneratorsToPack(g);
            Check(after == expected, label + ": the generators differ from CreateCarGenerator" + FirstDifference(after, expected));
        } else if (GlobalsCase<AudioRadioTrackManager>(kind, "radio", parts, label, RadioFromPack, RadioToPack)) {
        } else if (GlobalsCase<User3dMarkers>(kind, "markers", parts, label, MarkersFromPack, MarkersToPack)) {
        } else if (kind == "jumps_save") {
            StuntJumps j;
            JumpsFromPack(FromHex(parts[0]), j);
            const Bytes got = j.Save(), expected = FromHex(parts[1]);
            Check(got == expected, label + ": the block differs from CStuntJumpManager::Save" + FirstDifference(got, expected));
        } else if (kind == "jumps_load") {
            StuntJumps j;
            JumpsFromPack(FromHex(parts[0]), j);
            const Bytes block = FromHex(parts[1]), expected = FromHex(parts[2]);
            Check(j.Load(block.data(), block.size()) == block.size(), label + ": the block is not read whole");
            const Bytes got = JumpsToPack(j);
            Check(got == expected, label + ": the pool differs from CStuntJumpManager::Load" + FirstDifference(got, expected));
        } else if (kind == "ipls_save") {
            const Bytes got = SaveIpls(IplsFromPack(FromHex(parts[0]))), expected = FromHex(parts[1]);
            Check(got == expected, label + ": the block differs from CIplStore::Save" + FirstDifference(got, expected));
        } else if (kind == "ipls_load") {
            std::vector<IplSaveSlot> slots = IplsFromPack(FromHex(parts[0]));
            const Bytes block = FromHex(parts[1]), expectedState = FromHex(parts[2]);
            const Bytes calls = parts.size() > 3 ? FromHex(parts[3]) : Bytes{};
            const std::vector<IplLoadAction> actions = LoadIpls(block, slots);
            Check(actions.size() == 256, label + ": the block does not load");
            Bytes gotCalls;
            for (std::size_t slot = 0; slot < actions.size(); ++slot) {
                if (actions[slot] == IplLoadAction::None) continue;
                const bool request = actions[slot] == IplLoadAction::RequestAndIgnore;
                gotCalls.push_back(request ? 0 : 1);
                Put(gotCalls, static_cast<std::uint32_t>(25255 + slot));
                gotCalls.push_back(request ? 8 : 0);
                slots[slot].disableDynamicStreaming = true;
                slots[slot].ignoreWhenDeleted = false;
            }
            Check(gotCalls == calls, label + ": the streaming calls differ from CIplStore::Load" + FirstDifference(gotCalls, calls));
            Bytes gotState;
            for (const IplSaveSlot& s : slots) {
                gotState.insert(gotState.end(), {static_cast<std::uint8_t>(s.used), static_cast<std::uint8_t>(s.loaded),
                                                 static_cast<std::uint8_t>(s.disableDynamicStreaming),
                                                 static_cast<std::uint8_t>(s.ignoreWhenDeleted)});
            }
            Check(gotState == expectedState, label + ": the slots differ from CIplStore::Load" + FirstDifference(gotState, expectedState));
        } else if (kind == "paths_save") {
            const PathsPack p = PathsFromPack(FromHex(parts[0]));
            const Bytes got = p.paths.SaveSwitches(), expected = FromHex(parts[1]);
            Check(got == expected, label + ": the block differs from CPathFind::Save" + FirstDifference(got, expected));
        } else if (kind == "paths_load") {
            PathsPack p = PathsFromPack(FromHex(parts[0]));
            const Bytes block = FromHex(parts[1]), expected = FromHex(parts[2]);
            Check(p.paths.LoadSwitches(block.data(), block.size()) == block.size(), label + ": the block is not read whole");
            const Bytes got = PathsToPack(p);
            Check(got == expected, label + ": the switches differ from CPathFind::Load" + FirstDifference(got, expected));
        } else if (kind == "gangwars_save") {
            const GangWarsPack p = GangWarsFromPack(FromHex(parts[0]));
            const Bytes got = p.wars.Save(p.infoCount, p.navigationCount), expected = FromHex(parts[1]);
            Check(got == expected, label + ": the block differs from CGangWars::Save" + FirstDifference(got, expected));
        } else if (kind == "gangwars_load") {
            GangWarsPack p = GangWarsFromPack(FromHex(parts[0]));
            const Bytes block = FromHex(parts[1]), expected = FromHex(parts[2]);
            Check(p.wars.Load(block.data(), block.size()) == block.size(), label + ": the block is not read whole");
            const Bytes got = GangWarsToPack(p);
            Check(got == expected, label + ": the state differs from CGangWars::Load" + FirstDifference(got, expected));
        } else if (kind == "file") {
            SaveGame game;
            for (int block = 0; block < kBlockCount; ++block) {
                game.blocks[block] = FromHex(parts[block]);
            }
            Check(game.Write() == FromHex(parts[kBlockCount]), label + ": the file differs from GenericSave's");
        } else if (kind == "check") {
            Check(CheckDataNotCorrupt(FromHex(parts[1])) == (parts[0] == "1"), label + ": the checksum verdict differs");
        } else if (kind == "real_file") {
            realFile = FromHex(parts[1]);
            Check(CheckDataNotCorrupt(realFile) == (parts[0] == "1"), label + ": the checksum verdict differs");
            Check(ReadSlotInfo(realFile).state == SlotInfo::State::Valid, label + ": the slot is not valid");
        } else if (kind == "real_blocks") {
            SaveGame game;
            std::string error;
            Check(game.Parse(realFile, &error), label + ": " + error);
            for (int block = 0; block < kBlockCount; ++block) {
                Check(game.blocks[block] == FromHex(parts[block]),
                      label + ": block " + BlockName(block) + " is not cut where its tag is");
            }
            Check(game.Write() == realFile, label + ": the file written back differs");
            // The blocks the port loads into its systems come back from them unchanged.
            Restart restart;
            Check(game.LoadRestart(restart), label + ": the restart block does not load");
            Check(restart.Save() == game.blocks[kRestart], label + ": the restart block differs after a round trip");
            TheZones zones;
            Check(game.LoadZones(zones), label + ": the zones block does not load");
            Check(zones.Save() == game.blocks[kZones], label + ": the zones block differs after a round trip");
            TagManager tags;
            std::uint32_t tagCount = 0;
            std::memcpy(&tagCount, game.blocks[kTags].data(), 4);
            tags.tags.resize(tagCount);
            Check(game.LoadTags(tags), label + ": the tags block does not load");
            Check(tags.Save() == game.blocks[kTags], label + ": the tags block differs after a round trip");
            // The pool of a map whose used slots are the ones the block names.
            EntryExitManager enex;
            auto& pool = enex.MutableEntryExits();
            pool.assign(400, EntryExit{});
            for (EntryExit& e : pool) e.deleted = true;
            {
                const Bytes& b = game.blocks[kEntryExits];
                std::int32_t position = 0;
                std::memcpy(&position, b.data(), 4);
                for (std::size_t at = 4 + 2 * static_cast<std::size_t>(std::max(position, 0)); at + 2 <= b.size(); at += 6) {
                    std::int16_t index;
                    std::memcpy(&index, b.data() + at, 2);
                    if (index < 0) break;
                    pool[static_cast<std::size_t>(index)].deleted = false;
                }
            }
            Check(game.LoadEntryExits(enex), label + ": the entry-exits block does not load");
            Check(enex.Save() == game.blocks[kEntryExits], label + ": the entry-exits block differs after a round trip");
            GameLogic logic;
            Check(game.LoadGameLogic(logic), label + ": the game logic block does not load");
            Check(logic.Save() == game.blocks[kGameLogic], label + ": the game logic block differs after a round trip");
            sa::garages::Garages garageSystem;
            Check(game.LoadGarages(garageSystem, nullptr), label + ": the garages block does not load");
            Check(garageSystem.Save() == game.blocks[kGarages], label + ": the garages block differs after a round trip");
            CarGenerators carGenerators;
            Check(game.LoadCarGenerators(carGenerators), label + ": the car generators block does not load");
            Check(carGenerators.Save() == game.blocks[kCarGenerators], label + ": the car generators block differs after a round trip");
            AudioRadioTrackManager radio;
            Check(game.LoadRadioTracks(radio), label + ": the radio block does not load");
            Check(radio.Save() == game.blocks[kRadioTracks], label + ": the radio block differs after a round trip");
            User3dMarkers markers;
            Check(game.LoadUser3dMarkers(markers), label + ": the user markers block does not load");
            Check(markers.Save() == game.blocks[kUser3dMarkers], label + ": the user markers block differs after a round trip");
            StuntJumps jumps;
            Check(game.LoadStuntJumps(jumps), label + ": the stunt jumps block does not load");
            Check(jumps.Save() == game.blocks[kStuntJumps], label + ": the stunt jumps block differs after a round trip");
            PathFind paths;
            Check(paths.LoadSwitches(game.blocks[kPaths].data(), game.blocks[kPaths].size()) == game.blocks[kPaths].size(),
                  label + ": the paths block does not load");
            Check(paths.SaveSwitches() == game.blocks[kPaths], label + ": the paths block differs after a round trip");
            PedTypes pedTypes;
            Check(game.LoadPedTypes(pedTypes), label + ": the ped types block does not load");
            Check(pedTypes.Save() == game.blocks[kPedTypes], label + ": the ped types block differs after a round trip");
            Gangs gangs;
            Check(game.LoadGangs(gangs), label + ": the gangs block does not load");
            Check(gangs.Save() == game.blocks[kGangs], label + ": the gangs block differs after a round trip");
            GangWars wars;
            Check(game.LoadGangWars(wars), label + ": the gang wars block does not load");
            Check(wars.Save(static_cast<std::int32_t>(zones.ZoneInfos().size()),
                            static_cast<std::int32_t>(zones.NavigationZones().size())) == game.blocks[kGangWars],
                  label + ": the gang wars block differs after a round trip");
            std::cout << "real saved game: restart " << restart.numberOfHospitalRestarts << '+' << restart.numberOfPoliceRestarts
                      << " points, " << zones.NavigationZones().size() << " zones, " << tagCount << " tags\n";
            std::cout << "a real saved game (" << game.blocks[kScripts].size()
                      << " bytes of scripts) parsed and written back bit for bit\n";
        } else {
            Check(false, "unknown fixture line " + kind);
        }
    }
    std::cout << cases << " executable cases\n";
    return 0;
}

}

int main(int argc, char** argv) {
    Behavior();
    if (argc > 1) {
        if (const int result = Fixture(argv[1])) {
            return result;
        }
    }
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "save game checks passed\n";
    return 0;
}
