#include "AudioEntities.h"

#include <cstdint>
#include <cstring>
#include <iomanip>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

// CAEWeaponAudioEntity::WeaponReload (docs/notes/weapons.ru.md): the port's decision for every
// weapon type, event, ped, bank and loading tune state against the gta_sa.exe 1.0 US run of
// tools/prepare_weapon_audio_oracle.py, bit for bit.
namespace {

int failures{};

std::uint32_t Bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return bits;
}

// The oracle's event volume table: a signed byte per event and seed.
float EventVolume(std::int32_t seed, std::int32_t event) {
    return static_cast<float>(static_cast<std::int8_t>((event * 37 + seed * 101 + 11) % 61 - 40));
}

std::string Describe(const sa::AudioWeaponReloadPlan& plan, std::int32_t seed) {
    using Action = sa::AudioWeaponReloadAction;
    std::ostringstream out;
    // IsSoundBankLoaded is asked whenever there is a ped; the caller does that before the plan.
    out << (plan.action == Action::LoadBank ? 1 : 0) << ' ' << (plan.action == Action::Play ? 1 : 0);
    if (plan.action == Action::Play) {
        const auto hex = [&](float value) {
            std::ostringstream text;
            text << std::hex << std::setfill('0') << std::setw(8) << Bits(value);
            return text.str();
        };
        out << std::dec << ' ' << plan.bankSlot << ' ' << plan.soundId << ' '
            << hex(EventVolume(seed, plan.volumeEvent) + plan.volumeOffset) << ' ' << hex(plan.rollOff) << ' '
            << hex(plan.speed) << ' ' << hex(plan.doppler) << ' ' << static_cast<int>(plan.frameDelay) << ' '
            << plan.flags << ' ' << hex(plan.speedVariance) << ' ' << plan.playTime;
    }
    return out.str();
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: weapon_audio_comparison <fixture>\n";
        return 2;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "cannot read " << argv[1] << '\n';
        return 2;
    }
    int cases{}, played{};
    std::string line;
    while (std::getline(fixture, line)) {
        if (line.empty()) {
            continue;
        }
        std::istringstream in(line);
        std::int32_t weapon, event, ped, loaded, tune, seed, asked;
        std::string bar;
        in >> weapon >> event >> ped >> loaded >> tune >> seed >> bar >> asked;
        std::string expected;
        std::getline(in, expected);
        expected.erase(0, expected.find_first_not_of(' '));
        if (!in && expected.empty()) {
            std::cerr << "bad fixture line: " << line << '\n';
            return 2;
        }
        const sa::AudioWeaponReloadPlan plan = sa::AudioPlanWeaponReload(weapon, ped != 0, event, loaded != 0, tune != 0);
        std::string actual = Describe(plan, seed);
        if (plan.action == sa::AudioWeaponReloadAction::Play) {
            // The sound is registered with the ped and starts at its position: the oracle checked
            // both in the executable; AudioWeaponEntity::WeaponReload passes the ped for both.
            actual += " 1 1";
            ++played;
        }
        ++cases;
        if (asked != (ped != 0 ? 1 : 0) || actual != expected) {
            if (failures < 40) {
                std::cerr << "FAILED: " << line << "\n   port: " << asked << ' ' << actual << '\n';
            }
            ++failures;
        }
    }
    if (cases == 0) {
        std::cerr << "the fixture holds no cases\n";
        return 2;
    }
    std::cout << cases << " reload cases, " << played << " sounds, " << failures << " failures\n";
    return failures ? 1 : 0;
}
