#include "AudioEntities.h"
#include "ExeTables.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

// The firearm sounds of CAEWeaponAudioEntity::WeaponFire / PlayGunSounds (AudioPlanGunShot)
// against the gta_sa.exe 1.0 US run of tools/prepare_gun_audio_oracle.py, bit for bit: every
// sound's CAESound::Initialise arguments, registration and event, in order, the plane pitch index
// after the shot and the rand() state. Arguments: the fixture and the executable (distance table).
namespace {

std::uint32_t Bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return bits;
}

float Float(const std::string& hex) {
    const auto bits = static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16));
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

std::string Hex(float value) {
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(8) << Bits(value);
    return out.str();
}

sa::Vector3 ReadVector(std::istream& in) {
    std::string x, y, z;
    in >> x >> y >> z;
    return {Float(x), Float(y), Float(z)};
}

sa::AudioListener ReadListener(std::istream& in) {
    std::int32_t mode, hasPlayer;
    in >> mode >> hasPlayer;
    sa::AudioListener l;
    sa::SetAudioListenerCameraMode(l, static_cast<std::int16_t>(mode));
    l.position = ReadVector(in);
    l.right = ReadVector(in);
    l.forward = ReadVector(in);
    l.up = ReadVector(in);
    l.playerPosition = ReadVector(in);
    l.hasPlayer = hasPlayer != 0;
    return l;
}

}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: gun_audio_comparison <fixture> <gta_sa.exe>\n";
        return 2;
    }
    std::string error;
    if (!sa::LoadExeTables(argv[2], error)) {
        std::cerr << "FAILED: " << error << '\n';
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "FAILED: no fixture " << argv[1] << '\n';
        return 1;
    }
    int cases = 0, failures = 0, sounds = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        const auto split = line.find(" = ");
        if (split == std::string::npos) {
            continue;
        }
        std::istringstream in(line.substr(0, split));
        std::int32_t weapon, event, row, plane;
        std::uint32_t seed;
        in >> weapon >> event >> row >> seed >> plane;
        const sa::AudioListener listener = ReadListener(in);
        const sa::Vector3 at = ReadVector(in);
        sa::CrtRandom random(seed);
        auto index = static_cast<std::uint8_t>(plane);
        const std::vector<sa::AudioPlayParams> shots =
            sa::AudioPlanGunShot(weapon, event, static_cast<float>(row), listener, at, index, random);
        std::ostringstream out;
        out << static_cast<int>(index) << ' ' << random.State() << ' ' << shots.size();
        for (const sa::AudioPlayParams& p : shots) {
            out << ' ' << p.bankSlot << ' ' << p.soundId << ' ' << Hex(p.position.x) << ' ' << Hex(p.position.y) << ' '
                << Hex(p.position.z) << ' ' << Hex(p.volume) << ' ' << Hex(p.rollOff) << ' ' << Hex(p.speed) << ' '
                << Hex(p.doppler) << ' ' << static_cast<int>(p.frameDelay) << ' ' << p.flags << ' '
                << Hex(p.speedVariance) << ' ' << p.playTime << " 1 "
                << ((p.flags & sa::kSoundLifespanTiedToPhysical) != 0 ? 1 : 0) << ' ' << p.event;
        }
        ++cases;
        sounds += static_cast<int>(shots.size());
        if (out.str() != line.substr(split + 3)) {
            if (failures < 20) {
                std::cerr << "FAILED: " << line << "\n   port: " << out.str() << '\n';
            }
            ++failures;
        }
    }
    if (cases == 0) {
        std::cerr << "FAILED: empty fixture\n";
        return 1;
    }
    std::cout << cases << " shots, " << sounds << " sounds, " << (failures ? "FAILED " : "OK ") << failures
              << " differences\n";
    return failures ? 1 : 0;
}
