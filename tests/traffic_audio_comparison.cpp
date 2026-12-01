#include "AudioVehicle.h"
#include "CarHorn.h"
#include "PathFind.h"
#include "ExeTablesForTests.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// The traffic's dummy engine sound slots and states, the player's engine, the AI horn and its audio pattern
// (docs/notes/traffic-audio.ru.md) against the gta_sa.exe 1.0 US run of
// tools/prepare_traffic_audio_oracle.py, bit for bit and call for call, in order.
namespace {

int failures{};

std::uint32_t Bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return bits;
}

float Float(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

std::string Hex(float value) {
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(8) << Bits(value);
    return out.str();
}

float ParseFloat(const std::string& text) { return Float(static_cast<std::uint32_t>(std::stoul(text, nullptr, 16))); }

std::vector<std::string> Split(const std::string& text, char separator) {
    std::vector<std::string> parts;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, separator)) {
        parts.push_back(part);
    }
    return parts;
}

void Compare(const std::string& line, const std::vector<std::string>& expected, const std::vector<std::string>& actual) {
    if (expected == actual) {
        return;
    }
    if (failures < 30) {
        std::cerr << "FAILED: " << line << "\n   port:";
        for (const std::string& token : actual) {
            std::cerr << ' ' << token;
        }
        std::cerr << '\n';
    }
    ++failures;
}

struct Step {
    bool loaded{}, fail{};
    std::int16_t request{};
    std::array<std::int16_t, 10> table{};
};

class Sink final : public sa::AudioDummyEngineSink {
public:
    std::vector<std::string>* out{};
    const Step* step{};
    std::array<bool, 12> present{};
    std::array<float, 12> speed{}, volume{};
    bool gear{};

    std::int16_t RequestBankSlot(std::int16_t bank) override {
        out->push_back("Q:" + std::to_string(bank));
        return step->request;
    }
    std::int16_t DummySlotBank(std::int16_t index) const override { return step->table[static_cast<std::size_t>(index)]; }
    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override {
        out->push_back("A:" + std::to_string(static_cast<std::uint16_t>(bank)) + ',' +
                       std::to_string(static_cast<std::uint16_t>(slot)));
        return step->loaded;
    }
    void StartEngineEvent() override { out->push_back("E:67"); }
    bool HasEngineSound(int type) const override { return present[static_cast<std::size_t>(type)]; }
    void SetEngineSound(int type, float s, float v) override {
        speed[static_cast<std::size_t>(type)] = s;
        volume[static_cast<std::size_t>(type)] = v;
    }
    bool PlayEngineSound(int type, std::int16_t slot, std::int16_t sfx, float rollOff, float s, float v) override {
        // The entity's sound: doppler 1, flags 4 (SOUND_REQUEST_UPDATES).
        out->push_back("S:" + std::to_string(slot) + ',' + std::to_string(sfx) + ',' + Hex(v) + ',' + Hex(rollOff) + ',' +
                       Hex(s) + ',' + Hex(1.0f) + ",4");
        if (step->fail) {
            return false;
        }
        present[static_cast<std::size_t>(type)] = true;
        SetEngineSound(type, s, v);
        return true;
    }
    void StopEngineSound(int type) override {
        out->push_back("X:" + std::to_string(type));
        present[static_cast<std::size_t>(type)] = false;
    }
    void AudioChangingGear() override { gear = true; }
};

// The scripted world of a player engine step.
struct PlayerStep {
    bool dummyLoaded{}, playerLoaded{}, air{}, fail{};
    std::int16_t length{};
};

