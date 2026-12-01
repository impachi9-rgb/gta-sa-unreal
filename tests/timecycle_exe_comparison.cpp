#include "TimeCycle.h"

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// sa::TimeCycle against the CTimeCycle functions of gta_sa.exe 1.0 US run in Unicorn
// (tools/prepare_timecycle_exe_oracle.py). Each sequence loads a generated timecyc.dat, adds
// zones and runs updates, point queries, far-clip queries and extra-colour switches on one state;
// tables, boxes, colour sets and the state each call leaves are compared bit for bit.
// Argument: fixture file.
namespace {

int failures = 0;
int cases = 0;

std::uint32_t Hex(const std::string& s) { return static_cast<std::uint32_t>(std::stoul(s, nullptr, 16)); }
float Float(const std::string& s) { return std::bit_cast<float>(Hex(s)); }

std::vector<std::uint8_t> Bytes(const std::string& hex) {
    std::vector<std::uint8_t> out(hex.size() / 2);
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<std::uint8_t>(std::stoul(hex.substr(2 * i, 2), nullptr, 16));
    }
    return out;
}

template <typename T>
void Put(std::vector<std::uint8_t>& out, std::size_t offset, T value) {
    std::memcpy(out.data() + offset, &value, sizeof(T));
}

template <typename T>
T Get(const std::vector<std::uint8_t>& in, std::size_t offset) {
    T value;
    std::memcpy(&value, in.data() + offset, sizeof(T));
    return value;
}

// CColourSet as the executable lays it out (0xAC bytes); the padding after the pole shadow and
// the water fog alpha is left as it was.
std::vector<std::uint8_t> Layout(const sa::ColourSet& c, std::vector<std::uint8_t> out) {
    const float floats0[] = {c.ambientRed, c.ambientGreen, c.ambientBlue, c.ambientRedObj, c.ambientGreenObj,
        c.ambientBlueObj, c.ambientBeforeBrightnessRed, c.ambientBeforeBrightnessGreen, c.ambientBeforeBrightnessBlue};
    for (int i = 0; i < 9; ++i) {
        Put(out, 4 * i, floats0[i]);
    }
    const std::uint16_t sky[] = {c.skyTopRed, c.skyTopGreen, c.skyTopBlue, c.skyBottomRed, c.skyBottomGreen,
        c.skyBottomBlue, c.sunCoreRed, c.sunCoreGreen, c.sunCoreBlue, c.sunCoronaRed, c.sunCoronaGreen, c.sunCoronaBlue};
    for (int i = 0; i < 12; ++i) {
        Put(out, 0x24 + 2 * i, sky[i]);
    }
    Put(out, 0x3C, c.sunSize);
    Put(out, 0x40, c.spriteSize);
    Put(out, 0x44, c.spriteBrightness);
    Put(out, 0x48, c.shadowStrength);
    Put(out, 0x4A, c.lightShadowStrength);
    Put(out, 0x4C, c.poleShadowStrength);
    Put(out, 0x50, c.farClip);
    Put(out, 0x54, c.fogStart);
    Put(out, 0x58, c.lightsOnGroundBrightness);
    const std::uint16_t clouds[] = {c.lowCloudsRed, c.lowCloudsGreen, c.lowCloudsBlue, c.fluffyCloudsBottomRed,
        c.fluffyCloudsBottomGreen, c.fluffyCloudsBottomBlue};
    for (int i = 0; i < 6; ++i) {
        Put(out, 0x5C + 2 * i, clouds[i]);
    }
    const float floats1[] = {c.waterRed, c.waterGreen, c.waterBlue, c.waterAlpha, c.postFx1Red, c.postFx1Green,
        c.postFx1Blue, c.postFx1Alpha, c.postFx2Red, c.postFx2Green, c.postFx2Blue, c.postFx2Alpha, c.cloudAlpha};
    for (int i = 0; i < 13; ++i) {
        Put(out, 0x68 + 4 * i, floats1[i]);
    }
    Put(out, 0x9C, c.highLightMinIntensity);
    Put(out, 0xA0, c.waterFogAlpha);
    Put(out, 0xA4, c.illumination);
    Put(out, 0xA8, c.lodDistMult);
    return out;
}

