#include "AudioBicycle.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// The bicycle sounds (docs/notes/collision-audio.ru.md) against the gta_sa.exe 1.0 US run of
// tools/prepare_bicycle_audio_oracle.py, bit for bit.
namespace {

std::uint32_t Bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return bits;
}

float FromHex(const std::string& text) {
    const auto bits = static_cast<std::uint32_t>(std::stoul(text, nullptr, 16));
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

std::string Hex(float value) {
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(8) << Bits(value);
    return out.str();
}

std::vector<int> Ints(const std::string& text) {
    std::vector<int> out;
    if (text == "-") {
        return out;
    }
    std::istringstream in(text);
    for (std::string part; std::getline(in, part, ',');) {
        out.push_back(std::stoi(part));
    }
    return out;
}

class FrameSlots final : public sa::AudioBicycleSlots {
public:
    std::vector<std::string>* out{};
    std::set<std::pair<int, int>> loaded;
    std::vector<int> answers;
    const std::vector<int>* dummySlots{};
    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override {
        const bool r = loaded.count({bank, slot}) != 0;
        out->push_back("A:" + std::to_string(bank) + ',' + std::to_string(slot) + ',' + (r ? "1" : "0"));
        return r;
    }
    std::int16_t RequestBankSlot(std::int16_t bank) override {
        int r = -1;
        if (!answers.empty()) {
            r = answers.front();
            answers.erase(answers.begin());
        }
        out->push_back("Q:" + std::to_string(bank) + ',' + std::to_string(r));
        return static_cast<std::int16_t>(r);
    }
    std::int16_t DummySlotBank(std::int16_t index) override {
        return static_cast<std::int16_t>((*dummySlots)[static_cast<std::size_t>(index)]);
    }
};

class PlaySink final : public sa::AudioBicycleSink {
public:
    std::vector<std::string>* out{};
    std::set<std::pair<int, int>> loaded;
    int seed{}, rands{};
    bool refuse{};
    struct Sound {
        bool present{};
        float volume{-7.5f}, speed{0.875f};
    };
    Sound sounds[12]{};
    bool given[12]{};
    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override {
        const bool r = loaded.count({bank, slot}) != 0;
        out->push_back("A:" + std::to_string(bank) + ',' + std::to_string(slot) + ',' + (r ? "1" : "0"));
        return r;
    }
    std::int32_t RandomInt(std::int32_t low, std::int32_t high) override {
        const std::int32_t v = low + (rands++ * 7 + seed) % (high - low + 1);
        out->push_back("R:" + std::to_string(low) + ',' + std::to_string(high) + ',' + std::to_string(v));
        return v;
    }
    bool HasEngineSound(std::int16_t type) override { return sounds[type].present || given[type]; }
    void SetEngineSound(std::int16_t type, float volume, float speed) override {
        sounds[type].volume = volume;
        sounds[type].speed = speed;
    }
    void PlayEngineSound(std::int16_t type, const sa::AudioPlayParams& p) override {
        std::ostringstream t;
        // The vehicle's position as the oracle sets it (812.25, -1730.5, 13.375).
        t << "S:" << p.bankSlot << ',' << p.soundId << ',' << Hex(p.volume) << ',' << Hex(p.rollOff) << ','
          << Hex(p.speed) << ',' << Hex(p.doppler) << ',' << static_cast<int>(p.frameDelay) << ',' << p.flags << ','
          << Hex(p.speedVariance) << ',' << p.playTime << ',' << p.event << ',' << Hex(812.25f) << ',' << Hex(-1730.5f)
          << ',' << Hex(13.375f) << ",1," << (refuse ? 0 : 1);
        out->push_back(t.str());
        if (!refuse) {
            given[type] = true;
        }
    }
};

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: bicycle_audio_comparison <fixture>\n";
        return 2;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "cannot read " << argv[1] << '\n';
        return 2;
    }
    int frames{}, plays{}, failures{};
    bool player{};
    sa::AudioBicycleShared shared;
    std::int16_t slot{};
    std::uint8_t state{};
    std::vector<int> dummySlots(10);
    int loadedSlot{};
    std::string line;
    while (std::getline(fixture, line)) {
        if (line.empty()) {
            continue;
        }
        std::vector<std::string> port;
        if (line.size() > 2 && line.compare(line.size() - 2, 2, " |") == 0) {
            line += ' '; // nothing was recorded
        }
        const std::size_t bar = line.find(" | ");
        std::istringstream in(line.substr(0, bar == std::string::npos ? line.size() : bar));
        std::string kind;
        in >> kind;
        if (kind == "sequence") {
            int index, p, dummyFree, playerFree, s, st;
            std::string timer, prev;
            in >> index >> p >> timer >> prev >> dummyFree >> playerFree >> s >> st;
            for (int& b : dummySlots) {
                in >> b;
            }
            in >> loadedSlot;
            player = p != 0;
            shared = {FromHex(timer), FromHex(prev), playerFree != 0, dummyFree != 0};
            slot = static_cast<std::int16_t>(s);
            state = static_cast<std::uint8_t>(st);
            continue;
        }
        if (bar == std::string::npos) {
            std::cerr << "bad fixture line: " << line << '\n';
            return 2;
        }
        const std::string expected = line.substr(bar + 3);
        if (kind == "frame") {
            std::string speed, max, lean, pedal, crank, general, answers;
            int wheels, freewheel, dummyBank, playerBank, loaded;
            in >> speed >> max >> wheels >> lean >> pedal >> crank >> freewheel >> general >> dummyBank >> playerBank >> answers
               >> loaded;
            // The dummy bank sits in the sequence's slot, unless this frame drops it.
            FrameSlots slots;
            slots.out = &port;
            if (loaded) {
                slots.loaded.insert({dummyBank, loadedSlot});
            }
            slots.answers = Ints(answers);
            slots.dummySlots = &dummySlots;
            sa::AudioBicycleBanks banks{static_cast<std::int16_t>(dummyBank), slot, static_cast<std::int16_t>(playerBank)};
            if (sa::AudioBicycleBankReady(banks, state, player, slots)) {
                sa::AudioBicycleInputs input;
                input.speed = FromHex(speed);
                input.maxVelocity = FromHex(max);
                input.contactWheels = static_cast<std::uint8_t>(wheels);
                input.leanAngle = FromHex(lean);
                input.controlPedaling = FromHex(pedal);
                input.crankAngle = FromHex(crank);
                input.freewheeling = freewheel != 0;
                input.generalVolume = FromHex(general);
                for (const auto& c : sa::AudioPlanBicycle(shared, input, player, banks.dummySlot)) {
                    port.push_back("P:" + std::to_string(c.type) + ',' + std::to_string(c.slot) + ',' +
                                   std::to_string(c.sfx) + ',' + Hex(c.volume) + ',' + Hex(c.speed));
                }
            }
            slot = banks.dummySlot;
            port.push_back("T:" + Hex(shared.chainTimer) + ',' + Hex(shared.prevCrankAngle) + ',' +
                           std::to_string(shared.dummyFreewheeling ? 1 : 0) + ',' +
                           std::to_string(shared.playerFreewheeling ? 1 : 0) + ',' + std::to_string(slot) + ',' +
                           std::to_string(state));
            ++frames;
        } else if (kind == "play") {
            int seed, type, s, sfx, dummyBank, playerBank, dummySlot, refuse;
            std::string volume, speed, present, banks;
            in >> seed >> type >> s >> sfx >> volume >> speed >> dummyBank >> playerBank >> dummySlot >> refuse >> present >> banks;
            PlaySink sink;
            sink.out = &port;
            sink.seed = seed;
            sink.refuse = refuse != 0;
            for (int t : Ints(present)) {
                sink.sounds[t].present = true;
            }
            if (banks != "-") {
                std::istringstream bin(banks);
                for (std::string pair; std::getline(bin, pair, ';');) {
                    const auto comma = pair.find(',');
                    sink.loaded.insert({std::stoi(pair.substr(0, comma)), std::stoi(pair.substr(comma + 1))});
                }
            }
            const sa::AudioBicycleBanks b{static_cast<std::int16_t>(dummyBank), static_cast<std::int16_t>(dummySlot),
                                          static_cast<std::int16_t>(playerBank)};
            sa::AudioPlayBicycleSound(b, sink, {static_cast<std::int16_t>(type), static_cast<std::int16_t>(s),
                                                static_cast<std::int16_t>(sfx), FromHex(volume), FromHex(speed)});
            for (int t = 0; t < 12; ++t) {
                if (sink.sounds[t].present) {
                    port.push_back("U:" + std::to_string(t) + ',' + Hex(sink.sounds[t].volume) + ',' + Hex(sink.sounds[t].speed));
                } else if (sink.given[t]) {
                    port.push_back("N:" + std::to_string(t));
                }
            }
            ++plays;
        } else {
            std::cerr << "bad fixture line: " << line << '\n';
            return 2;
        }
        if (!in) {
            std::cerr << "bad fixture line: " << line << '\n';
            return 2;
        }
        std::string actual;
        for (const std::string& token : port) {
            actual += (actual.empty() ? "" : " ") + token;
        }
        if (actual != expected) {
            if (failures < 20) {
                std::cerr << "FAILED: " << line.substr(0, bar) << "\n   exe:  " << expected << "\n   port: " << actual << '\n';
            }
            ++failures;
        }
    }
    if (frames + plays == 0) {
        std::cerr << "the fixture holds nothing\n";
        return 2;
    }
    std::cout << frames << " frames, " << plays << " plays, " << failures << " failures\n";
    return failures ? 1 : 0;
}
