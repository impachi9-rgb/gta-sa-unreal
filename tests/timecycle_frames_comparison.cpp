// Compares sa::TimeCycle with the original game's own CTimeCycle::m_CurrentColours on its frames.
//
// FrameCapture.asi (tools/frame-capture) logs, for every frame of the clean original, the clock,
// the weather (old/new/forced) and the "timecycle DNBalance ..." line read from 0xB7C4A0,
// 0x8D12C0 and the vector to the sun (docs/notes/dawn-colours.ru.md). This test runs the port's
// TimeCycle with the same clock, weather and camera position (the player is moved to the camera)
// and compares every logged field: the sky, the colour filter passes, the ambient colours, the sun
// core, corona and size, fog and far clip, and CTimeCycle's vector to the sun.
//
//   timecycle_frames_comparison <timecyc.dat> <FrameCapture.log> [content root]
//
// Registered by CMake when SA_TIMECYCLE_FRAMES_LOG and SA_TIMECYCLE_DAT are set; skipped otherwise.
// Only frames with weather old == new == forced are used (no weather blend to reproduce). With a
// content root, the "tcyc" zones of the level IPLs are loaded as the host does (maps/default.dat,
// then maps/gta.dat; ASaBootstrapGameMode::LoadTimeCycle).
#include "MapData.h"
#include "TimeCycle.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct Frame {
    std::string name;
    int oldWeather{-1}, newWeather{-1}, forcedWeather{-1};
    int hours{}, minutes{};
    sa::Vector3 player{};
    std::map<std::string, std::vector<double>> fields;
};

const std::vector<std::pair<std::string, int>> kFields = {{"DNBalance", 1}, {"ambient", 3}, {"ambientObj", 3},
    {"skyTop", 3}, {"skyBottom", 3}, {"postFx1", 4}, {"postFx2", 4}, {"fogStart", 1}, {"farClip", 1},
    {"sunCore", 3}, {"sunCorona", 3}, {"sunSize", 1}, {"beforeBrightness", 3}, {"toSun", 3}};

std::map<std::string, std::vector<double>> ParseFields(const std::string& line) {
    std::map<std::string, std::vector<double>> out;
    for (const auto& [name, count] : kFields) {
        const std::string key = " " + name + " ";
        const auto at = line.find(key);
        if (at == std::string::npos) {
            continue;
        }
        std::istringstream in(line.substr(at + key.size()));
        std::vector<double> values;
        for (int i = 0; i < count; ++i) {
            double v{};
            if (!(in >> v)) {
                break;
            }
            values.push_back(v);
            in.ignore(1); // the comma or period after the last value
        }
        if (static_cast<int>(values.size()) == count) {
            out[name] = values;
        }
    }
    return out;
}

std::string ReadFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

std::size_t LoadBoxes(sa::TimeCycle& cycle, const std::string& root) {
    std::size_t boxes = 0;
    for (const char* level : {"/maps/default.dat", "/maps/gta.dat"}) {
        for (const auto& directive : sa::ParseLevelFile(ReadFile(root + level))) {
            if (directive.keyword != "IPL") {
                continue;
            }
            const std::string ipl = ReadFile(root + "/" + directive.path);
            if (ipl.size() >= 4 && ipl.compare(0, 4, "bnry") == 0) {
                continue;
            }
            boxes += cycle.AddIplModifiers(ipl);
        }
    }
    return boxes;
}

std::vector<Frame> ReadFrames(const std::string& path) {
    std::ifstream file(path);
    std::map<std::string, Frame> byName;
    Frame current;
    bool open = false;
    std::string line;
    while (std::getline(file, line)) {
        const auto written = line.find(": ");
        if (!line.empty() && line[0] != ' ' && line.find(" written to ") != std::string::npos && written != std::string::npos) {
            current = Frame{};
            current.name = line.substr(0, written);
            const auto w = line.find("(weather old ");
            const auto t = line.find("forced ");
            if (w == std::string::npos || t == std::string::npos ||
                std::sscanf(line.c_str() + w, "(weather old %d new %d forced %d, %d:%d", &current.oldWeather,
                    &current.newWeather, &current.forcedWeather, &current.hours, &current.minutes) != 5) {
                open = false;
                continue;
            }
            open = true;
            continue;
        }
        if (!open) {
            continue;
        }
        if (line.rfind("  player ", 0) == 0) {
            std::sscanf(line.c_str(), "  player %f %f %f", &current.player.x, &current.player.y, &current.player.z);
        } else if (line.rfind("  timecycle DNBalance", 0) == 0) {
            current.fields = ParseFields(" " + line.substr(12));
            byName[current.name] = current; // the last capture of a name wins
            open = false;
        }
    }
    std::vector<Frame> frames;
    for (auto& [name, frame] : byName) {
        frames.push_back(frame);
    }
    return frames;
}

