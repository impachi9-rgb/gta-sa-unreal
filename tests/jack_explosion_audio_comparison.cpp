#include "AudioJackExplosion.h"
#include "AudioSoundManager.h"
#include "ExeTablesForTests.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// The car jack, car door and explosion sound decisions (docs/notes/audio-jack-explosion.ru.md)
// against the gta_sa.exe 1.0 US run of tools/prepare_jack_explosion_audio_oracle.py, bit for bit.
// Calls are compared per kind (bank queries, loads, random numbers, probabilities, sounds), each
// in its order.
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

std::string Hex(std::uint32_t bits) {
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(8) << bits;
    return out.str();
}

std::uint32_t ParseHex(const std::string& text) { return static_cast<std::uint32_t>(std::stoul(text, nullptr, 16)); }

float EventVolume(std::int32_t seed, std::int32_t event) {
    return static_cast<float>(static_cast<std::int8_t>((event * 37 + seed * 101 + 11) % 61 - 40));
}

const sa::Vector3 kPed{12.5f, -340.25f, 7.125f};

// Tokens grouped by their kind letter, in order.
using Calls = std::map<char, std::vector<std::string>>;

Calls Group(const std::vector<std::string>& tokens) {
    Calls calls;
    for (const std::string& token : tokens) {
        if (token.size() > 2 && token[1] == ':') {
            calls[token[0]].push_back(token.substr(2));
        }
    }
    return calls;
}

std::string SoundToken(const sa::AudioPlayParams& p, bool tagged, const sa::Vector3* at, bool registered) {
    std::ostringstream out;
    out << p.bankSlot << ',' << p.soundId << ',' << Hex(Bits(p.volume)) << ',' << Hex(Bits(p.rollOff)) << ','
        << Hex(Bits(p.speed)) << ',' << Hex(Bits(p.doppler)) << ',' << static_cast<int>(p.frameDelay) << ',' << p.flags
        << ',' << Hex(Bits(p.speedVariance)) << ',' << p.playTime << ',';
    if (tagged) {
        out << p.event << ',' << Hex(Bits(p.clientVariable));
    } else {
        out << "-,-";
    }
    if (at && p.position.x == at->x && p.position.y == at->y && p.position.z == at->z) {
        out << ",at";
    } else {
        out << ',' << Hex(Bits(p.position.x)) << ',' << Hex(Bits(p.position.y)) << ',' << Hex(Bits(p.position.z));
    }
    out << ',' << (registered ? 1 : 0);
    return out.str();
}

void Compare(const std::string& line, Calls expected, Calls actual, std::string ignore = "") {
    for (char kind : ignore) {
        expected.erase(kind);
        actual.erase(kind);
    }
    if (expected == actual) {
        return;
    }
    if (failures < 40) {
        std::cerr << "FAILED: " << line << "\n   port:";
        for (const auto& [kind, tokens] : actual) {
            for (const std::string& token : tokens) {
                std::cerr << ' ' << kind << ':' << token;
            }
        }
        std::cerr << '\n';
    }
    ++failures;
}

sa::AudioBankLoadedQuery Asking(std::vector<std::string>& asked, std::function<bool(int, int)> state) {
    return [&asked, state](std::int16_t bank, std::int16_t slot) {
        asked.push_back("A:" + std::to_string(bank) + ',' + std::to_string(slot));
        return state(bank, slot);
    };
}

