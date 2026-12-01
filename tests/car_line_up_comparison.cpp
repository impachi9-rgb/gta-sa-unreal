// The ped lined up at a car door against the executable (tools/prepare_car_line_up_oracle.py,
// docs/notes/car-line-up.ru.md): CTaskUtilityLineUpPedWithCar::ProcessPed, CUpsideDownCarCheck::
// IsCarUpsideDown and CTaskSimpleCarGetOut::ComputeAnimID, bit for bit.
#include "CarJack.h"
#include "CarLineUp.h"
#include "VehicleOccupantShot.h"

#include <bit>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace sa;

struct Words {
    std::vector<std::string> w;
    std::size_t at{};
    const std::string& Next() { return w.at(at++); }
    float F() { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(Next(), nullptr, 16))); }
    Vector3 V() {
        const float x = F(), y = F();
        return {x, y, F()};
    }
    std::int64_t I() { return std::stoll(Next()); }
};

std::string H(float v) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(v));
    return text;
}
std::string H(const Vector3& v) { return H(v.x) + " " + H(v.y) + " " + H(v.z); }

std::string RunLineUp(Words& in) {
    LineUpVehicle v;
    v.matrix.right = in.V();
    v.matrix.forward = in.V();
    v.matrix.up = in.V();
    v.matrix.position = in.V();
    v.vehicleType = static_cast<std::int32_t>(in.I());
    v.vehicleSubType = static_cast<std::int32_t>(in.I());
    v.modelIndex = static_cast<std::int32_t>(in.I());
    v.isVan = in.I() != 0;
    v.submergedInWater = in.I() != 0;
    v.frontSeat = in.V();
    v.backSeat = in.V();
    v.seatOffsetDistance = in.F();
    for (float& t : v.animGroup.generalTiming) t = in.F();
    v.animGroup.specialFlags = static_cast<std::uint32_t>(in.I());
    for (Vector3& o : v.doorOffsets) o = in.V();
    v.heightAboveRoad = in.F();
    const float ground = in.F();
    LineUpPedWithCar task;
    task.door = static_cast<std::int32_t>(in.I());
    task.mode = static_cast<std::int32_t>(in.I());
    LineUpAnim anim;
    anim.id = static_cast<std::int32_t>(in.I());
    anim.totalTime = in.F();
    anim.currentTime = in.F();
    anim.blendAmount = in.F();
    LineUpPed ped;
    ped.matrix.right = in.V();
    ped.matrix.forward = in.V();
    ped.matrix.up = in.V();
    ped.matrix.position = in.V();
    ped.moveSpeed = in.V();
    ped.currentRotation = in.F();
    ped.aimingRotation = in.F();
    task.offset = in.V();
    task.z = in.F();
    const auto now = static_cast<std::uint32_t>(in.I());
    task.endTimeMs = static_cast<std::uint32_t>(in.I());
    const float step = in.F();
    ProcessLineUpPedWithCar(task, ped, v, anim.id >= 0 ? &anim : nullptr, now, step,
                            [&](Vector3& p) { p.z = ground; });
    const Matrix& m = ped.matrix;
    return H(m.right) + " " + H(m.forward) + " " + H(m.up) + " " + H(m.position) + " " + H(ped.moveSpeed) + " " +
           H(ped.currentRotation) + " " + H(ped.aimingRotation) + " " + H(task.offset) + " " + H(task.z);
}

struct Upside {
    std::int32_t type{};
    StepOutVehicle stepOut;
    std::uint8_t wheels{};
};

Upside ReadUpside(Words& in) {
    Upside u;
    u.type = static_cast<std::int32_t>(in.I());
    u.stepOut.upZ = in.F();
    u.stepOut.moveSpeed = in.V();
    u.stepOut.turnSpeed = in.V();
    u.stepOut.boat = u.type == 5;
    u.wheels = static_cast<std::uint8_t>(in.I());
    return u;
}

bool UpsideDown(const Upside& u) {
    return IsCarUpsideDown(u.type, u.stepOut.upZ, u.wheels, CanPedStepOutCar(u.stepOut, false));
}

std::string RunGetOut(Words& in) {
    const Upside u = ReadUpside(in);
    const float rightZ = in.F();
    VehicleAnimationGroup group;
    group.firstGroup = static_cast<std::uint8_t>(in.I());
    group.secondGroup = static_cast<std::uint8_t>(in.I());
    group.animationFlags = static_cast<std::uint32_t>(in.I());
    const bool flag = in.I() != 0;
    const auto door = static_cast<std::int32_t>(in.I());
    const CarGetOutAnim out = ComputeCarGetOutAnim(flag, u.type, u.type == 0 && UpsideDown(u), rightZ, door);
    // GetGroup (0x6E3B00) returns the group id as a signed byte (MOVSX).
    const std::int32_t outGroup = out.groupZero ? 0 : static_cast<std::int8_t>(VehicleAnimGroupForAnim(group, out.anim));
    const std::int32_t outAnim = out.anim < 0 ? -7 : out.anim;
    return std::to_string(outGroup) + " " + std::to_string(outAnim) + " " + std::to_string(out.upsideDown ? 1 : 0);
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: car_line_up_comparison <fixture>\n");
        return 2;
    }
    std::ifstream file(argv[1]);
    if (!file) {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 2;
    }
    std::string line;
    int cases = 0, failures = 0;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const auto eq = line.find(" = ");
        Words in;
        std::istringstream words(line.substr(0, eq));
        for (std::string s; words >> s;) {
            in.w.push_back(s);
        }
        const std::string expected = line.substr(eq + 3);
        const std::string kind = in.Next();
        std::string got;
        if (kind == "lineup") {
            got = RunLineUp(in);
        } else if (kind == "upside") {
            got = UpsideDown(ReadUpside(in)) ? "1" : "0";
        } else if (kind == "getout") {
            got = RunGetOut(in);
        } else {
            std::fprintf(stderr, "unknown case: %s\n", line.c_str());
            return 2;
        }
        ++cases;
        if (got != expected) {
            if (++failures <= 12) {
                std::fprintf(stderr, "mismatch: %s\n  got      %s\n", line.c_str(), got.c_str());
            }
        }
    }
    std::printf("car line-up comparison: %d cases, %d mismatches\n", cases, failures);
    return failures == 0 && cases > 0 ? 0 : 1;
}