sa::ColourSet FromLayout(const std::vector<std::uint8_t>& in) {
    sa::ColourSet c;
    float* floats0[] = {&c.ambientRed, &c.ambientGreen, &c.ambientBlue, &c.ambientRedObj, &c.ambientGreenObj,
        &c.ambientBlueObj, &c.ambientBeforeBrightnessRed, &c.ambientBeforeBrightnessGreen, &c.ambientBeforeBrightnessBlue};
    for (int i = 0; i < 9; ++i) {
        *floats0[i] = Get<float>(in, 4 * i);
    }
    std::uint16_t* sky[] = {&c.skyTopRed, &c.skyTopGreen, &c.skyTopBlue, &c.skyBottomRed, &c.skyBottomGreen,
        &c.skyBottomBlue, &c.sunCoreRed, &c.sunCoreGreen, &c.sunCoreBlue, &c.sunCoronaRed, &c.sunCoronaGreen,
        &c.sunCoronaBlue};
    for (int i = 0; i < 12; ++i) {
        *sky[i] = Get<std::uint16_t>(in, 0x24 + 2 * i);
    }
    c.sunSize = Get<float>(in, 0x3C);
    c.spriteSize = Get<float>(in, 0x40);
    c.spriteBrightness = Get<float>(in, 0x44);
    c.shadowStrength = Get<std::int16_t>(in, 0x48);
    c.lightShadowStrength = Get<std::int16_t>(in, 0x4A);
    c.poleShadowStrength = Get<std::int16_t>(in, 0x4C);
    c.farClip = Get<float>(in, 0x50);
    c.fogStart = Get<float>(in, 0x54);
    c.lightsOnGroundBrightness = Get<float>(in, 0x58);
    std::uint16_t* clouds[] = {&c.lowCloudsRed, &c.lowCloudsGreen, &c.lowCloudsBlue, &c.fluffyCloudsBottomRed,
        &c.fluffyCloudsBottomGreen, &c.fluffyCloudsBottomBlue};
    for (int i = 0; i < 6; ++i) {
        *clouds[i] = Get<std::uint16_t>(in, 0x5C + 2 * i);
    }
    float* floats1[] = {&c.waterRed, &c.waterGreen, &c.waterBlue, &c.waterAlpha, &c.postFx1Red, &c.postFx1Green,
        &c.postFx1Blue, &c.postFx1Alpha, &c.postFx2Red, &c.postFx2Green, &c.postFx2Blue, &c.postFx2Alpha, &c.cloudAlpha};
    for (int i = 0; i < 13; ++i) {
        *floats1[i] = Get<float>(in, 0x68 + 4 * i);
    }
    c.highLightMinIntensity = Get<std::int32_t>(in, 0x9C);
    c.waterFogAlpha = Get<std::uint16_t>(in, 0xA0);
    c.illumination = Get<float>(in, 0xA4);
    c.lodDistMult = Get<float>(in, 0xA8);
    return c;
}

std::string Hexed(const std::vector<std::uint8_t>& bytes) {
    std::ostringstream out;
    for (auto b : bytes) {
        out << "0123456789abcdef"[b >> 4] << "0123456789abcdef"[b & 15];
    }
    return out.str();
}

std::string Word(float value) {
    std::ostringstream out;
    out.width(8);
    out.fill('0');
    out << std::hex << std::bit_cast<std::uint32_t>(value);
    return out.str();
}

// The state line the oracle writes (state_text): colour set, stored value, sun, ped shadow, fog
// reduction, extra colour, grey below the horizon and the brightness added to the ambient.
// The stored value index is not part of the port's interface; the values at it are.
std::string State(const sa::TimeCycle& cycle, const std::string& expected) {
    std::istringstream in(expected);
    std::string current, stored;
    in >> current >> stored;
    std::ostringstream out;
    out << Hexed(Layout(cycle.Current(), Bytes(current))) << ' ' << stored;
    const auto sun = cycle.VectorToSun();
    const auto shadow = cycle.PedShadow();
    for (float v : {sun.x, sun.y, sun.z, shadow.frontX, shadow.frontY, shadow.sideX, shadow.sideY,
             shadow.displacementX, shadow.displacementY}) {
        out << ' ' << Word(v);
    }
    out << ' ' << cycle.FogReduction() << ' ' << Word(cycle.ExtraColourInter()) << ' '
        << (cycle.ExtraColourOn() ? 1 : 0) << ' ' << cycle.ExtraColour() << ' ' << cycle.ExtraColourWeather();
    const auto grey = cycle.BelowHorizonGrey();
    out << ' ' << Hexed({grey.red, grey.green, grey.blue});
    const auto added = cycle.BrightnessAddedToAmbient();
    out << ' ' << Word(added.x) << ' ' << Word(added.y) << ' ' << Word(added.z);
    return out.str();
}