double Tolerance(const std::string& field, double value) {
    if (field == "skyTop" || field == "skyBottom" || field == "sunCore" || field == "sunCorona") {
        return 0.0; // integers in CColourSet
    }
    // The log prints 4 decimals (1 for the colour filter, fog and far clip).
    if (field.rfind("postFx", 0) == 0 || field == "fogStart" || field == "farClip") {
        return 0.051 + std::abs(value) * 1e-6;
    }
    return 0.00051 + std::abs(value) * 1e-6;
}

std::vector<double> PortField(const sa::TimeCycle& cycle, const std::string& field, float dnBalance) {
    const auto& c = cycle.Current();
    const auto sun = cycle.VectorToSun();
    if (field == "DNBalance") return {dnBalance};
    if (field == "ambient") return {c.ambientRed, c.ambientGreen, c.ambientBlue};
    if (field == "ambientObj") return {c.ambientRedObj, c.ambientGreenObj, c.ambientBlueObj};
    if (field == "skyTop") return {double(c.skyTopRed), double(c.skyTopGreen), double(c.skyTopBlue)};
    if (field == "skyBottom") return {double(c.skyBottomRed), double(c.skyBottomGreen), double(c.skyBottomBlue)};
    if (field == "postFx1") return {c.postFx1Red, c.postFx1Green, c.postFx1Blue, c.postFx1Alpha};
    if (field == "postFx2") return {c.postFx2Red, c.postFx2Green, c.postFx2Blue, c.postFx2Alpha};
    if (field == "fogStart") return {c.fogStart};
    if (field == "farClip") return {c.farClip};
    if (field == "sunCore") return {double(c.sunCoreRed), double(c.sunCoreGreen), double(c.sunCoreBlue)};
    if (field == "sunCorona") return {double(c.sunCoronaRed), double(c.sunCoronaGreen), double(c.sunCoronaBlue)};
    if (field == "sunSize") return {c.sunSize};
    if (field == "beforeBrightness")
        return {c.ambientBeforeBrightnessRed, c.ambientBeforeBrightnessGreen, c.ambientBeforeBrightnessBlue};
    if (field == "toSun") return {sun.x, sun.y, sun.z};
    return {};
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: timecycle_frames_comparison <timecyc.dat> <FrameCapture.log> [prefix]\n";
        return 2;
    }
    const std::string text = ReadFile(argv[1]);
    sa::TimeCycle cycle;
    std::string error;
    if (!cycle.Load(text, &error)) {
        std::cerr << "timecyc.dat: " << error << '\n';
        return 2;
    }
    if (argc > 3) {
        std::cout << LoadBoxes(cycle, argv[3]) << " timecycle boxes from the level IPLs\n";
    }
    const auto frames = ReadFrames(argv[2]);
    int compared = 0, failures = 0, values = 0;
    for (const auto& frame : frames) {
        if (frame.oldWeather != frame.newWeather || frame.newWeather != frame.forcedWeather || frame.fields.empty()) {
            continue;
        }
        sa::TimeCycleInputs in;
        in.minutesToday = sa::ClockMinutesToday(static_cast<std::uint8_t>(frame.hours),
            static_cast<std::uint8_t>(frame.minutes), 0);
        in.hoursToday = sa::ClockHoursToday(static_cast<std::uint8_t>(frame.hours),
            static_cast<std::uint8_t>(frame.minutes), 0);
        in.oldWeather = in.newWeather = static_cast<std::int16_t>(frame.newWeather);
        in.cameraPosition = frame.player;
        // Several steps, as the original held the clock and weather for the frames it waited.
        for (int step = 0; step < 32; ++step) {
            cycle.Update(in);
        }
        const float dnBalance = sa::DayNightBalance(in.minutesToday);
        ++compared;
        for (const auto& [field, count] : kFields) {
            const auto it = frame.fields.find(field);
            if (it == frame.fields.end()) {
                continue;
            }
            const auto port = PortField(cycle, field, dnBalance);
            for (int i = 0; i < count; ++i) {
                ++values;
                const double diff = port[i] - it->second[i];
                if (std::abs(diff) > Tolerance(field, it->second[i])) {
                    ++failures;
                    std::cout << frame.name << " (" << frame.hours << ':' << frame.minutes << " weather "
                              << frame.newWeather << "): " << field << '[' << i << "] original " << it->second[i]
                              << ", port " << port[i] << '\n';
                }
            }
        }
    }
    std::cout << compared << " frames, " << values << " values, " << failures << " differ\n";
    if (compared == 0) {
        std::cerr << "no frame with a timecycle line and a single forced weather\n";
        return 2;
    }
    return failures == 0 ? 0 : 1;
}
