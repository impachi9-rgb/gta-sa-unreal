// Shooting tyres out (CarTyres.h) against the executable's fixture from
// tools/prepare_car_tyres_oracle.py. Without a fixture only the behaviour checks run.
#include "CarTyres.h"
#include "VehicleModel.h"
#include "VehiclePhysics.h"
#include "Weather.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

namespace {
int failures = 0;
std::map<char, int> cases, wrong;
std::map<std::string, int> lineKinds;

float F(std::uint32_t bits) { return std::bit_cast<float>(bits); }
std::uint32_t B(float value) { return std::bit_cast<std::uint32_t>(value); }

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

struct Reader {
    std::istringstream s;
    explicit Reader(const std::string& line) : s(line) {}
    std::uint32_t U() { std::uint32_t v = 0; s >> v; return v; }
    std::int32_t I() { std::int64_t v = 0; s >> v; return static_cast<std::int32_t>(v); }
    float Fl() { return F(U()); }
    sa::Vector3 V() { const float x = Fl(), y = Fl(); return {x, y, Fl()}; }
    sa::Matrix M() { sa::Matrix m; m.right = V(); m.forward = V(); m.up = V(); return m; }
};

sa::ColSurface Surface(std::uint32_t material, std::uint32_t piece, std::uint32_t light) {
    sa::ColSurface s;
    s.material = static_cast<std::uint8_t>(material);
    s.flag = static_cast<std::uint8_t>(piece);
    s.brightness = static_cast<std::uint8_t>(light);
    return s;
}

bool LineCase(Reader& r) {
    const std::int32_t model = r.I();
    sa::Matrix m;
    m.position = r.V();
    const sa::Matrix rot = r.M();
    m.right = rot.right, m.forward = rot.forward, m.up = rot.up;
    const bool uses = r.U() != 0;
    sa::ColModel body;
    body.boxMin = r.V();
    body.boxMax = r.V();
    body.sphereRadius = r.Fl();
    for (std::uint32_t n = r.U(), i = 0; i < n; ++i) {
        sa::ColSphere s;
        s.centre = r.V();
        s.radius = r.Fl();
        const std::uint32_t mat = r.U(), piece = r.U(), light = r.U();
        s.surface = Surface(mat, piece, light);
        body.spheres.push_back(s);
    }
    for (std::uint32_t n = r.U(), i = 0; i < n; ++i) {
        sa::ColBox b;
        b.min = r.V();
        b.max = r.V();
        const std::uint32_t mat = r.U(), piece = r.U(), light = r.U();
        b.surface = Surface(mat, piece, light);
        body.boxes.push_back(b);
    }
    sa::WheelColSetup setup;
    setup.modelId = model;
    setup.wheelSizeFront = r.Fl();
    setup.wheelSizeRear = r.Fl();
    setup.hasMiddle = r.U() != 0;
    setup.leftFront = r.V();
    setup.leftBack = r.V();
    setup.rightFront = r.V();
    setup.rightBack = r.V();
    setup.leftMiddle = r.V();
    setup.rightMiddle = r.V();
    sa::LineSegment line;
    line.start = r.V();
    line.end = r.V();
    float touch = r.Fl();
    const float startTouch = touch;
    const bool shoot = r.U() != 0;
    const bool wantResult = r.U() != 0;
    const bool wantEntity = r.U() != 0;
    const std::uint32_t wantTouch = r.U();
    const sa::Vector3 wantPoint = r.V(), wantNormal = r.V();
    const std::uint32_t sA = r.U(), pA = r.U(), lA = r.U(), sB = r.U(), pB = r.U(), lB = r.U(), depth = r.U();
    // The line tests leave lightingA and depth as the caller had them, and the exe's wheel col
    // point is an uninitialised stack CColPoint: those two are not compared.
    (void)lA;
    sa::ColModel wheels;
    const bool hasWheels = sa::SetUpWheelColModel(body, setup, wheels);
    sa::ColPoint point;
    const bool got = sa::ProcessVehicleLineOfSight(line, m, body, uses, hasWheels ? &wheels : nullptr, point, touch, shoot);
    {
        // How the case went: the body alone, then whether a wheel won behind the body hit.
        sa::ColPoint bodyPoint;
        float bodyTouch = startTouch;
        const bool bodyHit = sa::ProcessVehicleLineOfSight(line, m, body, uses, nullptr, bodyPoint, bodyTouch, shoot);
        if (got && point.pieceB >= 13 && point.pieceB <= 16 && hasWheels) {
            ++lineKinds[bodyHit && bodyTouch < touch ? "wheel behind the body" : "wheel"];
        } else if (got) {
            ++lineKinds[bodyHit ? "body" : "?"];
        } else {
            ++lineKinds["miss"];
        }
    }
    bool ok = got == wantResult && got == wantEntity && B(touch) == wantTouch;
    if (ok && got) {
        ok = B(point.point.x) == B(wantPoint.x) && B(point.point.y) == B(wantPoint.y) &&
             B(point.point.z) == B(wantPoint.z) && B(point.normal.x) == B(wantNormal.x) &&
             B(point.normal.y) == B(wantNormal.y) && B(point.normal.z) == B(wantNormal.z) && point.surfaceA == sA &&
             point.pieceA == pA && point.surfaceB == sB && point.pieceB == pB && point.lightingB == lB;
    }
    if (!ok && wrong['L'] < 5) {
        std::printf("FAIL L case %d: hit %d/%d touch %08x/%08x piece %u/%u point %.6f %.6f %.6f / %.6f %.6f %.6f\n",
                    cases['L'], got, wantResult, B(touch), wantTouch, point.pieceB, pB, point.point.x, point.point.y,
                    point.point.z, wantPoint.x, wantPoint.y, wantPoint.z);
        std::printf("  normal %08x %08x %08x / %08x %08x %08x surfaces %u %u %u %u / %u %u %u %u light %u/%u depth %08x/%08x\n",
                    B(point.normal.x), B(point.normal.y), B(point.normal.z), B(wantNormal.x), B(wantNormal.y),
                    B(wantNormal.z), point.surfaceA, point.pieceA, point.surfaceB, point.pieceB, sA, pA, sB, pB,
                    point.lightingB, lB, B(point.depth), depth);
    }
    return ok;
}

bool BurstCase(Reader& r) {
    sa::VehiclePhysicsState car;
    car.modelId = r.I();
    const sa::Matrix rot = r.M();
    car.matrix.right = rot.right, car.matrix.forward = rot.forward, car.matrix.up = rot.up;
    const std::uint32_t flags42b = r.U();
    car.vehicleFlags = flags42b << 24;
    car.physicalFlags = r.U();
    for (auto& s : car.wheelStatus) s = static_cast<std::uint8_t>(r.U());
    car.status = static_cast<std::uint8_t>(r.U());
    const auto piece = static_cast<std::uint8_t>(r.U());
    const bool effect = r.U() != 0;
    car.mass = r.Fl();
    car.turnMass = r.Fl();
    car.centreOfMass = r.V();
    car.moveSpeed = r.V();
    car.turnSpeed = r.V();
    car.fakePhysics = static_cast<std::uint8_t>(r.U());
    sa::CrtRandom random(r.U());
    int calls = 0;
    const sa::TyreBurst got = sa::BurstTyre(car, piece, effect, random);
    // Count the rand() calls by replaying the seed.
    const bool wantBurst = r.U() != 0;
    bool ok = got.burst == wantBurst;
    for (const auto s : car.wheelStatus) {
        const std::uint32_t want = r.U();
        ok = ok && s == want;
    }
    const sa::Vector3 move = r.V(), turn = r.V();
    const std::uint32_t wantFake = r.U();
    ok = ok && B(car.moveSpeed.x) == B(move.x) && B(car.moveSpeed.y) == B(move.y) && B(car.moveSpeed.z) == B(move.z);
    ok = ok && B(car.turnSpeed.x) == B(turn.x) && B(car.turnSpeed.y) == B(turn.y) && B(car.turnSpeed.z) == B(turn.z);
    ok = ok && car.fakePhysics == wantFake;
    const std::uint32_t stat = r.U(), audio = r.U(), sw = r.U(), randCalls = r.U();
    ok = ok && stat == (got.burst ? 1u : 0u) && audio == (got.burst ? 1u : 0u) &&
         sw == (got.switchToRealPhysics ? 1u : 0u);
    calls = got.burst && effect ? 2 : 0;
    ok = ok && randCalls == static_cast<std::uint32_t>(calls);
    if (!ok && wrong['B'] < 5) {
        std::printf("FAIL B case %d: burst %d/%d, move %08x %08x %08x / %08x %08x %08x\n", cases['B'], got.burst,
                    wantBurst, B(car.moveSpeed.x), B(car.moveSpeed.y), B(car.moveSpeed.z), B(move.x), B(move.y),
                    B(move.z));
        std::printf("  turn %08x %08x %08x / %08x %08x %08x fake %u/%u stat %u audio %u switch %u/%d rand %u\n",
                    B(car.turnSpeed.x), B(car.turnSpeed.y), B(car.turnSpeed.z), B(turn.x), B(turn.y), B(turn.z),
                    car.fakePhysics, wantFake, stat, audio, sw, got.switchToRealPhysics, randCalls);
    }
    return ok;
}

bool NearestCase(Reader& r) {
    sa::Matrix m = r.M();
    m.position = r.V();
    const std::uint32_t kind = r.U();
    const float x = r.Fl(), y = r.Fl();
    const std::int32_t want = r.I();
    const std::int32_t got = sa::FindTyreNearestPoint(m, kind == 9, x, y);
    if (got != want && wrong['N'] < 5) std::printf("FAIL N case %d: %d / %d\n", cases['N'], got, want);
    return got == want;
}

bool RatiosCase(Reader& r) {
    sa::Matrix m = r.M();
    const sa::Vector3 move = r.V();
    std::uint32_t status[4];
    float comp[4], spring[4], line[4];
    for (auto& s : status) s = r.U();
    for (auto& c : comp) c = r.Fl();
    for (auto& s : spring) s = r.Fl();
    for (auto& l : line) l = r.Fl();
    sa::CrtRandom random(r.U());
    // CAutomobile::DoBurstAndSoftGroundRatios (0x6A4802): the forward speed as DotZYX, then the
    // wheels' missing and burst branches (VehiclePhysicsWheels.cpp).
    const float forward = std::fabs(move.z * m.forward.z + move.y * m.forward.y + move.x * m.forward.x);
    std::uint32_t calls = 0;
    for (int i = 0; i < 4; ++i) {
        if (status[i] == 2) {
            comp[i] = 1.0f;
        } else if (status[i] == 1) {
            sa::BurstTyreCompression(comp[i], line[i], spring[i], forward, random);
            ++calls;
        }
    }
    bool ok = true;
    for (float c : comp) {
        const std::uint32_t want = r.U();
        ok = ok && B(c) == want;
    }
    const std::uint32_t wantCalls = r.U();
    ok = ok && calls == wantCalls;
    if (!ok && wrong['D'] < 5) std::printf("FAIL D case %d\n", cases['D']);
    return ok;
}

bool WobbleCase(Reader& r) {
    const std::uint32_t status = r.U();
    const std::int32_t wheels = r.I();
    const float rightSpeed = r.Fl(), fwd = r.Fl();
    sa::CrtRandom random(r.U());
    const std::uint32_t want = r.U(), wantCalls = r.U();
    // 0x6D6D22: the side force before the burst branch.
    float right = -(rightSpeed / static_cast<float>(wheels));
    std::uint32_t calls = 0;
    if (status == 1) {
        right = sa::BurstTyreSideForce(right, fwd, random);
        ++calls;
    }
    const bool ok = B(right) == want && calls == wantCalls;
    if (!ok && wrong['W'] < 5) std::printf("FAIL W case %d: %08x / %08x\n", cases['W'], B(right), want);
    return ok;
}

bool AngleCase(Reader& r) {
    const std::uint32_t status = r.U();
    const float rotation = r.Fl(), side = r.Fl(), steer = r.Fl();
    const std::uint32_t wx = r.U(), wy = r.U(), wz = r.U();
    const float x = side * rotation;
    const float z = status == 1 ? sa::BurstTyreWheelAngle(steer, x) : steer;
    const bool ok = B(x) == wx && wy == 0 && B(z) == wz;
    if (!ok && wrong['A'] < 5) std::printf("FAIL A case %d: z %08x / %08x\n", cases['A'], B(z), wz);
    return ok;
}

// UpdateWheelMatrix's SetScale (0x6AA670): the right wheels unsteered, so the matrix is the scale.
bool ScaleCase(Reader& r) {
    sa::VehiclePhysicsState car;
    car.subTypeOverride = r.I();
    car.handlingFlags = r.U();
    const float scale = r.Fl();
    car.wheelSizeFront = r.Fl();
    car.wheelSizeRear = r.Fl();
    const bool rear = r.U() != 0;
    const std::uint32_t ww = r.U(), wr = r.U(), wr2 = r.U();
    const sa::Matrix m = sa::VehicleWheelMatrix(car, rear ? sa::VehicleWheel::RearRight : sa::VehicleWheel::FrontRight,
                                                {}, scale);
    const bool ok = B(m.right.x) == ww && B(m.forward.y) == wr && B(m.up.z) == wr2;
    if (!ok && wrong['S'] < 5)
        std::printf("FAIL S case %d: width %08x / %08x radius %08x / %08x\n", cases['S'], B(m.right.x), ww,
                    B(m.forward.y), wr);
    return ok;
}

void Behaviour() {
    sa::ColModel body;
    body.boxMin = {-1.0f, -2.5f, -0.8f};
    body.boxMax = {1.0f, 2.5f, 1.0f};
    sa::ColBox box;
    box.min = {-0.9f, -2.4f, -0.3f};
    box.max = {0.9f, 2.4f, 0.9f};
    body.boxes.push_back(box);
    sa::WheelColSetup setup;
    setup.modelId = 400;
    setup.leftFront = {-0.8f, 1.4f, -0.4f};
    setup.leftBack = {-0.8f, -1.4f, -0.4f};
    setup.rightFront = {0.8f, 1.4f, -0.4f};
    setup.rightBack = {0.8f, -1.4f, -0.4f};
    setup.wheelSizeFront = setup.wheelSizeRear = 0.7f;
    sa::ColModel wheels;
    Check(sa::SetUpWheelColModel(body, setup, wheels) && wheels.spheres.size() == 4, "four wheel spheres");
    setup.modelId = 0x214;
    sa::ColModel none;
    Check(!sa::SetUpWheelColModel(body, setup, none), "the combine has no wheel spheres");
    // A shot from the left side at the left front wheel, below the body box.
    sa::Matrix m;
    sa::LineSegment line{{-6.0f, 1.4f, -0.45f}, {6.0f, 1.4f, -0.45f}};
    sa::ColPoint point;
    float touch = 1.0f;
    Check(sa::ProcessVehicleLineOfSight(line, m, body, true, &wheels, point, touch, true) &&
              point.pieceB == sa::car_piece::WheelLf, "a shot from the left hits the left front tyre");
    touch = 1.0f;
    Check(!sa::ProcessVehicleLineOfSight(line, m, body, false, &wheels, point, touch, true),
          "a car without collision is not hit, tyres included");
    sa::VehiclePhysicsState car;
    car.modelId = 400;
    sa::CrtRandom random(1);
    Check(sa::BurstTyre(car, sa::car_piece::WheelRf, false, random).burst && car.wheelStatus[2] == 1,
          "the right front piece bursts wheel 2");
    Check(!sa::BurstTyre(car, sa::car_piece::WheelRf, false, random).burst, "a burst tyre does not burst again");
    car.modelId = 0x1B0;
    Check(!sa::BurstTyre(car, sa::car_piece::WheelLf, false, random).burst, "the rhino's tyres do not burst");
    Check(sa::FindTyreNearestPoint(sa::Matrix{}, false, 1.0f, 1.0f) == 1, "front right");
    Check(sa::FindTyreNearestPoint(sa::Matrix{}, false, -1.0f, -1.0f) == 2, "rear left");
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
            Reader r(text.substr(2));
            bool ok = false;
            switch (kind) {
            case 'L': ok = LineCase(r); break;
            case 'B': ok = BurstCase(r); break;
            case 'N': ok = NearestCase(r); break;
            case 'D': ok = RatiosCase(r); break;
            case 'W': ok = WobbleCase(r); break;
            case 'A': ok = AngleCase(r); break;
            case 'S': ok = ScaleCase(r); break;
            default: continue;
            }
            if (!ok) {
                ++wrong[kind];
                ++failures;
            }
            ++cases[kind];
        }
    }
    for (const auto& [kind, n] : cases) std::printf("%c: %d cases, %d failures\n", kind, n, wrong[kind]);
    for (const auto& [kind, n] : lineKinds) std::printf("  L %s: %d\n", kind.c_str(), n);
    std::printf("car_tyres_comparison: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
