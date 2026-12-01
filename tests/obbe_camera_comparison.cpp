// The vehicle cinematic camera (ObbeCamera.h) against tools/prepare_obbe_camera_oracle.py, bit for
// bit, and behaviour checks that run without the executable. docs/notes/obbe-camera.ru.md.
#include "ObbeCamera.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace sa;

namespace {

int failures = 0;

void Check(bool condition, const char* what) {
    if (!condition) {
        ++failures;
        std::printf("FAIL: %s\n", what);
    }
}

std::uint32_t Fnv(std::uint8_t kind, std::initializer_list<std::uint32_t> words) {
    std::uint32_t h = 0x811C9DC5u;
    auto mix = [&](std::uint8_t b) { h = (h ^ b) * 0x01000193u; };
    mix(kind);
    for (std::uint32_t w : words) {
        for (int i = 0; i < 4; ++i) {
            mix(static_cast<std::uint8_t>(w >> (8 * i)));
        }
    }
    return h;
}

std::uint32_t B(float f) { return std::bit_cast<std::uint32_t>(f); }

// The oracle's hashed world.
class HashWorld final : public ObbeCameraWorld {
public:
    int los = 100, sphere = 0, plos = 0;
    bool onScreen = true;
    bool LineOfSightClear(const Vector3& a, const Vector3& b) override {
        return Fnv(1, {B(a.x), B(a.y), B(a.z), B(b.x), B(b.y), B(b.z)}) % 100 < static_cast<std::uint32_t>(los);
    }
    float FindGroundZFor3DCoord(float x, float y, float z, bool& found) override {
        const std::uint32_t h = Fnv(2, {B(x), B(y), B(z)});
        found = h % 4 != 0;
        return found ? static_cast<float>(static_cast<double>(z) - ((h >> 8) % 2000) / 100.0) : 0.f;
    }
    float FindRoofZFor3DCoord(float x, float y, float z, bool& found) override {
        const std::uint32_t h = Fnv(3, {B(x), B(y), B(z)});
        found = h % 3 == 0;
        return found ? static_cast<float>(static_cast<double>(z) + ((h >> 8) % 2000) / 100.0) : 0.f;
    }
    bool GetWaterLevel(float x, float y, float z, float& level) override {
        const std::uint32_t h = Fnv(4, {B(x), B(y), B(z)});
        if (h % 8 != 0) {
            return false;
        }
        level = static_cast<float>(static_cast<double>(z) + (static_cast<int>((h >> 8) % 400) - 200) / 100.0);
        return true;
    }
    bool PlayerVehicleOnScreen() override { return onScreen; }
    bool SphereTouchesBuildingsOrVehicles(const Vector3& c, float r) override {
        return Fnv(5, {B(c.x), B(c.y), B(c.z), B(r)}) % 100 < static_cast<std::uint32_t>(sphere);
    }
    bool AnyLampPostInRange(const Vector3&, float) override { return false; } // the oracle's world is empty
    bool LineHitsBuildingsOrVehicles(const Vector3& a, const Vector3& b) override {
        return Fnv(6, {B(a.x), B(a.y), B(a.z), B(b.x), B(b.y), B(b.z)}) % 100 < static_cast<std::uint32_t>(plos);
    }
};

float F(const std::string& hex) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16))); }

std::string H(float f) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%08x", B(f));
    return buffer;
}

Vector3 ReadVec(std::istringstream& in) {
    std::string a, b, c;
    in >> a >> b >> c;
    return {F(a), F(b), F(c)};
}

