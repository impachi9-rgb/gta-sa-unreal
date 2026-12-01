#include "AudioVehiclePedHit.h"
#include "AudioSoundManager.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// The sounds of a vehicle hitting a ped (docs/notes/audio-vehicle-ped-hit.ru.md) against the
// gta_sa.exe 1.0 US run of tools/prepare_vehicle_ped_hit_audio_oracle.py, bit for bit. Calls are
// compared per kind (bank queries, event queries, random numbers, sounds), each in its order, and
// the order of random numbers and sounds together.
namespace {

int failures{};

std::uint32_t Bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return bits;
}

std::string Hex(std::uint32_t bits) {
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(8) << bits;
    return out.str();
}

float EventVolume(std::int32_t seed, std::int32_t event) {
    return static_cast<float>(static_cast<std::int8_t>((event * 37 + seed * 101 + 11) % 61 - 40));
}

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

// A sound as the request sees it; the entity and the vehicle's position are the caller's
// (AudioVehiclePedHitEvent), so they are set here as it sets them.
std::string SoundToken(const sa::AudioPlayParams& p) {
    std::ostringstream out;
    out << p.bankSlot << ',' << p.soundId << ',' << Hex(Bits(p.volume)) << ',' << Hex(Bits(p.rollOff)) << ','
        << Hex(Bits(p.speed)) << ',' << Hex(Bits(p.doppler)) << ',' << static_cast<int>(p.frameDelay) << ',' << p.flags
        << ',' << Hex(Bits(p.speedVariance)) << ',' << p.playTime << ',' << p.event << ",at,1";
    return out.str();
}

void Report(const std::string& line, const std::vector<std::string>& port) {
    if (failures < 40) {
        std::cerr << "FAILED: " << line << "\n   port:";
        for (const std::string& token : port) {
            std::cerr << ' ' << token;
        }
        std::cerr << '\n';
    }
    ++failures;
}

