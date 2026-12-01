#include "AudioWeather.h"
#include "Weather.h"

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

// The weather sounds (AudioWeatherEntity) against the gta_sa.exe 1.0 US run of
// tools/prepare_weather_audio_oracle.py, bit for bit: every call the port makes into the rest of
// the audio, the sounds it requests, the statics after each step and the updated sound.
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

std::vector<std::string> Split(const std::string& text, char separator) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string part; std::getline(in, part, separator);) {
        out.push_back(part);
    }
    return out;
}

class Recorder final : public sa::AudioWeatherServices {
public:
    std::vector<std::string> events;
    std::set<std::pair<int, int>> banks;
    int playing[3]{};
    bool active[2]{};
    bool switches[2]{};
    int volumes[3]{}; // rows 0x8D, 0x8F, 0x90
    sa::CrtRandom random;
    const sa::AudioEntity* self{};

    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override {
        const bool loaded = banks.count({bank, slot}) != 0;
        events.push_back("A:" + std::to_string(bank) + ',' + std::to_string(slot) + ',' + (loaded ? "1" : "0"));
        return loaded;
    }
    void LoadSoundBank(std::int16_t bank, std::int16_t slot) override {
        events.push_back("B:" + std::to_string(bank) + ',' + std::to_string(slot));
    }
    std::int16_t SoundsOfEventPlaying(std::int32_t event, const sa::AudioEntity* entity) override {
        if (entity != self) {
            events.push_back("E:other");
        }
        const int count = (event >= 3 && event <= 5) ? playing[event - 3] : 0;
        events.push_back("E:" + std::to_string(event) + ',' + std::to_string(count));
        return static_cast<std::int16_t>(count);
    }
    void RequestSound(const sa::AudioPlayParams& p) override {
        std::ostringstream t;
        t << "S:" << p.bankSlot << ',' << p.soundId << ',' << Hex(p.volume) << ',' << Hex(p.rollOff) << ','
          << Hex(p.speed) << ',' << Hex(p.doppler) << ',' << static_cast<int>(p.frameDelay) << ',' << p.flags << ','
          << Hex(p.speedVariance) << ',' << p.playTime << ',' << p.event << ',' << Hex(p.position.x) << ','
          << Hex(p.position.y) << ',' << Hex(p.position.z) << ',' << (p.entity == self ? 1 : 0);
        events.push_back(t.str());
    }
    void StopSound(sa::AudioSound&) override { events.push_back("K"); }
    float DefaultVolume(std::int32_t event) override {
        switch (event) {
        case 0x8D:
            return static_cast<float>(volumes[0]);
        case 0x8F:
            return static_cast<float>(volumes[1]);
        case 0x90:
            return static_cast<float>(volumes[2]);
        default:
            return 0.f;
        }
    }
    sa::CrtRandom& Random() override { return random; }
    bool LoopActive(int loop) override { return active[loop]; }
    void LoopInitialise(int loop, std::int16_t bankSlot, std::int16_t soundA, std::int16_t soundB,
                        sa::AudioEntity* parent, std::uint16_t swapMin, std::uint16_t swapMax, std::int16_t startA,
                        std::int16_t startB) override {
        std::ostringstream t;
        t << "I:" << loop << ',' << bankSlot << ',' << soundA << ',' << soundB << ',' << (parent == self ? 1 : 0)
          << ',' << swapMin << ',' << swapMax << ',' << startA << ',' << startB;
        events.push_back(t.str());
    }
    void LoopPlay(int loop, const sa::Vector3& position, float volume, float speed, float rollOff, float doppler,
                  std::uint16_t flags) override {
        std::ostringstream t;
        t << "P:" << loop << ',' << Hex(position.x) << ',' << Hex(position.y) << ',' << Hex(position.z) << ','
          << Hex(volume) << ',' << Hex(speed) << ',' << Hex(rollOff) << ',' << Hex(doppler) << ',' << flags;
        events.push_back(t.str());
    }
    void LoopUpdate(int loop, const sa::Vector3& position, float volume, float speed) override {
        std::ostringstream t;
        t << "U:" << loop << ',' << Hex(position.x) << ',' << Hex(position.y) << ',' << Hex(position.z) << ','
          << Hex(volume) << ',' << Hex(speed);
        events.push_back(t.str());
    }
    bool LoopSwitchesThisFrame(int loop) override {
        events.push_back("W:" + std::to_string(loop) + ',' + (switches[loop] ? "1" : "0"));
        return switches[loop];
    }
    void LoopStop(int loop) override { events.push_back("L:" + std::to_string(loop)); }
};

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: weather_audio_comparison <fixture>\n";
        return 2;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "cannot open " << argv[1] << '\n';
        return 2;
    }
    Recorder recorder;
    sa::AudioWeatherEntity weather;
    recorder.self = &weather;
    std::int64_t steps = 0, mismatches = 0;
    std::string sequenceName;
    for (std::string line; std::getline(fixture, line);) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "sequence") {
            std::string seed, rain, drop, gust, speed, variation;
            in >> sequenceName >> seed >> rain >> drop >> gust >> speed >> variation;
            recorder.random.Seed(static_cast<std::uint32_t>(std::stoul(seed)));
            sa::AudioWeatherEntity::Statics s;
            s.rainVolume = FromHex(rain);
            s.lastRainDrop = static_cast<std::int16_t>(std::stoi(drop));
            s.windGust = gust == "1";
            s.windSpeed = FromHex(speed);
            s.windGustVolume = 0.f;
            s.windGustSpeed = 0.f;
            s.thunderVariation = static_cast<std::uint8_t>(std::stoi(variation));
            weather.SetStatics(s);
            continue;
        }
        if (kind != "service" && kind != "update" && kind != "thunder") {
            continue;
        }
        std::string rain, wind, lightning, playerNoRain, camNoRain, area, cameraZ, banks, playing, active, switches,
            volumes, sound, bar;
        in >> rain >> wind >> lightning >> playerNoRain >> camNoRain >> area >> cameraZ >> banks >> playing >> active >>
            switches >> volumes >> sound >> bar;
        std::vector<std::string> expected;
        for (std::string token; in >> token;) {
            expected.push_back(token);
        }
        sa::AudioWeatherInputs inputs;
        inputs.rain = FromHex(rain);
        inputs.windClipped = FromHex(wind);
        inputs.lightningDuration = static_cast<std::uint32_t>(std::stoul(lightning));
        inputs.playerNoRain = playerNoRain == "1";
        inputs.camNoRain = camNoRain == "1";
        inputs.currArea = std::stoi(area);
        inputs.cameraZ = FromHex(cameraZ);
        recorder.banks.clear();
        if (banks != "-") {
            for (const std::string& pair : Split(banks, ';')) {
                const auto parts = Split(pair, ',');
                recorder.banks.insert({std::stoi(parts[0]), std::stoi(parts[1])});
            }
        }
        const auto counts = Split(playing, ',');
        for (int i = 0; i < 3; ++i) {
            recorder.playing[i] = std::stoi(counts[static_cast<std::size_t>(i)]);
        }
        for (int i = 0; i < 2; ++i) {
            recorder.active[i] = active[static_cast<std::size_t>(i)] == '1';
            recorder.switches[i] = switches[static_cast<std::size_t>(i)] == '1';
        }
        const auto rows = Split(volumes, ',');
        for (int i = 0; i < 3; ++i) {
            recorder.volumes[i] = std::stoi(rows[static_cast<std::size_t>(i)]);
        }
        recorder.events.clear();
        weather.Initialise(recorder);
        recorder.events.clear(); // the start-up bank request is not part of a step
        std::vector<std::string> actual;
        if (kind == "service") {
            weather.Service(inputs);
        } else if (kind == "thunder") {
            weather.Thunder(inputs);
        } else {
            const auto fields = Split(sound, ',');
            sa::AudioSound s;
            s.event = std::stoi(fields[0]);
            s.volume = FromHex(fields[1]);
            s.speed = FromHex(fields[2]);
            weather.SetInputs(inputs);
            weather.UpdateParameters(s, static_cast<std::int16_t>(std::stoi(fields[3])));
            recorder.events.push_back("V:" + Hex(s.volume) + ',' + Hex(s.speed));
        }
        actual = recorder.events;
        const sa::AudioWeatherEntity::Statics after = weather.GetStatics();
        std::ostringstream t;
        t << "T:" << Hex(after.rainVolume) << ',' << after.lastRainDrop << ',' << (after.windGust ? 1 : 0) << ','
          << Hex(after.windSpeed) << ',' << Hex(after.windGustVolume) << ',' << Hex(after.windGustSpeed) << ','
          << static_cast<int>(after.thunderVariation);
        actual.push_back(t.str());
        ++steps;
        if (actual != expected) {
            if (++mismatches <= 10) {
                std::cerr << "sequence " << sequenceName << ' ' << kind << " step " << steps << "\n  expected:";
                for (const auto& e : expected) {
                    std::cerr << ' ' << e;
                }
                std::cerr << "\n  actual:  ";
                for (const auto& a : actual) {
                    std::cerr << ' ' << a;
                }
                std::cerr << '\n';
            }
        }
    }
    std::cout << steps << " steps, " << mismatches << " mismatches\n";
    return (steps > 0 && mismatches == 0) ? 0 : 1;
}
