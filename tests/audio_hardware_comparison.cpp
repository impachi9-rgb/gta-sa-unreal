#include "AudioHardware.h"

#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// sa::AudioChannelTable and the CAEAudioUtility conversions against gta_sa.exe 1.0 US run in
// Unicorn (tools/prepare_audio_hardware_oracle.py): the channel table after each call, the calls
// it makes on its channels and the values it returns, bit for bit. Argument: fixture file.
namespace {

int cases = 0;
int failures = 0;

std::string Word(std::uint32_t value) {
    char text[9];
    std::snprintf(text, sizeof(text), "%08x", value);
    return text;
}
std::string Word(float value) { return Word(std::bit_cast<std::uint32_t>(value)); }
float Float(const std::string& hex) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16))); }

void Report(const std::string& what, const std::string& expected, const std::string& actual) {
    ++cases;
    if (expected == actual) {
        return;
    }
    if (++failures <= 12) {
        std::size_t at = 0;
        while (at < expected.size() && at < actual.size() && expected[at] == actual[at]) {
            ++at;
        }
        const auto from = at < 24 ? 0 : at - 24;
        std::cerr << what.substr(0, 100) << "\n  first difference at column " << at << "\n  exe:  "
                  << expected.substr(from, 90) << "\n  port: " << actual.substr(from, 90) << '\n';
    }
}

// The oracle's stand-in channels, recording what the table asks of them.
class Recorder final : public sa::AudioChannelAccess {
public:
    std::array<std::int32_t, sa::kAudioMaxChannels> playTime{};
    std::array<std::int32_t, sa::kAudioMaxChannels> length{};
    std::array<std::int32_t, sa::kAudioMaxChannels> playFlags{};
    std::string calls;

    bool Exists(std::int32_t) const override { return true; }
    std::int32_t PlayTime(std::int32_t i) override { return playTime[static_cast<std::size_t>(i)]; }
    std::int32_t Length(std::int32_t i) override { return length[static_cast<std::size_t>(i)]; }
    void SetVolume(std::int32_t i, float v) override { Add("volume:" + std::to_string(i) + ':' + Word(v)); }
    void SetFrequencyScalingFactor(std::int32_t i, float f) override {
        Add("frequency:" + std::to_string(i) + ':' + Word(f));
    }
    void Stop(std::int32_t i) override { Add("stop:" + std::to_string(i) + ':'); }
    void Play(std::int32_t i, std::int16_t position, std::uint16_t flags, float speed) override {
        Add("play:" + std::to_string(i) + ':' + Word(static_cast<std::uint32_t>(static_cast<std::uint16_t>(position))) + ',' + Word(static_cast<std::uint32_t>(flags)) + ',' +
            Word(speed));
    }
    void SetPlayFlags(std::int32_t i, std::int32_t flags) override { playFlags[static_cast<std::size_t>(i)] = flags; }

private:
    void Add(const std::string& call) { calls += (calls.empty() ? "" : " ") + call; }
};

// The oracle records the whole pushed dword of Play's position; only its low 16 bits are the
// position (BP), the rest is what the register held.
std::string PositionLow16(std::string calls) {
    std::size_t at = 0;
    while ((at = calls.find("play:", at)) != std::string::npos) {
        const auto colon = calls.find(':', at + 5);
        calls.replace(colon + 1, 4, "0000");
        at = colon;
    }
    return calls;
}

std::string State(const sa::AudioChannelTable& t, const Recorder& r) {
    std::ostringstream out;
    out << t.numAvailable << " /";
    for (auto v : t.soundsInSlot) out << ' ' << v;
    out << " /";
    for (auto v : t.flags) out << ' ' << v;
    out << " /";
    for (auto v : t.volumes) out << ' ' << Word(v);
    out << " /";
    for (auto v : t.gains) out << ' ' << Word(v);
    out << " /";
    for (auto v : t.frequencyFactors) out << ' ' << Word(v);
    out << " / " << Word(t.lastSecondaryMax) << ' ' << Word(t.lastGlobalMax) << ' ' << (t.lastSecondarySlow ? 1 : 0) << ' '
        << (t.lastGlobalSlow ? 1 : 0) << " /";
    for (auto v : r.playFlags) out << ' ' << v;
    return out.str();
}