std::vector<std::string> Outputs(const ObbeCameraState& s, std::uint32_t randState) {
    std::vector<std::string> o;
    auto i = [&](long long v) { o.push_back(std::to_string(v)); };
    auto v = [&](const Vector3& x) {
        o.push_back(H(x.x));
        o.push_back(H(x.y));
        o.push_back(H(x.z));
    };
    i(s.index);
    i(s.direction);
    i(s.stickCentred);
    i(s.helpMessagesLeft);
    i(s.timeStarted);
    i(s.processedAny);
    i(s.modeIndexForCar);
    i(s.helpMessage);
    i(s.view.camMode);
    i(s.view.targetVehicle);
    v(s.view.fixedSource);
    i(s.view.useNearClipScript);
    o.push_back(H(s.view.nearClipScript));
    i(s.view.nearClipSet);
    o.push_back(H(s.view.nearClip));
    i(randState);
    i(s.dw.currentMode);
    i(s.dw.lastFrameProcessed);
    i(s.dw.sceneStartMs);
    i(s.dw.sceneEndMs);
    i(s.dw.exitCam[20]);
    v(s.dw.heliFrozenPos);
    i(s.dw.heliSphereFramesLeft);
    v(s.dw.shaker.ang);
    v(s.dw.shaker.vel);
    const bool view = s.view.camMode == obbe_cam_mode::Fixed || s.view.camMode == obbe_cam_mode::DwHeliChase;
    i(view);
    v(s.view.source);
    v(s.view.front);
    v(s.view.up);
    o.push_back(H(s.view.fov));
    return o;
}

const char* kOutputNames[] = {"index", "direction", "stickCentred", "helpLeft", "timeStarted", "processedAny",
                              "modeIndex", "help", "camMode", "target", "fixed.x", "fixed.y", "fixed.z",
                              "useNearClipScript", "nearClipScript", "nearClipSet", "nearClip", "rand",
                              "dwMode", "dwLastFrame", "sceneStart", "sceneEnd", "exit20", "frozen.x",
                              "frozen.y", "frozen.z", "sphereLeft", "ang.x", "ang.y", "ang.z", "vel.x", "vel.y",
                              "vel.z", "view", "source.x", "source.y", "source.z", "front.x", "front.y",
                              "front.z", "up.x", "up.y", "up.z", "fov"};

int CompareFixture(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::printf("cannot open %s\n", path);
        return 1;
    }
    std::string line;
    ObbeCameraState s;
    CrtRandom random;
    HashWorld world;
    std::vector<ObbeVehicle> cops;
    long frames = 0, mismatched = 0;
    int caseIndex = -1, frameIndex = 0;
    bool caseBroken = false;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::istringstream in(line);
        std::string tag;
        in >> tag;
        if (tag == "C") {
            std::uint32_t seed = 0;
            int count = 0;
            in >> world.los >> world.sphere >> world.plos >> seed >> count;
            s = ObbeCameraState{};
            random.Seed(seed);
            ++caseIndex;
            frameIndex = 0;
            caseBroken = false;
            continue;
        }
        ObbeCameraInputs input;
        int active = 0, inVehicle = 0, boat = 0, skimmer = 0, onScreen = 0, stick = 0, copCount = 0;
        std::string step;
        in >> active >> input.timeMs >> input.frameCounter >> step >> stick >> inVehicle >> boat >> skimmer >>
            onScreen >> input.wantedLevel;
        input.timeStepNonClipped = F(step);
        input.rightStickX = static_cast<std::int16_t>(stick);
        input.inVehicle = inVehicle != 0;
        input.vehicleIsBoat = boat != 0;
        input.targetIsSkimmer = skimmer != 0;
        world.onScreen = onScreen != 0;
        input.playerCoors = ReadVec(in);
        input.playerSpeed = ReadVec(in);
        input.cameraSource = ReadVec(in);
        input.targetRight = ReadVec(in);
        input.targetForward = ReadVec(in);
        input.targetUp = ReadVec(in);
        input.targetPosition = input.playerCoors;
        input.targetMoveSpeed = input.playerSpeed;
        input.vehicleForward = input.targetForward;
        input.targetIsVehicle = true;
        in >> copCount;
        cops.clear();
        for (int c = 0; c < copCount; ++c) {
            ObbeVehicle v;
            int automobile = 0, law = 0, ai = 0;
            in >> v.id >> automobile >> law >> ai;
            v.automobile = automobile != 0;
            v.lawEnforcer = law != 0;
            v.aiDriven = ai != 0;
            v.position = ReadVec(in);
            v.right = ReadVec(in);
            v.forward = ReadVec(in);
            v.up = ReadVec(in);
            cops.push_back(v);
        }
        input.vehicles = &cops;
        std::string bar;
        in >> bar;
        if (active) {
            ProcessObbeCinemaCameraCar(s, input, world, random);
            ProcessObbeActiveCam(s, input, world, random);
        } else {
            DontProcessObbeCinemaCamera(s);
        }
        const std::vector<std::string> mine = Outputs(s, random.State());
        std::vector<std::string> theirs;
        std::string token;
        while (in >> token) {
            theirs.push_back(token);
        }
        ++frames;
        if (theirs.size() != mine.size()) {
            std::printf("case %d frame %d: %zu outputs, expected %zu\n", caseIndex, frameIndex, theirs.size(), mine.size());
            return 1;
        }
        // An inactive frame runs no camera: the harness only wrote the source.
        const bool view = theirs[33] == "1" && active != 0;
        bool bad = false;
        for (std::size_t k = 0; k < mine.size(); ++k) {
            if (k >= 33 && !view) {
                continue;
            }
            if (mine[k] != theirs[k]) {
                if (!caseBroken) {
                    std::printf("case %d frame %d: %s %s, exe %s\n", caseIndex, frameIndex, kOutputNames[k],
                                mine[k].c_str(), theirs[k].c_str());
                }
                bad = true;
            }
        }
        if (bad) {
            ++mismatched;
            caseBroken = true;
        }
        ++frameIndex;
    }
    std::printf("obbe camera oracle: %ld frames, %ld differ\n", frames, mismatched);
    return mismatched == 0 ? 0 : 1;
}

