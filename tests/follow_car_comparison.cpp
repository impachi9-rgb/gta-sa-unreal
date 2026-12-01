// The vehicle follow camera, CCam::Process_FollowCar_SA (0x5245B0): built-in checks of the
// camera type selection, then, with a fixture from tools/prepare_follow_car_oracle.py, a
// bit-for-bit comparison of the camera state after each frame with the executable's code run
// in Unicorn. docs/notes/aircraft.ru.md.
#include "CameraZoom.h"
#include "FollowCamera.h"

#include <bit>
#include <cstdlib>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

int failures = 0;
int compared = 0;

void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        if (failures < 40 || std::getenv("SA_FOLLOW_CAR_ALL")) {
            std::cerr << "FAILED: " << what << '\n';
        }
    }
}

std::uint32_t B(float value) { return std::bit_cast<std::uint32_t>(value); }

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
            throw std::runtime_error("fixture: expected | got " + bar);
        }
    }

private:
    std::istringstream& in_;
};

// The camera state in the order of the generator's STATE list.
struct StateValues {
    std::int64_t ints[40]{};
    std::uint32_t floats[40][3]{};
};

template <class Visitor>
void VisitState(sa::FollowCameraState& s, Visitor&& v) {
    v("resetStatics", s.resetStatics);
    v("rotating", s.rotating);
    v("collisionChecksOn", s.collisionChecksOn);
    v("alpha", s.alpha);
    v("alphaSpeed", s.alphaSpeed);
    v("fov", s.fov);
    v("beta", s.beta);
    v("betaSpeed", s.betaSpeed);
    v("distance", s.distance);
    v("caMaxDistance", s.caMaxDistance);
    v("fudge", s.targetCoorsForFudgeInter);
    v("front", s.front);
    v("source", s.source);
    v("up", s.up);
    v("history0", s.targetHistory[0]);
    v("history1", s.targetHistory[1]);
    v("history2", s.targetHistory2);
    v("historyTime0", s.targetHistoryTime0);
    v("historyPoints", s.historyPoints);
    v("carZoom", s.carZoom);
    v("carZoomSmoothed", s.carZoomSmoothed);
    v("camDirectlyBehind", s.camDirectlyBehind);
    v("camDirectlyInFront", s.camDirectlyInFront);
    v("resetOldMatrix", s.resetOldMatrix);
    v("carHeliOffset", s.carHeliOffset);
    v("carMouseHold", s.carMouseHold);
    v("carAutoAlphaDone", s.carAutoAlphaDone);
    v("carLastAlpha", s.carLastAlpha);
    v("carLastBeta", s.carLastBeta);
    v("cameraDirection", s.cameraDirection);
    v("colVarsIndex", s.colVarsIndex);
    v("curDistForCam", s.curDistForCam);
    v("colLastSourceSet", s.colLastSourceSet);
    v("colLastSource", s.colLastSource);
    v("lastCollisionRadius", s.lastCollisionRadius);
    v("colVehicleModel", s.colVehicleModel);
    v("colVehicleLowestZ", s.colVehicleLowestZ);
    v("carLookAt", s.carLookAt);
}

struct ReadInto {
    Reader& r;
    void operator()(const char*, float& f) { f = r.F(); }
    void operator()(const char*, sa::Vector3& v) { v = r.V(); }
    void operator()(const char*, bool& b) { b = r.I() != 0; }
    void operator()(const char*, std::uint8_t& u) { u = static_cast<std::uint8_t>(r.I()); }
    void operator()(const char*, std::int32_t& i) { i = static_cast<std::int32_t>(r.I()); }
    void operator()(const char*, std::uint32_t& i) { i = static_cast<std::uint32_t>(r.I()); }
};

struct CompareWith {
    Reader& r;
    const std::string& where;
    void operator()(const char* name, float& f) {
        const float want = r.F();
        Check(B(f) == B(want), where + " " + name + " " + std::to_string(f) + " want " + std::to_string(want));
    }
    void operator()(const char* name, sa::Vector3& v) {
        const sa::Vector3 want = r.V();
        Check(B(v.x) == B(want.x) && B(v.y) == B(want.y) && B(v.z) == B(want.z),
              where + " " + name + " (" + std::to_string(v.x) + "," + std::to_string(v.y) + "," +
                  std::to_string(v.z) + ") want (" + std::to_string(want.x) + "," + std::to_string(want.y) + "," +
                  std::to_string(want.z) + ")");
    }
    template <class T>
    void operator()(const char* name, T& i) {
        const std::int64_t want = r.I();
        Check(static_cast<std::int64_t>(i) == want,
              where + " " + name + " " + std::to_string(static_cast<std::int64_t>(i)) + " want " + std::to_string(want));
    }
};

