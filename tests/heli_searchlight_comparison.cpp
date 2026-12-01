// The helicopter searchlight and the police gunner (HeliSearchLight.h): behaviour checks, then,
// with a fixture from tools/prepare_heli_searchlight_oracle.py, a bit-for-bit comparison with
// CHeli::ProcessControl 0x6C7050..0x6C77EC run in Unicorn. docs/notes/aircraft.ru.md.
#include "HeliSearchLight.h"

#include <bit>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {

int failures = 0;
int compared = 0;

void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
#pragma warning(suppress: 4996)
        if (failures < 40 || std::getenv("SA_HELI_SEARCHLIGHT_ALL")) {
            std::cerr << "FAILED: " << what << '\n';
        }
    }
}

std::uint32_t B(float v) { return std::bit_cast<std::uint32_t>(v); }

class Reader {
public:
    explicit Reader(std::istringstream& in) : in_(in) {}
    float F() {
        std::string hex;
        in_ >> hex;
        return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
    }
    std::int64_t I() {
        std::int64_t v = 0;
        in_ >> v;
        return v;
    }
    sa::Vector3 V() {
        const float x = F(), y = F(), z = F();
        return {x, y, z};
    }
    void Bar() {
        std::string bar;
        in_ >> bar;
        if (bar != "|") {
            throw std::runtime_error("expected | got " + bar);
        }
    }

private:
    std::istringstream& in_;
};

sa::HeliSearchLightState ReadState(Reader& r) {
    sa::HeliSearchLightState s;
    s.enabled = r.I() != 0;
    s.intensity = r.F();
    for (float& x : s.historyX) x = r.F();
    for (float& y : s.historyY) y = r.F();
    s.historyTime = static_cast<std::uint32_t>(r.I());
    s.target = r.V();
    s.lastSightTime = static_cast<std::uint32_t>(r.I());
    s.nextShotTime = static_cast<std::uint32_t>(r.I());
    s.closeTime = static_cast<std::uint32_t>(r.I());
    return s;
}

bool Same(const sa::Vector3& a, const sa::Vector3& b) { return B(a.x) == B(b.x) && B(a.y) == B(b.y) && B(a.z) == B(b.z); }

void Replay(std::istringstream& stream, int line) {
    Reader r(stream);
    sa::HeliSearchLightInputs in;
    in.timeInMilliseconds = static_cast<std::uint32_t>(r.I());
    in.previousTimeInMilliseconds = static_cast<std::uint32_t>(r.I());
    in.hornJustDown = r.I() != 0;
    in.physicalFlags = static_cast<std::uint32_t>(r.I());
    in.playerNoRain = r.I() != 0;
    in.heliType = static_cast<std::uint8_t>(r.I());
    in.modelId = static_cast<std::int16_t>(r.I());
    in.status = static_cast<std::uint8_t>(r.I());
    in.followFlag = r.I() != 0;
    in.hasFollowEntity = r.I() != 0;
    in.followPosition = r.V();
    in.followSpeed = r.V();
    in.matrix.right = r.V();
    in.matrix.forward = r.V();
    in.matrix.up = r.V();
    in.matrix.position = r.V();
    in.moveSpeed = r.V();
    in.playerVehicleSubType = static_cast<std::int32_t>(r.I());
    in.playerEntityPosition = r.V();
    in.playerEntitySpeed = r.V();
    in.wantedLevel = static_cast<std::int32_t>(r.I());
    in.wantedFlags = static_cast<std::uint8_t>(r.I());
    in.noPolice = r.I() != 0;
    const bool sight = r.I() != 0;
    const std::int32_t rands[3] = {static_cast<std::int32_t>(r.I()), static_cast<std::int32_t>(r.I()),
                                   static_cast<std::int32_t>(r.I())};
    const float unit = r.F();
    r.Bar();
    sa::HeliSearchLightState state = ReadState(r);
    r.Bar();
    const sa::HeliSearchLightState want = ReadState(r);
    r.Bar();
    const bool wantSay = r.I() != 0, wantFired = r.I() != 0;
    const sa::Vector3 wantStart = r.V(), wantEnd = r.V();
    const bool wantSight = r.I() != 0;
    const sa::Vector3 wantFrom = r.V(), wantTo = r.V();
    const std::int64_t wantRands = r.I();

    int used = 0;
    bool sightChecked = false;
    sa::Vector3 from{}, to{};
    in.random = [&] { return used < 3 ? rands[used++] : (++used, 0); };
    in.randomUnit = [&] { return unit; };
    in.lineOfSightClear = [&](const sa::Vector3& a, const sa::Vector3& b) {
        sightChecked = true;
        from = a;
        to = b;
        return sight;
    };
    const sa::HeliSearchLightOutputs out = sa::ProcessHeliSearchLight(state, in);
    const std::string where = "line " + std::to_string(line) + " ";
    Check(state.enabled == want.enabled, where + "enabled");
    Check(B(state.intensity) == B(want.intensity), where + "intensity");
    for (int i = 0; i < 6; ++i) {
        Check(B(state.historyX[i]) == B(want.historyX[i]) && B(state.historyY[i]) == B(want.historyY[i]),
              where + "history " + std::to_string(i));
    }
    Check(state.historyTime == want.historyTime, where + "historyTime");
    Check(Same(state.target, want.target), where + "target");
    Check(state.lastSightTime == want.lastSightTime, where + "lastSightTime");
    Check(state.nextShotTime == want.nextShotTime, where + "nextShotTime");
    Check(state.closeTime == want.closeTime, where + "closeTime");
    Check(out.sayPedless == wantSay, where + "sayPedless");
    Check(out.fired == wantFired, where + "fired");
    if (wantFired) {
        Check(Same(out.shotStart, wantStart) && Same(out.shotEnd, wantEnd), where + "shot");
    }
    Check(sightChecked == wantSight, where + "sight checked");
    if (wantSight) {
        Check(Same(from, wantFrom) && Same(to, wantTo), where + "sight line");
    }
    Check(used == wantRands, where + "rand calls");
    ++compared;
}