class PlayerSink final : public sa::AudioPlayerEngineSink {
public:
    std::vector<std::string>* out{};
    const PlayerStep* step{};
    std::array<bool, 12> present{};
    std::array<float, 12> speed{}, volume{};
    std::array<std::int16_t, 12> length{};
    bool gear{};

    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override {
        out->push_back("A:" + std::to_string(static_cast<std::uint16_t>(bank)) + ',' +
                       std::to_string(static_cast<std::uint16_t>(slot)));
        return slot == 40 ? step->playerLoaded : step->dummyLoaded;
    }
    void StartEngineEvent() override { out->push_back("E:67"); }
    bool ExtraAirResistance() override {
        out->push_back(std::string("W:") + (step->air ? "1" : "0"));
        return step->air;
    }
    bool HasEngineSound(int type) const override { return present[static_cast<std::size_t>(type)]; }
    std::int16_t EngineSoundLength(int type) const override { return length[static_cast<std::size_t>(type)]; }
    void SetEngineSound(int type, float s, float v) override {
        speed[static_cast<std::size_t>(type)] = s;
        volume[static_cast<std::size_t>(type)] = v;
    }
    void PlayEngineSound(int type, const sa::AudioPlayParams& p) override {
        out->push_back("S:" + std::to_string(p.bankSlot) + ',' + std::to_string(p.soundId) + ',' + Hex(p.volume) + ',' +
                       Hex(p.rollOff) + ',' + Hex(p.speed) + ',' + Hex(p.doppler) + ',' + std::to_string(p.flags) + ',' +
                       std::to_string(p.playTime));
        const auto i = static_cast<std::size_t>(type);
        present[i] = !step->fail;
        if (present[i]) {
            SetEngineSound(type, p.speed, p.volume);
            length[i] = step->length;
        }
    }
    void StopEngineSound(int type) override {
        out->push_back("X:" + std::to_string(type));
        present[static_cast<std::size_t>(type)] = false;
    }
    void AudioChangingGear() override { gear = true; }
};

std::vector<std::string> Tokens(const std::string& text) {
    std::vector<std::string> tokens;
    std::istringstream in(text);
    for (std::string token; in >> token;) {
        tokens.push_back(token);
    }
    return tokens;
}

sa::PathNodeAddress Address(int area, int node) {
    return {static_cast<std::uint16_t>(area), static_cast<std::uint16_t>(node)};
}

// The graph after the pilot's nodes: count, then per area its index, nodes, links, navigation
// links and navigation flags.
void ReadGraph(std::istringstream& in, std::array<sa::PathArea, 64>& areas) {
    int count;
    in >> count;
    for (int a = 0; a < count; ++a) {
        std::string name, nodes, links, naviLinks, navi;
        in >> name >> nodes >> links >> naviLinks >> navi;
        sa::PathArea& area = areas[static_cast<std::size_t>(std::stoi(name.substr(1)))];
        area.loaded = true;
        const auto pairs = [](const std::string& text) {
            std::vector<std::pair<long long, long long>> out;
            if (text == "-") {
                return out;
            }
            for (const std::string& item : Split(text, ';')) {
                const auto two = Split(item, ',');
                out.emplace_back(std::stoll(two[0]), std::stoll(two[1]));
            }
            return out;
        };
        const auto singles = [](const std::string& text) {
            std::vector<long long> out;
            if (text != "-") {
                for (const std::string& item : Split(text, ';')) {
                    out.push_back(std::stoll(item));
                }
            }
            return out;
        };
        for (const auto& [base, flags] : pairs(nodes)) {
            sa::PathNode node;
            node.baseLink = static_cast<std::int16_t>(base);
            node.flags = static_cast<std::uint32_t>(flags);
            area.nodes.push_back(node);
        }
        for (const auto& [la, ln] : pairs(links)) {
            area.links.push_back(Address(static_cast<int>(la), static_cast<int>(ln)));
        }
        for (const long long n : singles(naviLinks)) {
            area.navigationLinks.push_back(static_cast<std::uint16_t>(n));
        }
        for (const long long f : singles(navi)) {
            sa::PathNavigationNode node;
            node.flags = static_cast<std::uint16_t>(f);
            area.navigation.push_back(node);
        }
    }
}

