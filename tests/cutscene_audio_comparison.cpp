#include "AudioCutscene.h"
#include "ExeTablesForTests.h"

#include <cstdint>
#include <cstring>
#include <deque>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// The cutscene track (docs/notes/cutscene-audio.ru.md) against the gta_sa.exe 1.0 US run of
// tools/prepare_cutscene_audio_oracle.py: FindCutsceneAudioTrackId over the table and other
// names, and AudioCutsceneTrackManager over sequences of calls, with every hardware call, the
// status and the status queries after each call, bit for bit.
namespace {

int failures{};

std::string Hex(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(8) << bits;
    return out.str();
}

class RecordingHardware final : public sa::AudioTrackHardware {
public:
    std::vector<std::string> calls;
    std::deque<std::int32_t> playTimes;

    std::int32_t GetTrackPlayTime() override {
        calls.push_back("T");
        if (playTimes.empty()) {
            return -2;
        }
        const std::int32_t t = playTimes.front();
        playTimes.pop_front();
        return t;
    }
    void Service() override { calls.push_back("H"); }
    void PlayTrack(std::uint32_t trackId, std::int32_t nextTrackId, std::uint32_t startOffsetMs, std::uint8_t flags,
                   bool bassActive, bool bassGrouped) override {
        std::ostringstream out;
        out << "P:" << trackId << ',' << nextTrackId << ',' << startOffsetMs << ',' << int(flags) << ',' << int(bassActive)
            << ',' << int(bassGrouped);
        calls.push_back(out.str());
    }
    void StartTrackPlayback() override { calls.push_back("R"); }
    void StopTrack() override { calls.push_back("X"); }
    void StopSound(std::int16_t channel, std::uint16_t slot) override {
        calls.push_back("K:" + std::to_string(channel) + ',' + std::to_string(slot));
    }
    void DisableBassEq() override { calls.push_back("B"); }
    void SetChannelFlags(std::int16_t channel, std::uint16_t slot, std::int16_t flags) override {
        calls.push_back("F:" + std::to_string(channel) + ',' + std::to_string(slot) + ',' + std::to_string(flags));
    }
    void SetChannelVolume(std::int16_t channel, std::uint16_t slot, float volume) override {
        calls.push_back("V:" + std::to_string(channel) + ',' + std::to_string(slot) + ',' + Hex(volume));
    }
    void SetChannelFrequencyScalingFactor(std::int16_t channel, std::uint16_t slot, float factor) override {
        calls.push_back("Q:" + std::to_string(channel) + ',' + std::to_string(slot) + ',' + Hex(factor));
    }
};

std::vector<std::string> Split(const std::string& text, char by) {
    std::vector<std::string> parts;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, by)) {
        parts.push_back(part);
    }
    return parts;
}

std::string Unhex(const std::string& hex) {
    std::string out;
    if (hex == "-") {
        return out;
    }
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        out.push_back(static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16)));
    }
    return out;
}

std::string Run(sa::AudioCutsceneTrackManager& manager, RecordingHardware& hardware, const std::string& op) {
    hardware.calls.clear();
    hardware.playTimes.clear();
    const char kind = op[0];
    const std::vector<std::string> v = op.size() > 2 ? Split(op.substr(2), ',') : std::vector<std::string>{};
    switch (kind) {
    case 'I':
        manager.Initialise(hardware, static_cast<std::int16_t>(std::stoi(v[0])));
        break;
    case 'L':
        if (v.size() > 2) {
            for (const std::string& t : Split(v[2], '/')) {
                hardware.playTimes.push_back(std::stoi(t));
            }
        }
        manager.PreloadCutsceneTrack(static_cast<std::int16_t>(std::stoi(v[0])), v[1] == "1");
        break;
    case 'P':
        manager.PlayPreloadedCutsceneTrack();
        break;
    case 'S':
        manager.StopCutsceneTrack();
        break;
    case 'U':
        manager.PauseTrack(v[0] == "1");
        break;
    case 'V':
        manager.Service(std::stoi(v[0]), v[1] == "1" || v[2] == "1");
        break;
    default:
        return "?";
    }
    std::string calls;
    for (const std::string& call : hardware.calls) {
        calls += (calls.empty() ? "" : " ") + call;
    }
    std::ostringstream out;
    out << "op " << op << " | " << (calls.empty() ? "-" : calls) << " =" << int(manager.State()) << ','
        << int(manager.GetCutsceneTrackStatus()) << ',' << int(manager.IsCutsceneTrackActive());
    return out.str();
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc < 2) {
        std::cerr << "usage: cutscene_audio_comparison <fixture>\n";
        return 2;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "cannot read " << argv[1] << '\n';
        return 2;
    }
    int table{}, finds{}, cases{}, operations{};
    RecordingHardware hardware;
    sa::AudioCutsceneTrackManager manager;
    std::string line;
    while (std::getline(fixture, line)) {
        if (line.empty()) {
            continue;
        }
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "table" || kind == "find") {
            std::string name;
            int expected{};
            in >> name >> expected;
            if (kind == "find") {
                name = Unhex(name);
            }
            const int got = sa::FindCutsceneAudioTrackId(name);
            (kind == "table" ? table : finds)++;
            if (got != expected && ++failures <= 20) {
                std::cerr << line << ": port " << got << '\n';
            }
        } else if (kind == "case") {
            manager = sa::AudioCutsceneTrackManager{};
            ++cases;
        } else if (kind == "op") {
            std::string op;
            in >> op;
            const std::string got = Run(manager, hardware, op);
            ++operations;
            if (got != line && ++failures <= 20) {
                std::cerr << "exe:  " << line << "\nport: " << got << '\n';
            }
        }
    }
    std::cout << "cutscene audio: " << table << " table, " << finds << " find, " << cases << " cases, " << operations
              << " operations, " << failures << " mismatches\n";
    return failures == 0 && table > 0 && operations > 0 ? 0 : 1;
}