void Report(const std::string& what, const std::string& expected, const std::string& actual) {
    ++cases;
    if (expected != actual) {
        if (++failures <= 12) {
            std::size_t at = 0;
            while (at < expected.size() && at < actual.size() && expected[at] == actual[at]) {
                ++at;
            }
            const auto from = at < 16 ? 0 : at - 16;
            std::cerr << what << "\n  first difference at column " << at << "\n  exe:  " << expected.substr(from, 64)
                      << "\n  port: " << actual.substr(from, 64) << '\n';
        }
    }
}

// The inputs the oracle writes (input_text) as the port's game inputs.
sa::TimeCycleInputs Inputs(std::istringstream& in) {
    int hours, minutes, seconds, oldWeather, newWeather;
    std::string interp, cx, cy, cz, forward, lights, under, tunnel, step;
    int forceRain, playerNoRain, camNoRain, cutscene, brightness, postFxCutscene, night, infrared;
    in >> hours >> minutes >> seconds >> oldWeather >> newWeather >> interp >> cx >> cy >> cz >> forward >> lights
        >> under >> tunnel >> step >> forceRain >> playerNoRain >> camNoRain >> cutscene >> brightness >> postFxCutscene
        >> night >> infrared;
    sa::TimeCycleInputs i;
    const auto h = static_cast<std::uint8_t>(hours);
    const auto m = static_cast<std::uint8_t>(minutes);
    const auto s = static_cast<std::uint16_t>(seconds);
    i.hoursToday = sa::ClockHoursToday(h, m, s);
    i.minutesToday = sa::ClockMinutesToday(h, m, s);
    i.oldWeather = static_cast<std::int16_t>(oldWeather);
    i.newWeather = static_cast<std::int16_t>(newWeather);
    i.weatherInterpolation = Float(interp);
    i.cameraPosition = {Float(cx), Float(cy), Float(cz)};
    i.cameraForwardZ = Float(forward);
    i.lightsMult = Float(lights);
    i.underwaterness = Float(under);
    i.inTunnelness = Float(tunnel);
    i.timeStep = Float(step);
    i.scriptsForceRain = forceRain != 0;
    i.noRainZone = playerNoRain != 0 || camNoRain != 0;
    i.cutsceneRunning = cutscene != 0;
    i.brightness = brightness;
    i.postEffectsInCutscene = postFxCutscene != 0;
    i.nightVision = night != 0;
    i.infraredVision = infrared != 0;
    return i;
}

template <typename Grid>
void AppendTable(std::vector<std::string>& out, const Grid& grid) {
    for (const auto& row : grid) {
        for (auto v : row) {
            out.push_back(std::to_string(static_cast<int>(v)));
        }
    }
}

