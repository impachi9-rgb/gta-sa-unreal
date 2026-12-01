#include "WorldStreaming.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

// sa::BehindCameraWalk against CStreaming::DeleteRwObjectsBehindCamera (0x40D7C0) of gta_sa.exe
// 1.0 US run in Unicorn (tools/prepare_behind_camera_oracle.py): every sector list call with the
// scan code it sees, ClearScanCodes, RemoveReferencedTxds and RemoveLeastUsedModel, in order.
// Argument: fixture file.
namespace {

float F(const std::string& hex) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
}

std::string Expected(const sa::Vector3& camera, const sa::Vector3& forward, std::uint16_t scan) {
    std::ostringstream out;
    bool first = true;
    const auto emit = [&](const std::string& event) {
        out << (first ? "" : " ") << event;
        first = false;
    };
    for (const sa::BehindCameraStep& step : sa::BehindCameraWalk(camera, forward)) {
        switch (step.kind) {
        case sa::BehindCameraStep::NewScanCode:
            if (scan == 0xFFFF) { // CWorld::ms_nCurrentScanCode is a word: -1 clears every code
                emit("C");
                scan = 1;
            } else {
                ++scan;
            }
            break;
        case sa::BehindCameraStep::RemoveReferencedTxds:
            emit("T");
            break;
        case sa::BehindCameraStep::Sector: {
            const char kind = step.notOnScreen ? 'F' : 'B';
            const std::int32_t list = std::clamp(step.y, 0, 119) * 120 + std::clamp(step.x, 0, 119);
            const std::int32_t repeat = (step.y & 15) * 16 + (step.x & 15);
            const std::string at = "@" + std::to_string(scan);
            emit(std::string(1, kind) + "b" + std::to_string(list) + at);
            emit(std::string(1, kind) + "d" + std::to_string(list) + at);
            emit(std::string(1, kind) + "r" + std::to_string(repeat) + at);
            break;
        }
        }
    }
    emit("L"); // nothing was freed: RemoveLeastUsedModel once, which frees nothing either
    return out.str();
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: behind_camera_comparison <fixture>\n";
        return 1;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    int cases = 0, failed = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string tag, cx, cy, fx, fy, equals;
        std::uint32_t scan = 0;
        in >> tag >> cx >> cy >> fx >> fy >> scan >> equals;
        std::string expected;
        std::getline(in, expected);
        if (!expected.empty() && expected[0] == ' ') {
            expected.erase(0, 1);
        }
        if (tag != "walk" || equals != "=") {
            std::cerr << "bad fixture line\n";
            return 1;
        }
        const std::string actual = Expected({F(cx), F(cy), 10.0f}, {F(fx), F(fy), 0.0f}, static_cast<std::uint16_t>(scan));
        ++cases;
        if (actual != expected) {
            if (++failed <= 4) {
                std::cerr << "walk " << cx << ' ' << cy << ' ' << fx << ' ' << fy << ' ' << scan << '\n'
                          << "  exe:  " << expected.substr(0, 300) << "\n  port: " << actual.substr(0, 300) << '\n';
            }
        }
    }
    if (cases == 0) {
        std::cerr << "empty fixture\n";
        return 1;
    }
    std::cout << cases - failed << " of " << cases << " behind-camera walks match the executable\n";
    return failed == 0 ? 0 : 1;
}
