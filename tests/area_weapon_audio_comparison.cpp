#include "AudioAreaWeapon.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// The area-effect weapon sounds of CAEWeaponAudioEntity (docs/notes/area-effect.ru.md) against
// the gta_sa.exe 1.0 US run of tools/prepare_area_weapon_audio_oracle.py: every call the
// executable made (bank checks and loads, the loading tune, each sound's Initialise arguments
// and m_nEvent, StopSoundAndForget, CancelSoundsOwnedByAudioEntity, GetTaskSwim) in order, and
// the entity's state and the updated sound afterwards, bit for bit.
namespace {

std::uint32_t Bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return bits;
}

float FromBits(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

std::string Hex(float value) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", Bits(value));
    return text;
}

class Recorder final : public sa::AudioAreaWeaponCalls {
public:
    std::vector<std::string> calls;
    bool bank5{}, bank19{}, tune{};
    std::int32_t seed{};
    std::uintptr_t handle{};
    int requests{};

    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override {
        calls.push_back("A" + std::to_string(bank) + "," + std::to_string(slot));
        return slot == 5 ? bank5 : bank19;
    }
    void LoadSoundBank(std::int16_t bank, std::int16_t slot) override {
        calls.push_back("L" + std::to_string(bank) + "," + std::to_string(slot));
    }
    bool IsLoadingTuneActive() override {
        calls.push_back("T");
        return tune;
    }
    float DefaultVolume(std::int32_t event) override {
        // The oracle's event volume table: a signed byte per event and seed.
        return static_cast<float>(static_cast<std::int8_t>((event * 53 + seed * 71 + 5) % 67 - 45));
    }
    std::uintptr_t RequestSound(const sa::AudioAreaWeaponSound& s) override {
        std::ostringstream out;
        out << 'I' << s.bankSlot << ',' << s.soundId << ',' << Hex(s.volume) << ',' << Hex(s.rollOff) << ','
            << Hex(s.speed) << ',' << Hex(s.doppler) << ',' << static_cast<int>(s.frameDelay) << ',' << s.flags << ','
            << Hex(s.speedVariance) << ',' << s.playTime << ',' << s.event;
        calls.push_back(out.str());
        const std::uintptr_t result = handle == 0 ? 0 : handle + 0x100u * static_cast<unsigned>(requests);
        ++requests;
        return result;
    }
    void StopSoundAndForget(std::uintptr_t sound) override {
        char text[24];
        std::snprintf(text, sizeof text, "X%llx", static_cast<unsigned long long>(sound));
        calls.push_back(text);
    }
};

std::vector<std::string> Split(const std::string& text) {
    std::vector<std::string> words;
    std::istringstream in(text);
    for (std::string w; in >> w;) {
        words.push_back(w);
    }
    return words;
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: area_weapon_audio_comparison <fixture>\n";
        return 2;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "cannot read " << argv[1] << '\n';
        return 2;
    }
    int operations{}, failures{};
    long long previousSeq = -1;
    sa::AudioAreaWeaponState state;
    for (std::string line; std::getline(fixture, line);) {
        std::vector<std::string> parts;
        for (std::size_t start = 0;;) {
            const std::size_t bar = line.find('|', start);
            parts.push_back(line.substr(start, bar == std::string::npos ? std::string::npos : bar - start));
            if (bar == std::string::npos) {
                break;
            }
            start = bar + 1;
        }
        if (parts.size() != 4) {
            std::cerr << "bad line: " << line << '\n';
            return 2;
        }
        const auto op = Split(parts[0]);
        const auto env = Split(parts[1]);
        const auto expectedCalls = Split(parts[2]);
        const auto expectedState = Split(parts[3]);
        const long long seq = std::stoll(op[0]);
        if (seq != previousSeq) {
            state = {};
            previousSeq = seq;
        }
        const auto arg = [&](int i) { return std::stoll(op[2 + i]); };
        const std::uint32_t now = static_cast<std::uint32_t>(std::stoull(env[0]));
        Recorder rec;
        rec.bank5 = env[1] == "1";
        rec.bank19 = env[2] == "1";
        rec.tune = env[3] == "1";
        rec.seed = std::stoi(env[4]);
        rec.handle = static_cast<std::uintptr_t>(std::stoull(env[5]));
        float volume{}, speed{};
        bool soundTouched = false;
        const char kind = op[1][0];
        if (kind == 'F') {
            sa::AudioAreaWeaponFire(state, rec, static_cast<std::int32_t>(arg(0)), static_cast<std::int32_t>(arg(1)),
                                    now);
        } else if (kind == 'S') {
            sa::AudioPedWeaponServiceInputs in;
            in.hasPed = arg(0) != 0;
            in.inVehicle = arg(1) != 0;
            in.swimming = arg(2) != 0;
            in.activeWeaponType = static_cast<std::int32_t>(arg(3));
            // GetTaskSwim is asked only of a ped outside a vehicle (0x4E6AFE).
            if (in.hasPed && !in.inVehicle) {
                rec.calls.push_back("W");
            }
            sa::AudioPedWeaponService(state, rec, in);
        } else if (kind == 'U') {
            volume = FromBits(static_cast<std::uint32_t>(arg(3)));
            speed = FromBits(static_cast<std::uint32_t>(arg(4)));
            sa::AudioAreaWeaponUpdateParameters(state, rec, static_cast<std::uintptr_t>(arg(0)),
                                                static_cast<std::int32_t>(arg(1)), static_cast<std::int16_t>(arg(2)),
                                                volume, speed, now);
            soundTouched = true;
        } else {
            // Reset (0x503490): CancelSoundsOwnedByAudioEntity(this, true), then the fields.
            rec.calls.push_back("C1");
            state = {};
        }
        std::vector<std::string> gotState = {std::to_string(state.flameThrowerLastPlayedTimeMs),
            std::to_string(state.spraycanLastPlayedTimeMs), std::to_string(state.extinguisherLastPlayedTimeMs),
            std::to_string(state.flameThrowerIdleGasLoop), soundTouched ? std::to_string(Bits(volume)) : "0",
            soundTouched ? std::to_string(Bits(speed)) : "0"};
        const std::vector<std::string>& wantCalls = expectedCalls; // stopped sounds as hex offsets
        ++operations;
        if (rec.calls != wantCalls || gotState != expectedState) {
            if (++failures <= 10) {
                std::cerr << "mismatch: " << line << "\n  port:";
                for (const auto& c : rec.calls) {
                    std::cerr << ' ' << c;
                }
                std::cerr << " |";
                for (const auto& v : gotState) {
                    std::cerr << ' ' << v;
                }
                std::cerr << '\n';
            }
        }
    }
    std::cout << operations << " operations, " << failures << " mismatches\n";
    return failures == 0 && operations > 0 ? 0 : 1;
}