std::string Tables(const sa::TimeCycleTables& t) {
    std::vector<std::string> v;
    for (const auto* g : {&t.ambientRed, &t.ambientGreen, &t.ambientBlue, &t.ambientRedObj, &t.ambientGreenObj,
             &t.ambientBlueObj, &t.skyTopRed, &t.skyTopGreen, &t.skyTopBlue, &t.skyBottomRed, &t.skyBottomGreen,
             &t.skyBottomBlue, &t.sunCoreRed, &t.sunCoreGreen, &t.sunCoreBlue, &t.sunCoronaRed, &t.sunCoronaGreen,
             &t.sunCoronaBlue}) {
        AppendTable(v, *g);
    }
    for (const auto* g : {&t.sunSize, &t.spriteSize, &t.spriteBrightness}) {
        AppendTable(v, *g);
    }
    for (const auto* g : {&t.shadowStrength, &t.lightShadowStrength, &t.poleShadowStrength}) {
        AppendTable(v, *g);
    }
    AppendTable(v, t.farClip);
    AppendTable(v, t.fogStart);
    for (const auto* g : {&t.lightsOnGroundBrightness, &t.lowCloudsRed, &t.lowCloudsGreen, &t.lowCloudsBlue,
             &t.fluffyCloudsBottomRed, &t.fluffyCloudsBottomGreen, &t.fluffyCloudsBottomBlue, &t.waterRed,
             &t.waterGreen, &t.waterBlue, &t.waterAlpha, &t.postFx1Red, &t.postFx1Green, &t.postFx1Blue,
             &t.postFx1Alpha, &t.postFx2Red, &t.postFx2Green, &t.postFx2Blue, &t.postFx2Alpha, &t.cloudAlpha,
             &t.highLightMinIntensity, &t.waterFogAlpha, &t.directionalMult}) {
        AppendTable(v, *g);
    }
    std::string out;
    for (const auto& s : v) {
        out += (out.empty() ? "" : " ") + s;
    }
    return out;
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: timecycle_exe_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    sa::TimeCycle cycle;
    std::string text;
    std::string line;
    int sequence = -1;
    while (std::getline(fixture, line)) {
        const auto space = line.find(' ');
        const std::string op = line.substr(0, space);
        const std::string rest = space == std::string::npos ? std::string{} : line.substr(space + 1);
        const auto bar = rest.find(" | ");
        std::istringstream args(rest.substr(0, bar));
        const std::string where = "sequence " + std::to_string(sequence) + ": " + line.substr(0, 120);
        if (op == "sequence") {
            args >> sequence;
            cycle = sa::TimeCycle{};
            text.clear();
        } else if (op == "line") {
            text += rest + "\n";
        } else if (op == "tables") {
            std::string error;
            if (!cycle.Load(text, &error)) {
                std::cerr << "sequence " << sequence << ": load failed: " << error << '\n';
                ++failures;
            }
            Report(where.substr(0, 40) + " tables", rest, Tables(cycle.Tables()));
        } else if (op == "dirn") {
            const auto d = sa::TimeCycle::DirnLightToSun();
            Report(where, rest, Word(d.x) + ' ' + Word(d.y) + ' ' + Word(d.z));
        } else if (op == "start_state") {
            Report(where.substr(0, 40), rest, State(cycle, rest));
        } else if (op == "addone") {
            std::string v[11];
            for (auto& s : v) {
                args >> s;
            }
            const auto raw = Bytes(rest.substr(bar + 3));
            cycle.AddBox({Float(v[0]), Float(v[1]), Float(v[2])}, {Float(v[3]), Float(v[4]), Float(v[5])},
                static_cast<std::int16_t>(std::stoi(v[6])), std::stoi(v[7]), Float(v[8]), Float(v[9]), Float(v[10]));
            const auto& box = cycle.Boxes().back();
            std::vector<std::uint8_t> got(raw);
            const float corners[] = {box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z};
            for (int i = 0; i < 6; ++i) {
                Put(got, 4 * i, corners[i]);
            }
            Put(got, 0x18, box.farClip);
            Put(got, 0x1A, box.lodDistMult);
            Put(got, 0x1C, box.extraColour);
            Put(got, 0x20, box.strength);
            Put(got, 0x24, box.falloff);
            Report(where, Hexed(raw), Hexed(got));
        } else if (op == "start" || op == "stop") {
            int a = 0, b = 0;
            args >> a;
            if (op == "start") {
                args >> b;
                cycle.StartExtraColour(a, b != 0);
            } else {
                cycle.StopExtraColour(a != 0);
            }
            const std::string expected = rest.substr(bar + 3);
            Report(where, expected, State(cycle, expected));
        } else if (op == "update") {
            const auto inputs = Inputs(args);
            cycle.Update(inputs);
            const std::string expected = rest.substr(bar + 3);
            Report(where, expected, State(cycle, expected));
        } else if (op == "calc" || op == "farclip") {
            std::string px, py, pz;
            args >> px >> py >> pz;
            const sa::Vector3 point{Float(px), Float(py), Float(pz)};
            const auto inputs = Inputs(args);
            const auto bar2 = rest.find(" | ", bar + 3);
            const std::string result = rest.substr(bar + 3, bar2 - bar - 3);
            const std::string expected = rest.substr(bar2 + 3);
            std::string got;
            if (op == "calc") {
                // The oracle's target starts with random bytes; only the padding keeps them.
                auto set = FromLayout(std::vector<std::uint8_t>(0xAC, 0xA5));
                cycle.CalcColoursForPoint(point, set, inputs);
                got = Hexed(Layout(set, Bytes(result)));
            } else {
                got = Word(cycle.FindFarClipForCoors(point, inputs));
            }
            Report(where + " result", result, got);
            Report(where + " state", expected, State(cycle, expected));
        } else if (!line.empty()) {
            std::cerr << "bad fixture line: " << line.substr(0, 80) << '\n';
            return 1;
        }
    }
    std::cout << "timecycle exe comparison: " << cases - failures << " of " << cases << " match\n";
    return failures == 0 && cases > 0 ? 0 : 1;
}