std::vector<std::string> Split(const std::string& line, const std::string& by) {
    std::vector<std::string> out;
    std::size_t start = 0, at;
    while ((at = line.find(by, start)) != std::string::npos) {
        out.push_back(line.substr(start, at - start));
        start = at + by.size();
    }
    out.push_back(line.substr(start));
    return out;
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: audio_hardware_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    sa::AudioChannelTable table;
    Recorder channels;
    std::string line;
    while (std::getline(fixture, line)) {
        if (line.empty()) {
            continue;
        }
        const auto parts = Split(line, " | ");
        auto head = parts[0];
        std::string times;
        if (const auto semicolon = head.find(" ; "); semicolon != std::string::npos) {
            times = head.substr(semicolon + 3);
            head = head.substr(0, semicolon);
        }
        std::istringstream in(head);
        std::string op;
        in >> op;
        if (op == "convert") {
            std::string kind;
            std::uint32_t value = 0, rate = 0, count = 0;
            in >> kind >> value >> rate >> count;
            const auto channelCount = static_cast<std::uint16_t>(count);
            const std::uint32_t got = kind == "bytes" ? sa::AudioBytesToMs(value, rate, channelCount)
                                                      : sa::AudioMsToBytes(value, rate, channelCount);
            Report(line, parts[1], std::to_string(got));
            continue;
        }
        if (op == "channel_frequency") {
            std::string kind, factor;
            std::uint32_t original = 0, current = 0;
            in >> kind >> original >> current >> factor;
            const std::uint16_t frequency = sa::AudioChannelFrequency(original, Float(factor));
            std::string got = std::to_string(frequency) + ' ';
            got += frequency == current ? "-" : "setfrequency:" + std::to_string(frequency);
            Report(line, parts[1], got);
            continue;
        }
        if (op == "sequence") {
            int sequence = 0, count = 0;
            std::string f[6];
            in >> sequence >> count >> f[0] >> f[1] >> f[2] >> f[3] >> f[4] >> f[5];
            table = sa::AudioChannelTable{};
            channels = Recorder{};
            table.numChannels = table.numAvailable = static_cast<std::uint16_t>(count);
            float* faders[] = {&table.musicMaster, &table.effectsMaster, &table.musicFader, &table.effectsFader,
                               &table.nonStreamFader, &table.streamFader};
            for (int i = 0; i < 6; ++i) {
                *faders[i] = Float(f[i]);
            }
            continue;
        }
        if (!times.empty()) {
            std::istringstream t(times);
            for (int i = 0; i < sa::kAudioMaxChannels; ++i) {
                std::string pair;
                t >> pair;
                const auto comma = pair.find(',');
                channels.playTime[static_cast<std::size_t>(i)] = std::stoi(pair.substr(0, comma));
                channels.length[static_cast<std::size_t>(i)] = std::stoi(pair.substr(comma + 1));
            }
        }
        channels.calls.clear();
        std::string result;
        int channel = 0, slot = 0;
        if (op == "allocate") {
            int count = 0;
            in >> count;
            result = std::to_string(static_cast<std::uint16_t>(table.Allocate(static_cast<std::uint16_t>(count))));
        } else if (op == "volume" || op == "frequency") {
            std::string value;
            in >> channel >> slot >> value;
            if (op == "volume") {
                table.SetVolume(static_cast<std::int16_t>(channel), static_cast<std::uint16_t>(slot), Float(value));
            } else {
                table.SetFrequencyScalingFactor(static_cast<std::int16_t>(channel), static_cast<std::uint16_t>(slot),
                                                Float(value));
            }
        } else if (op == "flags") {
            int flags = 0;
            in >> channel >> slot >> flags;
            table.SetFlags(static_cast<std::int16_t>(channel), static_cast<std::uint16_t>(slot), static_cast<std::int16_t>(flags));
        } else if (op == "playtimes") {
            in >> channel;
            std::array<std::int16_t, sa::kAudioMaxChannels> out;
            out.fill(0x5A5A);
            table.GetPlayTimes(static_cast<std::int16_t>(channel), out.data(), channels);
            for (auto v : out) {
                result += (result.empty() ? "" : " ") + std::to_string(v);
            }
        } else if (op == "play") {
            int sound = 0, bankSlot = 0, position = 0, flags = 0, present = 0, size = 0, rate = 0, loop = 0, ok = 0;
            std::string speed;
            in >> channel >> slot >> sound >> bankSlot >> position >> flags >> speed >> present >> size >> rate >> loop >> ok;
            table.PlaySound(static_cast<std::int16_t>(channel), static_cast<std::uint16_t>(slot),
                            static_cast<std::int16_t>(position), static_cast<std::uint16_t>(flags), Float(speed), channels,
                            [&](std::int32_t) { return present != 0 && ok != 0; });
        } else if (op == "pause") {
            table.PauseAll(channels);
        } else if (op == "stop") {
            in >> channel >> slot;
            table.Stop(static_cast<std::int16_t>(channel), static_cast<std::uint16_t>(slot), channels);
        } else if (op == "faders") {
            std::string f[6];
            in >> f[0] >> f[1] >> f[2] >> f[3] >> f[4] >> f[5];
            float* faders[] = {&table.musicMaster, &table.effectsMaster, &table.musicFader, &table.effectsFader,
                               &table.nonStreamFader, &table.streamFader};
            for (int i = 0; i < 6; ++i) {
                *faders[i] = Float(f[i]);
            }
        } else if (op == "scene") {
            for (auto& v : table.volumes) {
                std::string word;
                in >> word;
                v = Float(word);
            }
            for (auto& v : table.flags) {
                in >> v;
            }
        } else if (op == "rescale") {
            table.Rescale(channels);
        } else {
            std::cerr << "bad fixture line: " << line.substr(0, 80) << '\n';
            return 1;
        }
        Report(line + " [result]", parts[1], result);
        Report(line + " [calls]", PositionLow16(parts[2]), PositionLow16(channels.calls.empty() ? "-" : channels.calls));
        Report(line + " [state]", parts[3], State(table, channels));
    }
    std::cout << "audio hardware exe comparison: " << cases - failures << " of " << cases << " match\n";
    return failures == 0 && cases > 0 ? 0 : 1;
}