void Horn(std::vector<std::string>& port, const sa::VehicleHorn& horn) {
    port.push_back("C:" + std::to_string(horn.hornCounter) + ',' + std::to_string(horn.carHornTimer));
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc < 2) {
        std::cerr << "usage: traffic_audio_comparison <fixture>\n";
        return 2;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "cannot read " << argv[1] << '\n';
        return 2;
    }
    std::map<std::string, int> cases;
    sa::AudioDummyEngine engine;
    sa::AudioDummyEngineInputs inputs;
    Sink sink;
    sa::AudioPlayerEngine player;
    sa::AudioPlayerEngineInputs playerIn;
    PlayerSink playerSink;
    std::string line;
    while (std::getline(fixture, line)) {
        if (line.empty()) {
            continue;
        }
        const std::size_t bar = line.find(" |");
        std::istringstream in(line.substr(0, bar));
        const std::vector<std::string> expected = Tokens(bar == std::string::npos ? "" : line.substr(bar + 2));
        std::vector<std::string> port;
        std::string kind;
        in >> kind;
        if (kind == "slots") {
            int next;
            std::string table, ops;
            in >> next >> table >> ops;
            sa::AudioVehicleShared shared;
            const auto values = Split(table, ',');
            for (std::size_t i = 0; i < 10; ++i) {
                shared.dummySlots[i] = {static_cast<std::int16_t>(std::stoi(values[2 * i])),
                                        static_cast<std::int16_t>(std::stoi(values[2 * i + 1]))};
            }
            shared.nextDummySlot = static_cast<std::int16_t>(next);
            const auto load = [&port](std::int16_t bank, std::int16_t slot) {
                port.push_back("L:" + std::to_string(static_cast<std::uint16_t>(bank)) + ',' +
                               std::to_string(static_cast<std::uint16_t>(slot)));
            };
            for (const std::string& op : Split(ops, ',')) {
                const auto value = static_cast<std::int16_t>(std::stoi(op.substr(1)));
                if (op[0] == 'S') {
                    shared.StoppedUsingBankSlot(value);
                    port.push_back("O:-");
                } else {
                    const std::int16_t result = op[0] == 'R' ? shared.RequestBankSlot(value, load) : shared.DemandBankSlot(value, load);
                    port.push_back("O:" + std::to_string(result));
                }
            }
            std::string after = "T:";
            for (const auto& slot : shared.dummySlots) {
                after += std::to_string(slot.bank) + ',' + std::to_string(slot.refs) + ',';
            }
            port.push_back(after + std::to_string(shared.nextDummySlot));
            Compare(line, expected, port);
        } else if (kind == "dummy") {
            int model, bank, slot, state;
            std::string fadeIn, fadeOut, offset, general;
            in >> model >> bank >> slot >> state >> fadeIn >> fadeOut >> offset >> general;
            engine = {static_cast<std::uint8_t>(state), ParseFloat(fadeIn), ParseFloat(fadeOut), static_cast<std::int16_t>(slot),
                      static_cast<std::int16_t>(bank)};
            inputs = {};
            inputs.modelId = model;
            inputs.volumeOffset = ParseFloat(offset);
            inputs.generalVolume = ParseFloat(general);
            sink = Sink{};
        } else if (kind == "step") {
            int engineOn, gearbox, status, drowning, towing, loaded, request, fail;
            std::string speed, maxVelocity, table;
            in >> engineOn >> speed >> maxVelocity >> gearbox >> status >> drowning >> towing >> loaded >> table >> request >> fail;
            Step step;
            step.loaded = loaded != 0;
            step.fail = fail != 0;
            step.request = static_cast<std::int16_t>(request);
            const auto banks = Split(table, ',');
            for (std::size_t i = 0; i < 10; ++i) {
                step.table[i] = static_cast<std::int16_t>(std::stoi(banks[i]));
            }
            inputs.engineOn = engineOn != 0;
            inputs.speed = ParseFloat(speed);
            inputs.maxVelocity = ParseFloat(maxVelocity);
            inputs.hasTransmission = gearbox != 0;
            inputs.abandoned = status == 4;
            inputs.drowning = drowning != 0;
            inputs.towing = towing != 0;
            sink.out = &port;
            sink.step = &step;
            sink.gear = false;
            sa::AudioProcessDummyVehicleEngine(engine, inputs, sink);
            if (sink.gear) {
                port.push_back("G");
            }
            for (int type : {1, 2}) {
                if (sink.present[static_cast<std::size_t>(type)]) {
                    port.push_back("V:" + std::to_string(type) + ',' + Hex(sink.speed[static_cast<std::size_t>(type)]) + ',' +
                                   Hex(sink.volume[static_cast<std::size_t>(type)]));
                }
            }
            port.push_back("F:" + std::to_string(engine.state) + ',' + Hex(engine.fadeIn) + ',' + Hex(engine.fadeOut) + ',' +
                           std::to_string(engine.slot));
            Compare(line, expected, port);
        } else if (kind == "player") {
            int model, soundType, single, state, gear, slot, frames, percent, stoppedPosition, nitro, gearCount;
            int dummyBank, playerBank;
            std::uint32_t vehicleType, untilAcc, untilCrz, stoppedTime;
            std::string cruise, general, offset, nitroLevel, maxVelocity, gears;
            in >> model >> soundType >> vehicleType >> single >> state >> gear >> cruise >> untilAcc >> untilCrz >> general >>
                offset >> dummyBank >> playerBank >> slot >> frames >> percent >> stoppedTime >> stoppedPosition >> nitro >>
                nitroLevel >> gearCount >> maxVelocity >> gears;
            player = {};
            player.state = static_cast<std::uint8_t>(state);
            player.accelGear = static_cast<std::uint8_t>(gear);
            player.cruiseCount = ParseFloat(cruise);
            player.singleGear = single != 0;
            player.cruiseToAccelUntil = untilAcc;
            player.accelToCruiseUntil = untilCrz;
            player.dummyBank = static_cast<std::int16_t>(dummyBank);
            player.playerBank = static_cast<std::int16_t>(playerBank);
            player.slot = static_cast<std::int16_t>(slot);
            player.framesSinceLoop = static_cast<std::int16_t>(frames);
            player.stoppedPercent = static_cast<std::int16_t>(percent);
            player.stoppedTime = stoppedTime;
            player.stoppedPosition = static_cast<std::int16_t>(stoppedPosition);
            playerIn = {};
            playerIn.modelId = model;
            playerIn.soundType = static_cast<std::int8_t>(soundType);
            playerIn.vehicleType = vehicleType;
            playerIn.generalVolume = ParseFloat(general);
            playerIn.volumeOffset = ParseFloat(offset);
            playerIn.nitroSound = nitro != 0;
            playerIn.nitroLevel = ParseFloat(nitroLevel);
            playerIn.numberOfGears = static_cast<std::uint8_t>(gearCount);
            playerIn.maxVelocity = ParseFloat(maxVelocity);
            const auto values = Split(gears, ',');
            for (std::size_t g = 0; g < 6; ++g) {
                playerIn.gears[g] = {ParseFloat(values[3 * g]), ParseFloat(values[3 * g + 1]), ParseFloat(values[3 * g + 2])};
            }
            playerSink = PlayerSink{};
        } else if (kind == "pstep") {
            int engineOn, handbrake, drowning, towing, gear, wheels, boost, accel, brake, position, dummyLoaded, playerLoaded,
                air, fail, length;
            std::uint32_t time;
            std::string speed, previous, moveZ, spin, lean;
            in >> engineOn >> handbrake >> drowning >> towing >> speed >> previous >> moveZ >> gear >> spin >> wheels >> lean >>
                boost >> accel >> brake >> time >> position >> dummyLoaded >> playerLoaded >> air >> fail >> length;
            PlayerStep step;
            step.dummyLoaded = dummyLoaded != 0;
            step.playerLoaded = playerLoaded != 0;
            step.air = air != 0;
            step.fail = fail != 0;
            step.length = static_cast<std::int16_t>(length);
            playerIn.engineOn = engineOn != 0;
            playerIn.handbrake = handbrake != 0;
            playerIn.drowning = drowning != 0;
            playerIn.towing = towing != 0;
            playerIn.speed = ParseFloat(speed);
            playerIn.previousSpeed = ParseFloat(previous);
            playerIn.moveSpeedZ = ParseFloat(moveZ);
            playerIn.currentGear = static_cast<std::uint8_t>(gear);
            playerIn.wheelSpin = ParseFloat(spin);
            playerIn.driveWheelsOnGround = static_cast<std::uint8_t>(wheels);
            playerIn.bikeLean = ParseFloat(lean);
            playerIn.bikeBoost = boost != 0;
            playerIn.accelerate = static_cast<std::int16_t>(accel);
            playerIn.brake = static_cast<std::int16_t>(brake);
            playerIn.timeMs = time;
            if (playerSink.present[4]) {
                sa::AudioNoteAccelerationPosition(player, static_cast<std::int16_t>(position)); // UpdateParameters
            }
            playerSink.out = &port;
            playerSink.step = &step;
            playerSink.gear = false;
            sa::AudioProcessPlayerVehicleEngine(player, playerIn, playerSink);
            if (playerSink.gear) {
                port.push_back("G");
            }
            for (std::size_t type = 1; type <= 5; ++type) {
                if (playerSink.present[type]) {
                    port.push_back("V:" + std::to_string(type) + ',' + Hex(playerSink.speed[type]) + ',' +
                                   Hex(playerSink.volume[type]));
                }
            }
            port.push_back("P:" + std::to_string(player.state) + ',' + std::to_string(player.accelGear) + ',' +
                           Hex(player.cruiseCount) + ',' + std::to_string(player.cruiseToAccelUntil) + ',' +
                           std::to_string(player.accelToCruiseUntil) + ',' + std::to_string(player.accelPosition) + ',' +
                           std::to_string(player.accelPositionBefore) + ',' + std::to_string(player.framesSinceLoop) + ',' +
                           std::to_string(player.stoppedPercent) + ',' + std::to_string(player.stoppedTime) + ',' +
                           std::to_string(player.stoppedPosition));
            Compare(line, expected, port);
        } else if (kind == "horn") {
            int stopped, alarm, status, pattern, value;
            std::uint32_t counter;
            in >> stopped >> alarm >> status >> counter >> pattern >> value;
            sa::VehicleHorn horn;
            horn.alarmState = static_cast<std::int16_t>(alarm);
            horn.hornCounter = counter;
            horn.hornPattern = static_cast<std::uint8_t>(pattern);
            const bool on = sa::AudioGetHornState(horn, static_cast<std::uint8_t>(status), stopped != 0,
                                                  [&](std::int32_t min, std::int32_t max) {
                                                      port.push_back("R:" + std::to_string(min) + ',' + std::to_string(max) +
                                                                     ',' + std::to_string(value));
                                                      return value;
                                                  });
            port.push_back("H:" + std::to_string(on ? 1 : 0) + ',' + std::to_string(horn.hornCounter) + ',' +
                           std::to_string(horn.hornPattern));
            Compare(line, expected, port);
        } else if (kind == "carhorn") {
            int alarm, status, timer, driver, flags, rand;
            std::uint32_t counter;
            in >> alarm >> status >> counter >> timer >> driver >> flags >> rand;
            sa::VehicleHorn horn;
            horn.alarmState = static_cast<std::int16_t>(alarm);
            horn.hornCounter = counter;
            horn.carHornTimer = static_cast<std::uint8_t>(timer);
            const sa::CarHornResult result =
                sa::CarHorn::PlayCarHorn(horn, static_cast<std::uint8_t>(status), driver != 0, (flags & 1) != 0, [&] {
                    port.push_back("D:" + std::to_string(rand));
                    return rand;
                });
            if (result.driverSays) {
                port.push_back("Y:16");
            }
            Horn(port, horn);
            Compare(line, expected, port);
        } else if (kind == "light" || kind == "honk") {
            int status, ca, cn, na, nn, pa, pn;
            in >> status >> ca >> cn >> na >> nn >> pa >> pn;
            std::array<sa::PathArea, 64> areas{};
            ReadGraph(in, areas);
            sa::AutoPilot pilot;
            pilot.currentNode = Address(ca, cn);
            pilot.nextNode = Address(na, nn);
            pilot.previousNode = Address(pa, pn);
            if (kind == "light") {
                const bool stopped = sa::CarHorn::HasCarStoppedBecauseOfLight(areas, pilot, static_cast<std::uint8_t>(status));
                port.push_back(std::string("B:") + (stopped ? "1" : "0"));
            } else {
                int timer, driver, flags, rand;
                std::uint32_t counter;
                in >> counter >> timer >> driver >> flags >> rand;
                pilot.honkAtCar = (flags & 1) != 0;
                pilot.honkAtPed = (flags & 2) != 0;
                sa::VehicleHorn horn;
                horn.hornCounter = counter;
                horn.carHornTimer = static_cast<std::uint8_t>(timer);
                const sa::CarHornResult result = sa::CarHorn::PlayHornIfNecessary(
                    areas, horn, pilot, static_cast<std::uint8_t>(status), driver != 0, [&] {
                        port.push_back("D:" + std::to_string(rand));
                        return rand;
                    });
                if (result.driverSays) {
                    port.push_back("Y:16");
                }
                Horn(port, horn);
            }
            Compare(line, expected, port);
        } else {
            std::cerr << "bad fixture line: " << line << '\n';
            return 2;
        }
        ++cases[kind];
    }
    if (cases.empty()) {
        std::cerr << "the fixture holds no cases\n";
        return 2;
    }
    for (const auto& [kind, count] : cases) {
        std::cout << count << ' ' << kind << ", ";
    }
    std::cout << failures << " failures\n";
    return failures ? 1 : 0;
}