float FromHex(const std::string& text) {
    const std::uint32_t bits = static_cast<std::uint32_t>(std::stoul(text, nullptr, 16));
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

// CAEPedAudioEntity::AddAudioEvent (0x4E2BB0) for one event: 0x77 is AudioPlanPedCrunchEvent, the
// others are not the crunch and ask for nothing here. The matrix flag only moves where the exe
// reads the ped's position; the port's caller gives the position.
bool Crunch(std::istringstream& in, const std::string& line, const std::vector<std::string>& expectedTokens,
            int& sounds) {
    std::int32_t event, loaded, playing, matrix, seed;
    std::string volumeHex, speedHex;
    in >> event >> volumeHex >> speedHex >> loaded >> playing >> matrix >> seed;
    if (!in) {
        std::cerr << "bad fixture line: " << line << '\n';
        return false;
    }
    std::vector<std::string> port;
    std::string order;
    int rands = 0;
    sa::AudioVehiclePedHitInputs inputs;
    inputs.eventVolume = [&](std::int32_t row) { return EventVolume(seed, row); };
    inputs.loaded = [&](std::int16_t bank, std::int16_t slot) {
        port.push_back("A:" + std::to_string(bank) + ',' + std::to_string(slot));
        return loaded != 0 && bank == 39 && slot == 2;
    };
    inputs.eventPlaying = [&](std::int32_t e) {
        std::ostringstream token;
        token << "Q:" << std::hex << e << ",1";
        port.push_back(token.str());
        return (e == 0x77 && (playing & 1) != 0) || (e == 0x79 && (playing & 2) != 0);
    };
    inputs.random = [&](std::int32_t low, std::int32_t high) {
        const std::int32_t value = low + (rands++ * 7 + seed) % (high - low + 1);
        port.push_back("R:" + std::to_string(low) + ',' + std::to_string(high) + ',' + std::to_string(value));
        order += 'R';
        return value;
    };
    std::size_t requested = 0;
    inputs.request = [&](const sa::AudioPlayParams& p) {
        ++requested;
        port.push_back("S:" + SoundToken(p));
        order += 'S';
    };
    if (event == sa::audio_event::kPedCrunch) {
        const sa::AudioEventPlan plan = sa::AudioPlanPedCrunchEvent(FromHex(volumeHex), FromHex(speedHex), inputs);
        if (requested != plan.sounds.size() || !plan.loads.empty()) {
            port.push_back("S:plan-mismatch");
        }
    }
    port.push_back("O:" + (order.empty() ? std::string("-") : order));
    sounds += static_cast<int>(requested);
    if (Group(expectedTokens) != Group(port)) {
        Report(line, port);
    }
    return true;
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: vehicle_ped_hit_audio_comparison <fixture>\n";
        return 2;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "cannot read " << argv[1] << '\n';
        return 2;
    }
    int cases{}, crunches{}, sounds{};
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
        std::string kind;
        in >> kind;
        if (kind == "crunch") {
            if (!Crunch(in, line, expectedTokens, sounds)) {
                return 2;
            }
            ++crunches;
            continue;
        }
        std::int32_t event, soundType, banks, again, playing, seed;
        in >> event >> soundType >> banks >> again >> playing >> seed;
        if (kind != "hit" || !in) {
            std::cerr << "bad fixture line: " << line << '\n';
            return 2;
        }
        std::vector<std::string> port;
        std::string order;
        int collisionsAsked = 0;
        int rands = 0;
        sa::AudioVehiclePedHitInputs inputs;
        inputs.soundType = static_cast<std::int8_t>(soundType);
        inputs.eventVolume = [&](std::int32_t row) { return EventVolume(seed, row); };
        inputs.loaded = [&](std::int16_t bank, std::int16_t slot) {
            port.push_back("A:" + std::to_string(bank) + ',' + std::to_string(slot));
            if (bank == 39 && slot == 2 && ++collisionsAsked > 1) {
                return again != 0;
            }
            const int bit = bank == 138 && slot == 19 ? 1 : bank == 39 && slot == 2 ? 2 : bank == 27 && slot == 3 ? 4 : 0;
            return (banks & bit) != 0;
        };
        inputs.eventPlaying = [&](std::int32_t e) {
            std::ostringstream token;
            token << "Q:" << std::hex << e << ",1";
            port.push_back(token.str());
            return e == 0x77 && playing != 0;
        };
        inputs.random = [&](std::int32_t low, std::int32_t high) {
            const std::int32_t value = low + (rands++ * 7 + seed) % (high - low + 1);
            port.push_back("R:" + std::to_string(low) + ',' + std::to_string(high) + ',' + std::to_string(value));
            order += 'R';
            return value;
        };
        std::vector<sa::AudioPlayParams> requested;
        inputs.request = [&](const sa::AudioPlayParams& p) {
            requested.push_back(p);
            port.push_back("S:" + SoundToken(p));
            order += 'S';
        };
        const sa::AudioEventPlan plan = sa::AudioPlanVehiclePedHitEvent(event, inputs);
        if (requested.size() != plan.sounds.size() || !plan.loads.empty()) {
            port.push_back("S:plan-mismatch");
        }
        port.push_back("O:" + (order.empty() ? std::string("-") : order));
        sounds += static_cast<int>(requested.size());
        const Calls expected = Group(expectedTokens);
        const Calls actual = Group(port);
        if (expected != actual) {
            if (failures < 40) {
                std::cerr << "FAILED: " << line << "\n   port:";
                for (const std::string& token : port) {
                    std::cerr << ' ' << token;
                }
                std::cerr << '\n';
            }
            ++failures;
        }
        ++cases;
    }
    if (cases == 0 || crunches == 0) {
        std::cerr << "the fixture holds no hit or no crunch cases\n";
        return 2;
    }
    std::cout << cases << " hit, " << crunches << " crunch (" << sounds << " sounds), " << failures << " failures\n";
    return failures ? 1 : 0;
}