void ReplayFrame(std::istringstream& in, int line) {
    Reader r(in);
    sa::FollowCarVehicle v;
    v.matrix.right = r.V();
    v.matrix.forward = r.V();
    v.matrix.up = r.V();
    v.matrix.position = r.V();
    v.moveSpeed = r.V();
    v.turnSpeed = r.V();
    v.boxMin = r.V();
    v.boxMax = r.V();
    v.lowestSphereZ = r.F();
    v.modelId = static_cast<std::int16_t>(r.I());
    v.status = static_cast<std::uint8_t>(r.I());
    v.numContactWheels = static_cast<std::uint8_t>(r.I());
    v.handlingFlags = static_cast<std::uint32_t>(r.I());
    v.heightAboveRoad = r.F();
    v.appearance = static_cast<std::int32_t>(r.I());
    v.vehicleType = static_cast<std::int32_t>(r.I());
    v.vehicleSubType = static_cast<std::int32_t>(r.I());
    v.vtolNozzle = static_cast<std::uint16_t>(r.I());
    v.hasPassenger = r.I() != 0;
    v.driverLeaving = r.I() != 0;
    r.Bar();
    sa::FollowCarInputs in2;
    in2.timeStep = r.F();
    in2.timeInMilliseconds = static_cast<std::uint32_t>(r.I());
    in2.useMouse3rdPerson = r.I() != 0;
    in2.mouseX = r.F();
    in2.mouseY = r.F();
    in2.mouseAccelHorizontal = r.F();
    in2.enableMouseSteering = r.I() != 0;
    in2.enableMouseFlying = r.I() != 0;
    in2.lookingAtVector = r.I() != 0;
    in2.cameraMode = static_cast<std::int32_t>(r.I());
    const bool scriptCall = r.I() != 0;
    const sa::Vector3 target = r.V();
    sa::PadInput pad;
    pad.newState.rightStickX = static_cast<std::int16_t>(r.I());
    pad.newState.rightStickY = static_cast<std::int16_t>(r.I());
    pad.newState.leftStickY = static_cast<std::int16_t>(r.I());
    pad.newState.vehicleMouseLook = static_cast<std::int16_t>(r.I());
    pad.disablePlayerControls = static_cast<std::int16_t>(r.I());
    pad.mode = static_cast<std::int16_t>(r.I());
    r.Bar();
    sa::FollowCamera camera;
    VisitState(camera.State(), ReadInto{r});
    r.Bar();
    sa::FollowCameraOutputs out;
    camera.ProcessFollowCar(pad, v, target, in2, nullptr, scriptCall, out);
    const std::string where = "line " + std::to_string(line) + " type " + std::to_string(sa::FollowCarCameraType(v));
    VisitState(camera.State(), CompareWith{r, where});
    ++compared;
}

void BuiltIn() {
    sa::FollowCarVehicle v;
    Check(sa::FollowCarCameraType(v) == 0, "car is type 0");
    v.vehicleSubType = 3;
    Check(sa::FollowCarCameraType(v) == 2, "heli is type 2");
    v.vehicleSubType = 4;
    Check(sa::FollowCarCameraType(v) == 3, "plane is type 3");
    v.modelId = 0x208;
    v.vtolNozzle = 2999;
    Check(sa::FollowCarCameraType(v) == 3, "hydra flying is a plane");
    v.vtolNozzle = 3000;
    Check(sa::FollowCarCameraType(v) == 2, "hydra hovering is a heli");
    v.modelId = 0x21B;
    Check(sa::FollowCarCameraType(v) == 0, "vortex is a car");
    v.modelId = 0x1D1;
    Check(sa::FollowCarCameraType(v) == 6, "rcraider is type 6");
    v.modelId = 0x1B9;
    Check(sa::FollowCarCameraType(v) == 5, "rcbandit is type 5");
    v.modelId = 400;
    v.vehicleSubType = 2;
    Check(sa::FollowCarCameraType(v) == 1, "quad is type 1");
    v.vehicleSubType = 10;
    v.vehicleType = 9;
    Check(sa::FollowCarCameraType(v) == 1, "bmx is type 1");
    v.vehicleType = 5;
    v.vehicleSubType = 5;
    Check(sa::FollowCarCameraType(v) == 4, "boat is type 4");

    // A helicopter's camera rises along its up axis, does not widen the view and uses the
    // helicopter collision rows (15 + zoom).
    sa::FollowCamera camera;
    sa::FollowCarVehicle heli;
    heli.vehicleSubType = 3;
    heli.appearance = sa::vehicle_appearance::Heli;
    heli.boxMin = {-2.f, -6.f, -1.f};
    heli.boxMax = {2.f, 6.f, 2.f};
    heli.moveSpeed = {0.f, 1.f, 0.f};
    sa::FollowCarInputs in;
    sa::PadInput pad;
    sa::FollowCameraOutputs out;
    camera.State().resetStatics = false;
    camera.State().carZoom = 2;
    camera.ProcessFollowCar(pad, heli, {}, in, nullptr, false, out);
    Check(camera.State().fov == 70.f, "heli keeps the FOV");
    Check(camera.State().colVarsIndex == 17, "heli collision row 15 + zoom 2");
    Check(B(camera.State().carLookAt.z) == B(0.6f * 1.f * 2.f), "heli target 0.6 box tops up");
}

}

int main(int argc, char** argv) {
    BuiltIn();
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
                if (text.rfind("frame ", 0) != 0) {
                    continue;
                }
                std::istringstream stream(text.substr(6));
                ReplayFrame(stream, line);
            }
        } catch (const std::exception& e) {
            std::cerr << "fixture line " << line << ": " << e.what() << '\n';
            return 1;
        }
        if (compared == 0) {
            std::cerr << "fixture has no frames\n";
            return 1;
        }
    }
    std::cout << "follow car: " << compared << " frames compared, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
