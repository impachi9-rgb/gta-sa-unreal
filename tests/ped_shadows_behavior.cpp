// Ped shadows: headless behaviour checks, and with a fixture from
// tools/prepare_ped_shadows_oracle.py a bit-for-bit comparison with the executable.
#include "PedShadows.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace sa;
using namespace sa::shadows;

namespace {

int failures{};
std::size_t line{};

void Check(bool ok, const std::string& what) {
    if (!ok && failures++ < 40) {
        std::cerr << "line " << line << ": " << what << '\n';
    }
}

std::uint32_t Bits(float f) { return std::bit_cast<std::uint32_t>(f); }

bool Same(float port, std::uint32_t exe) {
    const float e = std::bit_cast<float>(exe);
    return Bits(port) == exe || (std::isnan(port) && std::isnan(e));
}

struct Reader {
    std::istringstream in;
    explicit Reader(const std::string& text) : in(text) {}
    std::uint32_t U() { std::uint32_t v{}; in >> v; return v; }
    std::int32_t I() { std::int32_t v{}; in >> v; return v; }
    float F() { return std::bit_cast<float>(U()); }
    Vector3 V() { Vector3 v; v.x = F(); v.y = F(); v.z = F(); return v; }
};

// The CShadows::asShadowsStored entry the oracle reads back.
struct Stored {
    std::uint32_t count{}, x{}, y{}, z{}, fx{}, fy{}, sx{}, sy{};
    std::int32_t intensity{};
    std::uint32_t type{}, r{}, g{}, b{}, zDistance{}, scale{}, texture{}, realTime{}, flags{};
    void Read(Reader& r_) {
        count = r_.U(); x = r_.U(); y = r_.U(); z = r_.U();
        fx = r_.U(); fy = r_.U(); sx = r_.U(); sy = r_.U();
        intensity = r_.I(); type = r_.U(); r = r_.U(); g = r_.U(); b = r_.U();
        zDistance = r_.U(); scale = r_.U(); texture = r_.U(); realTime = r_.U(); flags = r_.U();
    }
};

void Compare(const std::optional<StoredShadow>& port, const Stored& exe, const char* what) {
    Check(port.has_value() == (exe.count == 1), std::string(what) + ": stored or not");
    if (!port || exe.count != 1) {
        return;
    }
    const StoredShadow& s = *port;
    Check(Same(s.position.x, exe.x) && Same(s.position.y, exe.y) && Same(s.position.z, exe.z),
          std::string(what) + ": position");
    Check(Same(s.frontX, exe.fx) && Same(s.frontY, exe.fy), std::string(what) + ": front");
    Check(Same(s.sideX, exe.sx) && Same(s.sideY, exe.sy), std::string(what) + ": side");
    Check(s.intensity == exe.intensity, std::string(what) + ": intensity " + std::to_string(s.intensity) + " vs " +
          std::to_string(exe.intensity));
    Check(s.type == exe.type && s.red == exe.r && s.green == exe.g && s.blue == exe.b, std::string(what) + ": type, colour");
    Check(Same(s.zDistance, exe.zDistance) && Same(s.scale, exe.scale), std::string(what) + ": distance, scale");
    Check(s.realTime == (exe.realTime != 0), std::string(what) + ": real-time data");
    Check(static_cast<std::uint32_t>(s.drawOnWater) | (static_cast<std::uint32_t>(s.drawOnBuildings) << 2) == exe.flags,
          std::string(what) + ": water and buildings flags");
}

int Fixture(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "no fixture " << path << '\n';
        return 1;
    }
    std::string text;
    std::size_t values = 0, blobs = 0, realTimes = 0, frames = 0;
    RealTimeShadowManager manager;
    std::int32_t owners = 0;
    std::vector<bool> isPed;
    while (std::getline(file, text)) {
        ++line;
        Reader r(text.substr(2));
        switch (text[0]) {
        case 'V': {
            const Vector3 sun = r.V();
            const PedShadowValues v = CalcPedShadowValues(sun);
            const float out[6] = {v.frontX, v.frontY, v.sideX, v.sideY, v.displacementX, v.displacementY};
            for (float f : out) {
                Check(Same(f, r.U()), "CalcPedShadowValues");
            }
            ++values;
            break;
        }
        case 'B': {
            PedObjectShadowInputs in;
            in.camera = r.V();
            in.rootBone = r.V();
            in.values.displacementX = r.F();
            in.values.displacementY = r.F();
            in.values.frontX = r.F();
            in.values.frontY = r.F();
            in.values.sideX = r.F();
            in.values.sideY = r.F();
            in.shadowStrength = static_cast<std::int16_t>(r.I());
            in.isPlayer = r.I() != 0;
            in.sphereVisible = r.I() != 0;
            Stored exe;
            exe.Read(r);
            Compare(StoreShadowForPedObject(in), exe, "StoreShadowForPedObject");
            ++blobs;
            break;
        }
        case 'R': {
            RealTimeShadowInputs in;
            in.camera = r.V();
            const Vector3 position = r.V();
            const bool isPed = r.I() != 0;
            const Vector3 bone = r.V();
            in.position = isPed ? bone : position;
            in.vectorToSun = r.V();
            in.shadowStrength = static_cast<std::int16_t>(r.I());
            in.fade = static_cast<std::int8_t>(r.I());
            in.isPlayer = r.I() != 0;
            in.sphereVisible = r.I() != 0;
            std::uint32_t frame[9];
            for (auto& f : frame) {
                f = r.U();
            }
            Stored exe;
            exe.Read(r);
            ShadowLightFrame light;
            const auto port = StoreRealTimeShadow(in, &light);
            Compare(port, exe, "StoreRealTimeShadow");
            if (exe.count == 1) {
                // SetLightProperties ran: the light frame's right, up and at rows.
                const float rows[9] = {light.right.x, light.right.y, light.right.z, light.up.x, light.up.y,
                                       light.up.z, light.at.x, light.at.y, light.at.z};
                for (int i = 0; i < 9; ++i) {
                    Check(Same(rows[i], frame[i]), "light frame row " + std::to_string(i / 3) + " component " +
                          std::to_string(i % 3));
                }
            }
            ++realTimes;
            break;
        }
        case 'S':
            manager = RealTimeShadowManager{};
            owners = r.I();
            isPed.assign(static_cast<std::size_t>(owners), false);
            for (std::int32_t i = 0; i < owners; ++i) {
                isPed[static_cast<std::size_t>(i)] = r.I() != 0;
            }
            break;
        case 'F': {
            const std::int32_t fx = r.I();
            const bool driving = r.I() != 0;
            const bool hasVehicle = r.I() != 0;
            const float speed = r.F();
            const bool fast = driving && hasVehicle && RealTimeShadowManager::DrivingFast({speed, 0.0f, 0.0f});
            const std::int32_t calls = r.I();
            for (std::int32_t i = 0; i < calls; ++i) {
                const std::int32_t who = r.I();
                // The oracle's owner 0 has PED_TYPE_PLAYER1; it is the player when it is a ped.
                manager.DoShadowThisFrame(who, isPed[static_cast<std::size_t>(who)], who == 0, fx, fast);
            }
            const std::int32_t returned = r.I();
            if (returned >= 0) {
                manager.ReturnRealTimeShadow(returned);
            }
            std::vector<std::int32_t> stores;
            manager.Update([&](int slot, const RealTimeShadowManager::Slot& s) {
                stores.push_back(slot);
                stores.push_back(s.owner);
                stores.push_back(s.intensity);
            });
            const std::int32_t storeCount = r.I();
            std::vector<std::int32_t> exeStores(static_cast<std::size_t>(storeCount) * 3);
            for (auto& v : exeStores) {
                v = r.I();
            }
            Check(stores == exeStores, "manager stores");
            for (int slot = 0; slot < RealTimeShadowManager::kShadows; ++slot) {
                const std::int32_t owner = r.I();
                const std::int32_t intensity = r.I();
                Check(manager.At(slot).owner == owner, "slot " + std::to_string(slot) + " owner");
                if (owner >= 0) {
                    Check(manager.At(slot).intensity == intensity, "slot " + std::to_string(slot) + " fade");
                }
            }
            for (std::int32_t i = 0; i < owners; ++i) {
                Check(manager.SlotOf(i) == r.I(), "owner " + std::to_string(i) + " m_pShadowData");
            }
            ++frames;
            break;
        }
        default:
            break;
        }
    }
    std::cout << "ped shadows comparison: " << values << " values, " << blobs << " blobs, " << realTimes
              << " real-time, " << frames << " manager frames, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}

void Behaviour() {
    // The time cycle's noon-ish sun: the shadow lies away from it, the side is perpendicular.
    const PedShadowValues v = CalcPedShadowValues({0.6f, -0.7f, 0.4f});
    Check(v.displacementX < 0.0f && v.displacementY > 0.0f, "the blob moves away from the sun");
    Check(std::fabs(v.frontX * v.sideX + v.frontY * v.sideY) < 1e-6f, "front and side are perpendicular");

    PedObjectShadowInputs blob;
    blob.rootBone = {5.0f, 0.0f, 1.0f};
    blob.shadowStrength = 100;
    blob.sphereVisible = true;
    Check(StoreShadowForPedObject(blob)->intensity == 100, "nearer than 7.5 m the strength is full");
    blob.rootBone.x = 11.25f;
    Check(StoreShadowForPedObject(blob)->intensity == 50, "half way from 7.5 m to 15 m it is half");
    blob.rootBone.x = 15.0f;
    Check(!StoreShadowForPedObject(blob), "at 15 m there is none");
    blob.rootBone.x = 1.0f;
    blob.sphereVisible = false;
    Check(!StoreShadowForPedObject(blob), "an unseen ped has none");
    blob.isPlayer = true;
    Check(StoreShadowForPedObject(blob).has_value() && StoreShadowForPedObject(blob)->drawOnBuildings,
          "the player's is stored unseen and drawn on buildings");

    PedPreRenderInputs ped;
    ped.visible = true;
    ped.shadowStrength = 80;
    ped.alive = true;
    ped.positionZ = 1.0f;
    ped.spine1Z = 1.1f;
    ped.fxQuality = 2;
    auto request = PedPreRenderShadowRequest(ped);
    Check(!request.realTimeRequested && request.blob, "high quality: other peds get the blob");
    ped.isPlayer1 = true;
    request = PedPreRenderShadowRequest(ped);
    Check(request.realTimeRequested && request.blobUnlessRealTime && !request.blob,
          "high quality: the player asks for a real-time shadow");
    ped.isPlayer1 = false;
    ped.fxQuality = 3;
    request = PedPreRenderShadowRequest(ped);
    Check(request.realTimeRequested, "very high quality: every ped asks for one");
    ped.rootBone = {16.0f, 0.0f, 0.0f};
    request = PedPreRenderShadowRequest(ped);
    Check(!request.realTimeRequested && !request.blob && !request.blobUnlessRealTime,
          "very high quality beyond 15 m: no shadow at all");
    ped.rootBone = {};
    ped.inVehicle = true;
    ped.vehicle = true;
    ped.vehicleSubType = 0;
    request = PedPreRenderShadowRequest(ped);
    Check(!request.realTimeRequested, "in a car: none");
    ped.vehicleSubType = 9;
    request = PedPreRenderShadowRequest(ped);
    Check(request.realTimeRequested && !request.blobUnlessRealTime, "on a bike: real-time only, no blob");
    ped.inVehicle = false;
    ped.alive = false;
    request = PedPreRenderShadowRequest(ped);
    Check(!request.realTimeRequested, "a dead ped that is not ducking: none (the executable, not gta-reversed)");
    ped.alive = true;
    ped.spine1Z = 0.5f;
    request = PedPreRenderShadowRequest(ped);
    Check(!request.realTimeRequested, "lying down: none");
    ped.ducking = true;
    request = PedPreRenderShadowRequest(ped);
    Check(request.realTimeRequested, "ducking low: real-time");
    ped.shadowStrength = 0;
    request = PedPreRenderShadowRequest(ped);
    Check(!request.realTimeRequested && !request.blob, "no time-cycle shadow strength: nothing");

    // The vehicle part alone (bug 343: the host turns the Unreal sun's ped shadow off with it).
    // It ignores the quality, distance, strength and visibility gates of the full request.
    PedPreRenderInputs seat;
    Check(PedVehicleAllowsShadow(seat), "on foot: a shadow, whatever the other gates");
    seat.inVehicle = true;
    Check(!PedVehicleAllowsShadow(seat), "in a vehicle with no m_pVehicle: none");
    seat.vehicle = true;
    for (const std::int32_t subType : {0, 1, 3, 4, 5, 6, 11}) {
        seat.vehicleSubType = subType;
        Check(!PedVehicleAllowsShadow(seat), "in a car, boat, train, heli, plane or trailer: none");
    }
    for (const std::int32_t subType : {2, 9, 10}) {
        seat.vehicleSubType = subType;
        Check(PedVehicleAllowsShadow(seat), "on a quad, a bike or a BMX: a shadow");
    }
    seat = {};
    seat.enteringCarAsDriver = true;
    Check(!PedVehicleAllowsShadow(seat), "on the way to a driver's seat with no target: none");
    seat.enterTargetCar = true;
    seat.enterTargetSubType = 0;
    Check(!PedVehicleAllowsShadow(seat), "on the way to a car's driver's seat: none");
    seat.enterTargetSubType = 9;
    Check(PedVehicleAllowsShadow(seat), "on the way to a bike: a shadow");
    seat.inVehicle = true;
    seat.vehicle = true;
    seat.vehicleSubType = 0;
    Check(PedVehicleAllowsShadow(seat), "the enter-as-driver test comes last, as in the full request");
    ped = {};
    ped.visible = true;
    ped.shadowStrength = 80;
    ped.alive = true;
    ped.positionZ = 1.0f;
    ped.spine1Z = 1.1f;
    ped.fxQuality = 3;
    ped.inVehicle = ped.vehicle = true;
    Check(PedPreRenderShadowRequest(ped).realTimeRequested == PedVehicleAllowsShadow(ped),
          "the full request agrees with its vehicle part in a car");
    ped.vehicleSubType = 10;
    Check(PedPreRenderShadowRequest(ped).realTimeRequested == PedVehicleAllowsShadow(ped),
          "and on a BMX");

    RealTimeShadowManager manager;
    manager.DoShadowThisFrame(7, true, true, 2, false);
    Check(manager.SlotOf(7) == 0, "the player takes slot 0");
    manager.DoShadowThisFrame(8, true, false, 3, false);
    Check(manager.SlotOf(8) == 15, "another ped takes the last free slot");
    manager.DoShadowThisFrame(9, true, false, 3, true);
    Check(manager.SlotOf(9) == -1, "none for other peds while the player drives fast");
    int stored = 0;
    manager.Update([&](int, const RealTimeShadowManager::Slot& s) { stored += s.intensity; });
    Check(stored == 6, "a new shadow fades in by 3 a frame");
    for (int i = 0; i < 40; ++i) {
        manager.DoShadowThisFrame(7, true, true, 2, false);
        manager.Update([](int, const RealTimeShadowManager::Slot&) {});
    }
    Check(manager.At(0).intensity == 100 && manager.SlotOf(8) == -1, "full at 100; an unrequested one fades out and frees");
    Check(RealTimeShadowManager::DrivingFast({0.31f, 0.0f, 0.0f}) && !RealTimeShadowManager::DrivingFast({0.3f, 0.0f, 0.0f}),
          "the speed limit is strict");

    const ShadowLightFrame light = RealTimeShadowLight({0.0f, -1.0f, 0.5f});
    Check(std::fabs(light.at.z) < 1e-6f && light.at.y > 0.99f, "the shadow camera looks level, away from the sun");
    Check(light.up.z < -0.99f, "with its up pointing down");
}

}

int main(int argc, char** argv) {
    Behaviour();
    const int behaviour = failures;
    if (behaviour) {
        std::cerr << "ped shadows behaviour: " << behaviour << " failures\n";
    } else {
        std::cout << "ped shadows behaviour: all checks passed\n";
    }
    if (argc > 1) {
        failures = 0;
        return Fixture(argv[1]) != 0 || behaviour != 0 ? 1 : 0;
    }
    return behaviour == 0 ? 0 : 1;
}