void Loads(std::vector<std::string>& out, const sa::AudioEventPlan& plan) {
    for (const sa::AudioBankLoad& load : plan.loads) {
        out.push_back("L:" + std::to_string(load.bank) + ',' + std::to_string(load.slot));
    }
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc < 2) {
        std::cerr << "usage: jack_explosion_audio_comparison <fixture>\n";
        return 2;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "cannot read " << argv[1] << '\n';
        return 2;
    }
    std::map<std::string, int> cases;
    std::string line;
    while (std::getline(fixture, line)) {
        if (line.empty()) {
            continue;
        }
        const std::size_t bar = line.find(" | ");
        std::istringstream in(line.substr(0, bar));
        std::vector<std::string> expectedTokens;
        if (bar != std::string::npos) {
            std::istringstream out(line.substr(bar + 3));
            for (std::string token; out >> token;) {
                expectedTokens.push_back(token);
            }
        }
        const Calls expected = Group(expectedTokens);
        std::string kind;
        in >> kind;
        std::vector<std::string> port;
        if (kind == "drag") {
            int group, door, player, driver;
            in >> group >> door >> player >> driver;
            const std::int32_t event = sa::CarSlowBeDraggedOutAudioEvent(static_cast<std::uint8_t>(group), door);
            if (event != 0) {
                std::ostringstream token;
                token << "E:" << std::hex << event;
                port.push_back(token.str());
            }
            // The subtask (T) is the task code's, not ported here; the event is what matters.
            Compare(line, expected, Group(port), "T");
        } else if (kind == "jack") {
            std::int32_t event, tune, weapons, feet, seed;
            std::uint32_t time;
            in >> event >> time >> tune >> weapons >> feet >> seed;
            int rands = 0;
            const auto random = [&](std::int32_t low, std::int32_t high) {
                const std::int32_t value = low + (rands++ * 7 + seed) % (high - low + 1);
                port.push_back("R:" + std::to_string(low) + ',' + std::to_string(high) + ',' + std::to_string(value));
                return value;
            };
            const auto state = [&](int bank, int slot) {
                return bank == 143 && slot == 5 ? weapons != 0 : bank == 0 && slot == 41 ? feet != 0 : false;
            };
            const sa::AudioEventPlan plan = sa::AudioPlanPedJacked(event, EventVolume(seed, event), time, tune != 0,
                                                                   Asking(port, state), random);
            Loads(port, plan);
            for (sa::AudioPlayParams p : plan.sounds) {
                // HandlePedJacked's caller (AudioPedEntity) starts each sound at the ped, registered.
                p.position = kPed;
                port.push_back("S:" + SoundToken(p, true, &kPed, true));
            }
            Compare(line, expected, Group(port));
        } else if (kind == "pedupd") {
            std::int32_t event, position;
            std::string client;
            std::uint32_t time;
            in >> event >> client >> time >> position;
            sa::AudioSound sound;
            sound.event = event;
            sound.clientVariable = Float(ParseHex(client));
            sound.speed = 0.0f;
            sa::AudioPedDelayedSoundStarts(sound, static_cast<std::int16_t>(position), time);
            if (expectedTokens.size() != 1 || expectedTokens[0] != Hex(Bits(sound.speed))) {
                Compare(line, {{'X', expectedTokens}}, {{'X', {Hex(Bits(sound.speed))}}});
            }
        } else if (kind == "door") {
            std::int32_t event, doorType, banks, seed;
            in >> event >> doorType >> banks >> seed;
            const auto state = [&](int bank, int slot) {
                const int bit = bank == 138 && slot == 19 ? 1 : bank == 39 && slot == 2 ? 2 : bank == 27 && slot == 3 ? 4 : 0;
                return (banks & bit) != 0;
            };
            const auto volume = [&](std::int32_t row) { return EventVolume(seed, row); };
            const sa::Vector3 vehicle{-1520.75f, 683.5f, 7.1875f};
            const sa::AudioEventPlan plan = sa::AudioPlanVehicleDoorEvent(event, static_cast<std::int8_t>(doorType), volume,
                                                                          Asking(port, state));
            Loads(port, plan);
            for (sa::AudioPlayParams p : plan.sounds) {
                p.position = vehicle; // AudioVehicleEntity::AddAudioEvent: the vehicle's position
                port.push_back("S:" + SoundToken(p, false, &vehicle, false));
            }
            Compare(line, expected, Group(port));
        } else if (kind == "expl") {
            std::int32_t event, loaded, index, prob, seed;
            std::string volume, rx, ry, rz;
            in >> event >> loaded >> index >> volume >> rx >> ry >> rz >> prob >> seed;
            sa::AudioExplosionInputs inputs;
            inputs.eventVolume = EventVolume(seed, sa::audio_event::kExplosion);
            inputs.relativeToCamera = {Float(ParseHex(rx)), Float(ParseHex(ry)), Float(ParseHex(rz))};
            inputs.distanceAttenuation = [](float d) { return sa::AudioEnvironment::GetDistanceAttenuation(d); };
            inputs.resolveProbability = [&](float p) {
                port.push_back("P:" + Hex(Bits(p)));
                return prob != 0;
            };
            std::vector<sa::AudioPlayParams> requested;
            inputs.request = [&](const sa::AudioPlayParams& p) { requested.push_back(p); };
            const auto state = [&](int bank, int slot) { return bank == 52 && slot == 4 ? loaded != 0 : true; };
            auto speedIndex = static_cast<std::int8_t>(index);
            const sa::AudioEventPlan plan = sa::AudioPlanExplosion(event, kPed, Float(ParseHex(volume)), speedIndex, inputs,
                                                                   Asking(port, state));
            Loads(port, plan);
            if (requested.size() != plan.sounds.size()) {
                port.push_back("S:request-mismatch");
            }
            for (const sa::AudioPlayParams& p : requested) {
                port.push_back("S:" + SoundToken(p, false, &kPed, false));
            }
            port.push_back("I:" + std::to_string(speedIndex));
            Compare(line, expected, Group(port));
        } else if (kind == "explupd") {
            std::string volume;
            std::int32_t position;
            in >> volume >> position;
            sa::AudioSound sound;
            sound.volume = Float(ParseHex(volume));
            sa::AudioExplosionUpdateParameters(sound, static_cast<std::int16_t>(position));
            if (expectedTokens.size() != 1 || expectedTokens[0] != Hex(Bits(sound.volume))) {
                Compare(line, {{'X', expectedTokens}}, {{'X', {Hex(Bits(sound.volume))}}});
            }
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