void Behaviour() {
    // A police helicopter over a wanted (level 6) player on foot: the light reaches full
    // intensity close by and the gunner fires once the 2 s wait is over.
    sa::HeliSearchLightState s;
    sa::HeliSearchLightInputs in;
    in.heliType = 0x28;
    in.matrix.position = {0.f, 0.f, 40.f};
    in.playerEntityPosition = {5.f, 5.f, 0.f};
    in.wantedLevel = 6;
    in.random = [] { return 0x80; };
    in.randomUnit = [] { return 0.5f; };
    in.lineOfSightClear = [](const sa::Vector3&, const sa::Vector3&) { return true; };
    int shots = 0;
    for (std::uint32_t t = 100000; t < 112000; t += 33) {
        in.previousTimeInMilliseconds = in.timeInMilliseconds;
        in.timeInMilliseconds = t;
        shots += sa::ProcessHeliSearchLight(s, in).fired ? 1 : 0;
    }
    Check(s.enabled && s.intensity == 1.f, "police light on at full intensity");
    Check(shots > 0, "the gunner fires at wanted level 6");
    // Under a roof the light goes out.
    in.physicalFlags = 0x20000000u;
    sa::ProcessHeliSearchLight(s, in);
    Check(s.intensity == 0.f, "no light under a roof");
    // Night only: the light source is under the nose.
    in.physicalFlags = 0;
    sa::ProcessHeliSearchLight(s, in);
    Check(sa::HeliSearchLightPreRender(s, in.matrix, true).shining, "shines at night");
    Check(!sa::HeliSearchLightPreRender(s, in.matrix, false).shining, "not by day");
}

}

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        std::ifstream file(argv[1]);
        if (!file) {
            std::cerr << "cannot open fixture " << argv[1] << '\n';
            return 1;
        }
        std::string text;
        int line = 0;
        try {
            while (std::getline(file, text)) {
                ++line;
                if (text.rfind("step ", 0) == 0) {
                    std::istringstream stream(text.substr(5));
                    Replay(stream, line);
                }
            }
        } catch (const std::exception& e) {
            std::cerr << "fixture line " << line << ": " << e.what() << '\n';
            return 1;
        }
        if (compared == 0) {
            std::cerr << "fixture has no steps\n";
            return 1;
        }
    }
    std::cout << "heli searchlight: " << compared << " steps compared, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
