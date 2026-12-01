// The vehicle skid and engine damage sounds against tools/prepare_vehicle_skid_audio_oracle.py:
// UpdateGasPedalAudio (G), ProcessEngineDamage (D) and ProcessVehicleSkidding (K), bit for bit.
// docs/notes/vehicle-audio-damage.ru.md.
#include "AudioVehicleSkid.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;
std::map<char, int> cases, wrong;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

std::uint32_t B(float v) { return std::bit_cast<std::uint32_t>(v); }
float F(std::uint32_t v) { return std::bit_cast<float>(v); }

std::uint32_t Hex(std::istringstream& s) {
    std::string t;
    s >> t;
    return static_cast<std::uint32_t>(std::stoul(t, nullptr, 16));
}

std::string Hex8(float v) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", B(v));
    return text;
}

// The calls after " | ", joined by spaces.
std::string Calls(const std::string& line) {
    const std::size_t bar = line.find(" | ");
    std::string calls = bar == std::string::npos ? std::string() : line.substr(bar + 3);
    while (!calls.empty() && (calls.back() == ' ' || calls.back() == '\r')) calls.pop_back();
    return calls;
}

bool GasCase(std::istringstream& s) {
    const float revs = F(Hex(s)), gas = F(Hex(s));
    const std::uint32_t want = Hex(s);
    const float got = sa::AudioUpdateGasPedalRevs(revs, gas);
    const bool ok = B(got) == want;
    if (!ok && wrong['G'] < 5) std::printf("FAIL G case %d: %08x / %08x\n", cases['G'], B(got), want);
    return ok;
}

bool DamageCase(std::istringstream& s, const std::string& line) {
    sa::AudioEngineDamageInputs in;
    in.health = F(Hex(s));
    int drowning = 0, engineOn = 0, soundType = 0, stopped = 0, transmission = 0, held9 = 0, held10 = 0;
    s >> drowning >> engineOn >> soundType >> stopped >> transmission;
    in.speed = F(Hex(s));
    in.maxVelocity = F(Hex(s));
    s >> held9 >> held10;
    in.drowning = drowning != 0;
    in.engineOn = engineOn != 0;
    in.soundType = static_cast<std::int8_t>(soundType);
    in.soundsStopped = stopped != 0;
    in.hasTransmission = transmission != 0;
    const sa::AudioEngineDamagePlan plan = sa::AudioPlanEngineDamage(in);
    // ProcessEngineDamage's calls: engine sound 9, then 10; a held sound stops when not played.
    std::vector<std::string> calls;
    if (plan.engine.play) {
        calls.push_back("U:9,5,143,28," + Hex8(plan.engine.speed) + "," + Hex8(plan.engine.volume) + ",3f800000");
    } else if (held9) {
        calls.push_back("X:9");
    }
    if (plan.fire.play) {
        calls.push_back("U:10,19,138,2," + Hex8(plan.fire.speed) + "," + Hex8(plan.fire.volume) + ",40200000");
    } else if (held10) {
        calls.push_back("X:10");
    }
    std::string got;
    for (const std::string& c : calls) got += (got.empty() ? "" : " ") + c;
    const bool ok = got == Calls(line);
    if (!ok && wrong['D'] < 5) std::printf("FAIL D case %d: [%s] / [%s]\n", cases['D'], got.c_str(), Calls(line).c_str());
    return ok;
}

bool SkidCase(std::istringstream& s, const std::string& line) {
    sa::AudioSkidInputs in;
    int soundType = 0, contact = 0, timeStep = 0, drive = 0, surface = 0;
    s >> soundType >> in.vehicleType >> contact >> timeStep;
    for (auto& state : in.wheelStates) s >> state;
    for (auto& count : in.wheelCounts) count = F(Hex(s));
    in.gasRevs = F(Hex(s));
    s >> drive;
    in.speed = F(Hex(s));
    s >> surface;
    in.soundType = static_cast<std::int8_t>(soundType);
    in.contactWheels = static_cast<std::uint8_t>(contact);
    in.timeStepNonZero = timeStep != 0;
    in.driveType = static_cast<char>(drive);
    in.grass = surface == 1;
    in.longGrass = surface == 2;
    in.gravel = surface == 3;
    in.sand = surface == 4;
    in.water = surface == 5;
    if (in.vehicleType == 9) {
        in.wheelStates[2] = in.wheelStates[3] = 0; // the bike's array has two
    }
    const sa::AudioSkidPlan plan = sa::AudioPlanVehicleSkid(in);
    const std::string got = plan.touched
        ? "P:" + std::to_string(plan.sound) + "," + Hex8(plan.speed) + "," + Hex8(plan.volume) : std::string();
    const bool ok = got == Calls(line);
    if (!ok && wrong['K'] < 5) std::printf("FAIL K case %d: [%s] / [%s]\n", cases['K'], got.c_str(), Calls(line).c_str());
    return ok;
}

void Behaviour() {
    Check(sa::AudioUpdateGasPedalRevs(0.f, 1.f) == std::bit_cast<float>(0x3DB851ECu), "the revs rise by 0.09");
    Check(sa::AudioUpdateGasPedalRevs(1.f, 0.f) == 1.f - std::bit_cast<float>(0x3D8F5C29u), "and fall by 0.07");
    sa::AudioEngineDamageInputs in;
    in.health = 1000.f;
    in.engineOn = true;
    Check(!sa::AudioPlanEngineDamage(in).engine.play, "a healthy engine is quiet");
    in.health = 500.f;
    Check(sa::AudioPlanEngineDamage(in).engine.play && !sa::AudioPlanEngineDamage(in).fire.play,
          "below 650 the engine splutters");
    in.health = 300.f;
    Check(sa::AudioPlanEngineDamage(in).fire.play, "below 390 a car's engine burns");
    in.soundType = 1;
    Check(!sa::AudioPlanEngineDamage(in).fire.play, "a motorcycle has no fire loop");
    sa::AudioSkidInputs skid;
    skid.soundType = 2;
    skid.vehicleType = 9;
    skid.contactWheels = 2;
    skid.driveType = 'R';
    skid.wheelStates = {0, 2, 0, 0};
    skid.wheelCounts = {1.f, 1.f, 0.f, 0.f};
    skid.speed = 0.5f;
    const sa::AudioSkidPlan plan = sa::AudioPlanVehicleSkid(skid);
    Check(plan.sound == 0 && plan.volume > -100.f, "a bicycle's skidding rear wheel plays the tyre loop");
    skid.wheelStates = {0, 0, 0, 0};
    Check(sa::AudioPlanVehicleSkid(skid).sound == -1, "rolling plays no skid");
}

}  // namespace

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        std::ifstream file(argv[1]);
        if (!file) {
            std::printf("FAIL: cannot open %s\n", argv[1]);
            return 1;
        }
        std::string text;
        while (std::getline(file, text)) {
            if (text.size() < 2) continue;
            const char kind = text[0];
            std::istringstream s(text.substr(2));
            bool ok = false;
            switch (kind) {
            case 'G': ok = GasCase(s); break;
            case 'D': ok = DamageCase(s, text); break;
            case 'K': ok = SkidCase(s, text); break;
            default: continue;
            }
            if (!ok) {
                ++wrong[kind];
                ++failures;
            }
            ++cases[kind];
        }
        for (const auto& [kind, count] : cases) {
            std::printf("  %c: %d cases, %d wrong\n", kind, count, wrong[kind]);
        }
    }
    std::printf("vehicle_skid_audio_comparison: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
