// CRadar::DrawMap's m_radarRange and centre (0x586B00) against the executable's fixture from
// tools/prepare_radar_range_oracle.py. Without a fixture only the behaviour checks run.
#include "Radar.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace {
int failures = 0;
float F(std::uint32_t bits) { return std::bit_cast<float>(bits); }
std::uint32_t B(float value) { return std::bit_cast<std::uint32_t>(value); }

sa::ui::RadarInputs Vehicle(int subType, int model, float z, float speed) {
    sa::ui::RadarInputs in;
    in.inVehicle = true;
    in.vehicleSubType = subType;
    in.vehicleModel = model;
    in.vehicleZ = z;
    in.playerMoveSpeed[0] = speed;
    return in;
}

void Expect(float got, float want, const char* what) {
    if (B(got) != B(want)) {
        std::printf("FAIL %s: %.9g, expected %.9g\n", what, got, want);
        ++failures;
    }
}
} // namespace

int main(int argc, char** argv) {
    Expect(sa::ui::RadarRangeFor({}), 180.0f, "on foot");
    Expect(sa::ui::RadarRangeFor(Vehicle(3, 487, 500.0f, 0.0f)), 180.0f, "a hovering helicopter zooms by speed");
    Expect(sa::ui::RadarRangeFor(Vehicle(4, 593, 0.0f, 1.0f)), 340.0f, "a plane on the ground");
    Expect(sa::ui::RadarRangeFor(Vehicle(4, 593, 1000.0f, 0.0f)), 350.0f, "a plane high up");
    Expect(sa::ui::RadarRangeFor(Vehicle(4, 539, 1000.0f, 0.0f)), 180.0f, "the Vortex zooms by speed");
    Expect(sa::ui::RadarRangeFor(Vehicle(0, 411, 0.0f, 2.0f)), 350.0f, "a fast car");
    int cases = 0;
    if (argc > 1) {
        std::ifstream file(argv[1]);
        if (!file) {
            std::printf("FAIL: cannot open %s\n", argv[1]);
            return 1;
        }
        std::string line;
        while (std::getline(file, line)) {
            std::istringstream s(line);
            std::uint32_t inVehicle, remote, z, sx, sy, sz, zoom, cx, cy, range, ox, oy;
            std::int32_t subType, model;
            s >> inVehicle >> remote >> subType >> model >> z >> sx >> sy >> sz >> zoom >> cx >> cy >> range >> ox >> oy;
            sa::ui::RadarInputs in;
            in.inVehicle = inVehicle != 0;
            in.remoteMode = remote != 0;
            in.vehicleSubType = subType;
            in.vehicleModel = model;
            in.vehicleZ = F(z);
            in.playerMoveSpeed[0] = F(sx);
            in.playerMoveSpeed[1] = F(sy);
            in.playerMoveSpeed[2] = F(sz);
            in.radarZoomValue = static_cast<std::uint8_t>(zoom);
            in.playerCentre = {F(cx), F(cy)};
            sa::ui::Radar radar;
            sa::ui::DrawList list;
            radar.DrawMap(list, sa::ui::Screen{}, in, 1);
            const bool ok = B(radar.Range()) == range && B(radar.Origin().x) == ox && B(radar.Origin().y) == oy;
            if (!ok && failures < 10) {
                std::printf("FAIL case %d: range %08x/%08x, centre %08x %08x / %08x %08x\n", cases, B(radar.Range()), range,
                            B(radar.Origin().x), B(radar.Origin().y), ox, oy);
            }
            failures += ok ? 0 : 1;
            ++cases;
        }
    }
    std::printf("radar_range_comparison: %d executable cases, %d failures\n", cases, failures);
    return failures == 0 ? 0 : 1;
}