// Behaviour checks without the executable.
void Behaviour() {
    HashWorld world;
    world.los = 100;
    CrtRandom random(7);
    ObbeCameraState s;
    ObbeCameraInputs in;
    in.timeMs = 100000;
    in.frameCounter = 500;
    in.inVehicle = true;
    in.targetIsVehicle = true;
    in.playerCoors = {0.f, 0.f, 10.f};
    in.targetPosition = in.playerCoors;
    in.playerSpeed = {0.5f, 0.f, 0.f};
    in.targetMoveSpeed = in.playerSpeed;
    in.targetForward = {1.f, 0.f, 0.f};
    in.targetRight = {0.f, -1.f, 0.f};
    in.targetUp = {0.f, 0.f, 1.f};
    in.vehicleForward = in.targetForward;
    // A fresh start shows the help once per start, twice per game.
    ProcessObbeCinemaCameraCar(s, in, world, random);
    Check(s.helpMessage && s.helpMessagesLeft == 1, "first start shows CINCAM");
    Check(s.processedAny, "the camera ran");
    Check(s.index >= 0 && s.index <= 11, "a table index is chosen");
    DontProcessObbeCinemaCamera(s);
    ProcessObbeCinemaCameraCar(s, in, world, random);
    Check(s.helpMessage && s.helpMessagesLeft == 0, "second start shows CINCAM");
    DontProcessObbeCinemaCamera(s);
    ProcessObbeCinemaCameraCar(s, in, world, random);
    Check(!s.helpMessage, "third start shows no help");
    // With every line of sight blocked and no cop cars the fixed modes refuse and the heli finds
    // no clear start only when its lines are blocked; the table still ends on a mode.
    world.los = 0;
    world.plos = 100;
    ObbeCameraState blocked;
    ProcessObbeCinemaCameraCar(blocked, in, world, random);
    Check(blocked.view.camMode == obbe_cam_mode::FirstPerson && blocked.index == 11,
          "nothing else fits: the first-person fallback");
    // A flick of the right stick after centring moves to the next camera at once, backwards when left.
    world.los = 100;
    world.plos = 0;
    ObbeCameraState flick;
    ProcessObbeCinemaCameraCar(flick, in, world, random);
    in.timeMs += 33;
    in.frameCounter += 1;
    in.rightStickX = -128;
    ProcessObbeCinemaCameraCar(flick, in, world, random);
    Check(flick.direction == -1 && !flick.stickCentred, "a left flick reverses the cycle");
    in.timeMs += 33;
    in.frameCounter += 1;
    const std::int32_t index = flick.index;
    ProcessObbeCinemaCameraCar(flick, in, world, random);
    Check(flick.index == index || flick.timeStarted != in.timeMs, "a held stick does not flick again");
}

}

int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        const int result = CompareFixture(argv[1]);
        if (result != 0) {
            ++failures;
        }
    }
    if (failures != 0) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("obbe camera: all checks passed\n");
    return 0;
}
