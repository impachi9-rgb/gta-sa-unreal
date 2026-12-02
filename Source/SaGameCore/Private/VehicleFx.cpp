#include "VehicleFx.h"

#include "Collision.h"
#include "SurfaceInfos.h"
#include "VehiclePhysics.h"

#include <bit>
#include <cmath>
#include <limits>

namespace sa::vehfx {
namespace {

constexpr float B(std::uint32_t bits) { return std::bit_cast<float>(bits); }

constexpr float kZero = B(0x00000000u);         // 0x858B50
constexpr float kOne = B(0x3F800000u);          // 0x858624
constexpr float kHalf = B(0x3F000000u);         // 0x858B8C
constexpr float kRandToFloat = B(0x38000100u);  // 0x858C7C: 1 / 32767
constexpr float kLightMult = B(0x3F19999Au);    // 0.6: AddParticle's lightMult of the smoke and dirt
constexpr float kNoRotation = B(0xBF800000u);   // -1

// _ftol2 (0x821B40): truncation; out of range gives 0x80000000.
std::int32_t Ftol(float v) {
    if (!(v > -2147483648.0f && v < 2147483648.0f)) {
        return std::numeric_limits<std::int32_t>::min();
    }
    return static_cast<std::int32_t>(v);
}

float RandUnit(World& world) { return static_cast<float>(world.rand()) * kRandToFloat; }

// CGeneral::GetRandomNumberInRange(float, float) (0x41BD90): rand() * (1 / 32767) * (b - a) + a.
float RandomRange(World& world, float a, float b) {
    const float unit = RandUnit(world);
    return unit * (b - a) + a;
}

// CVector::Magnitude (0x4082C0): (x * x + y * y) + z * z.
float Magnitude(const Vector3& v) { return std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z); }

// CVector::NormaliseAndMag (0x59C970).
float NormaliseAndMag(Vector3& v) {
    const float m2 = (v.x * v.x + v.y * v.y) + v.z * v.z;
    if (!(m2 > kZero) && !std::isnan(m2)) {
        v.x = kOne;
        return kOne;
    }
    const float inverse = kOne / std::sqrt(m2);
    v.x = inverse * v.x;
    v.y = inverse * v.y;
    v.z = inverse * v.z;
    return kOne / inverse;
}

// The camera distance of the wheel and Fx_c functions: camera minus point, (dz² + dy²) + dx².
float DistanceSquaredZyx(const Vector3& camera, const Vector3& p) {
    const float dx = camera.x - p.x;
    const float dy = camera.y - p.y;
    const float dz = camera.z - p.z;
    return (dz * dz + dy * dy) + dx * dx;
}

// AddExhaustParticles' order: (dx² + dy²) + dz².
float DistanceSquaredXyz(const Vector3& camera, const Vector3& p) {
    const float dx = camera.x - p.x;
    const float dy = camera.y - p.y;
    const float dz = camera.z - p.z;
    return (dx * dx + dy * dy) + dz * dz;
}

Vector3 Scale(const Vector3& v, float f) { return {v.x * f, v.y * f, v.z * f}; }
Vector3 Sub(const Vector3& a, const Vector3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

// FxPrtMult_c::FxPrtMult_c (0x4AB290): r, g, b, a, size, rotation, life.
fx::ParticleMult Mult(std::uint32_t r, std::uint32_t g, std::uint32_t b, std::uint32_t a, std::uint32_t size,
                      std::uint32_t rotation, std::uint32_t life) {
    fx::ParticleMult m;
    m.colour = {B(r), B(g), B(b), B(a)};
    m.size = B(size);
    m.rotation = B(rotation);
    m.life = B(life);
    return m;
}

void Add(World& world, StaticSystem system, const Vector3& position, const Vector3& velocity, float timeSince,
         const fx::ParticleMult& mult, float brightness, float lightMult) {
    Particle p;
    p.system = system;
    p.position = position;
    p.velocity = velocity;
    p.timeSince = timeSince;
    p.mult = mult;
    p.rotZ = kNoRotation;
    p.brightness = brightness;
    p.lightMult = lightMult;
    p.local = false;
    if (world.addParticle) {
        world.addParticle(p);
    }
}

// (CTimer::m_FrameCounter + the model index) & mask: the model's low byte in most callers.
std::uint32_t FrameAndModel(const World& world, const Vehicle& v) {
    return world.frameCounter + static_cast<std::uint8_t>(v.physics.modelId);
}

// The distance gate of Fx_c::AddWheelSpray / Grass / Gravel / Mud (0x49FB8D): true to go on.
bool WheelFxNear(const World& world, const Vehicle& v, const Vector3& position) {
    const float d2 = DistanceSquaredZyx(world.camera, position);
    if (d2 > B(0x441C4000u) || std::isnan(d2)) { // 0x85A6E8: 625
        return false;
    }
    if (d2 > B(0x43C80000u)) { // 0x85A700: 400
        return (FrameAndModel(world, v) & 3u) == 0;
    }
    if (d2 > B(0x42800000u) || !world.playerVehicle) { // 0x859A44: 64
        return (FrameAndModel(world, v) & 1u) == 0;
    }
    return true;
}

// The gate of Fx_c::AddWheelDust / Sand (0x4A09C0, 0x4A0610) by the FX quality.
bool DustNear(const World& world, const Vehicle& v, const Vector3& position) {
    const float d2 = DistanceSquaredZyx(world.camera, position);
    if (!(d2 < B(0x441C4000u) || d2 == B(0x441C4000u))) {
        return false;
    }
    // The model index is read as a short here; the low bits are the same.
    const std::uint32_t u = world.frameCounter + static_cast<std::uint32_t>(static_cast<std::int16_t>(v.physics.modelId));
    std::uint32_t rest = 0;
    if (world.fxQuality < 1) {
        if (world.fxQuality != 0) {
            return true;
        }
        if ((u & 3u) != 0) {
            return false;
        }
        if (d2 <= B(0x42800000u) && world.playerVehicle) {
            return true;
        }
        rest = u & 7u;
    } else {
        if ((u & 1u) != 0) {
            return false;
        }
        if (d2 <= B(0x42800000u) && world.playerVehicle) {
            return true;
        }
        rest = u & 3u;
    }
    return rest == 0;
}

// Fx_c::AddWheelGrass (0x49FF20), AddWheelGravel (0x4A0170) and AddWheelMud (0x4A03C0): the
// same body with another colour; only the player's car throws them.
void AddWheelClods(Vehicle& v, const Vector3& position, float brightness, std::uint32_t r, std::uint32_t g,
                   std::uint32_t b, World& world) {
    if (!v.state.driverIsPlayer || !WheelFxNear(world, v, position)) {
        return;
    }
    fx::ParticleMult mult = Mult(r, g, b, 0x3F800000u, 0, 0, 0x3D4CCCCDu);
    const Vector3& speed = v.physics.moveSpeed;
    for (int i = 0; i < 3; ++i) {
        mult.size = RandUnit(world) * B(0x3CF5C28Fu) + B(0x3CF5C28Fu); // 0x858B10: 0.03
        Vector3 velocity;
        const float sx = speed.x * B(0xBFC00000u);                     // 0x85A704: -1.5
        velocity.x = RandUnit(world) * sx;
        const float sy = speed.y * B(0xBFC00000u);
        velocity.y = RandUnit(world) * sy;
        velocity.z = RandUnit(world) * B(0x3FC00000u) + B(0x40000000u); // 1.5, 2
        Vector3 at = position;
        at.x = (RandUnit(world) * B(0x3ECCCCCDu) + at.x) - B(0x3E4CCCCDu); // 0.4, 0.2
        at.y = (RandUnit(world) * B(0x3ECCCCCDu) + at.y) - B(0x3E4CCCCDu);
        Add(world, StaticSystem::WheelDirt, at, velocity, 0.0f, mult, brightness, kLightMult);
    }
}

// Fx_c::AddWheelSpray (0x49FB30): water thrown up by the wheel (prt_boatsplash).
void AddWheelSpray(Vehicle& v, const Vector3& position, bool spinning, bool inWater, float brightness, World& world) {
    if (!WheelFxNear(world, v, position)) {
        return;
    }
    const Vector3& speed = v.physics.moveSpeed;
    if (!(std::fabs(Magnitude(speed)) > B(0x3C23D70Au)) && !spinning) { // 0x858C58: 0.01
        return;
    }
    fx::ParticleMult mult = Mult(0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3D4CCCCDu, 0, 0x3F800000u, 0);
    float f = kOne;
    if (!spinning) {
        const float twice = Magnitude(speed) + Magnitude(speed);
        if (!(twice > kOne)) {
            f = twice;
        }
    }
    mult.colour[3] = (f + kOne) * (inWater ? B(0x3E4CCCCDu) : B(0x3E19999Au)); // 0.2, 0.15
    mult.life = B(0x3DA3D70Au);                                               // 0.08
    mult.size = (f + kOne) * B(0x3E4CCCCDu);
    const float a = (f + kOne) * B(0x41200000u);                               // 0x85862C: 10
    const float low = B(0x41F00000u) - a;                                      // 0x858CA4: 30
    const float k = RandUnit(world) * ((a + B(0x41F00000u)) - low) + low;
    const Vector3 velocity{k * speed.x, k * speed.y, k * speed.z};
    const float ts = world.timeStep;
    const Vector3 step{ts * speed.x, ts * speed.y, ts * speed.z};
    std::int32_t count = Ftol(std::sqrt((step.z * step.z + step.y * step.y) + step.x * step.x));
    if (count < 1) {
        count = 1;
    }
    const float inverse = kOne / static_cast<float>(count);
    for (std::int32_t i = 0; i < count; ++i) {
        const float sx = inverse * speed.x;
        const float sy = inverse * speed.y;
        const float sz = inverse * speed.z;
        const float fi = static_cast<float>(i);
        const float ox = sx * fi * ts;
        const float oy = sy * fi * ts;
        const float oz = sz * fi * ts;
        Vector3 at{position.x - ox, position.y - oy, position.z - oz};
        at.z = at.z + B(0x3E800000u);                                          // 0x858C84: 0.25
        Vector3 vel = velocity;
        vel.z = (RandUnit(world) + kOne) * f + vel.z;
        Add(world, StaticSystem::BoatSplash, at, vel, 0.0f, mult, brightness, kLightMult);
    }
}

// Fx_c::AddWheelDust (0x4A09C0) and AddWheelSand (0x4A0610): prt_sand behind the wheel.
void AddWheelDustOrSand(Vehicle& v, const Vector3& position, bool spinning, float brightness, bool sand,
                        World& world) {
    if (!DustNear(world, v, position)) {
        return;
    }
    fx::ParticleMult mult = sand ? Mult(0x3F4F5C29u, 0x3F2B851Fu, 0x3F11EB85u, 0x3F000000u, 0x3F800000u, 0, 0)
                                 : Mult(0x3F028F5Cu, 0x3EE147AEu, 0x3E9EB852u, 0x3F000000u, 0x3F800000u, 0, 0);
    const Vector3& speed = v.physics.moveSpeed;
    const float gas = std::fabs(v.physics.gasPedal);
    float f = kOne;
    if (!spinning) {
        const float twice = Magnitude(speed) + Magnitude(speed);
        if (!(twice > kOne)) {
            f = twice;
        }
    }
    if (sand) {
        mult.life = (kOne + f) * B(0x3DCCCCCDu);                               // 0x858B1C: 0.1
    } else {
        mult.life = B(0x3D4CCCCDu) * f + B(0x3DCCCCCDu);                       // 0x858C28: 0.05
    }
    mult.size = B(0x3F666666u) * f + B(0x3DCCCCCDu);                            // 0x858C20: 0.9
    float k = B(0x3FC00000u);                                                    // 0x858CE8: 1.5
    if (v.model.subClass == 10) {
        k = B(0x40000000u);
        mult.size = mult.size * B(0x3E800000u);                                  // 0.25
    } else if (v.model.subClass == 9 || v.model.subClass == 2) {
        k = B(0x40000000u);
        mult.size = mult.size * kHalf;
    } else {
        mult.size = mult.size * B(0x3F333333u);                                  // 0x858CB0: 0.7
    }
    const float ts = world.timeStep;
    const Vector3 step{ts * speed.x, ts * speed.y, ts * speed.z};
    std::int32_t count = Ftol(std::sqrt((step.z * step.z + step.y * step.y) + step.x * step.x) * k);
    if (count < 1) {
        count = 1;
    }
    // _ftol2 pops its operand and the caller drops k: f is what is left on the x87 stack.
    const float rise = (f + B(0x3F4CCCCDu)) - B(0x3E4CCCCDu);                  // 0.8, 0.2
    const float countF = static_cast<float>(count);
    for (std::int32_t i = 0; i < count; ++i) {
        Vector3 velocity;
        const float vx = gas * speed.x * B(0xC2200000u);                         // 0x85A708: -40
        velocity.x = RandUnit(world) * vx;
        const float vy = gas * speed.y * B(0xC2200000u);
        velocity.y = RandUnit(world) * vy;
        velocity.z = RandUnit(world) * rise + B(0x3E4CCCCDu);
        const float t = kOne - static_cast<float>(i) / countF;
        const Vector3 at{position.x - step.x * t, position.y - step.y * t, position.z - step.z * t};
        Add(world, StaticSystem::Sand, at, velocity, 0.0f, mult, brightness, B(0x3F333333u));
    }
}

// The size and life of the tyre smoke for small vehicles (0x6DED46): true for bikes, quads
// and BMXs.
bool ScaleSmokeForSubClass(const Vehicle& v, fx::ParticleMult& mult) {
    const std::int32_t sub = v.model.subClass;
    if (sub == 9 || sub == 2) {
        mult.size = mult.size * kHalf;
        return true;
    }
    if (sub == 10) {
        mult.size = mult.size * B(0x3E4CCCCDu); // 0x858CC4: 0.2
        mult.life = mult.life * B(0x3E99999Au); // 0x858C24: 0.3
        return true;
    }
    return false;
}

void RandomSmokeColour(fx::ParticleMult& mult, World& world) {
    const float c = RandomRange(world, kHalf, kOne);
    mult.colour[2] = c;
    const float g = c * B(0x3F666666u);
    mult.colour[1] = g;
    mult.colour[0] = g;
}

}

std::string_view StaticSystemName(StaticSystem system) {
    static constexpr std::string_view kNames[] = {
        "prt_blood", "prt_boatsplash", "prt_bubble", "prt_cardebris", "prt_collisionsmoke", "prt_gunshell",
        "prt_sand", "prt_sand2", "prt_smoke_huge", "prt_smokeII_3_expand", "prt_spark", "prt_spark_2",
        "prt_splash", "prt_wake", "prt_watersplash", "prt_wheeldirt", "prt_glass",
    };
    return kNames[static_cast<std::size_t>(system)];
}

// --- CSkidmarks ---------------------------------------------------------------------------------

void Skidmarks::Clear() {
    for (Skidmark& mark : marks) {
        mark.state = 0;
        mark.active = false;
    }
}

void Skidmarks::Update(std::uint32_t time) {
    for (Skidmark& mark : marks) {
        if (mark.state == 1) {
            if (!mark.active) {
                // 0x7205E0: the executable assigns the times (gta-reversed adds to them).
                mark.state = 2;
                if (mark.numParts < 4) {
                    mark.fadeBegin = time + 2500u;
                    mark.disappearAt = time + 5000u;
                } else if (mark.numParts < 9) {
                    mark.fadeBegin = time + 5000u;
                    mark.disappearAt = time + 10000u;
                } else {
                    mark.fadeBegin = time + 10000u;
                    mark.disappearAt = time + 20000u;
                }
            }
        } else if (mark.state == 2 && mark.disappearAt < time) {
            mark.state = 0;
        }
        mark.active = false;
    }
}

void Skidmarks::RegisterOne(std::uint32_t id, const Vector3& position, float dirX, float dirY, std::uint32_t type,
                            bool& bloodState, float length, std::uint32_t time,
                            const std::function<bool(const Vector3&, float)>& sphereVisible) {
    // CReplay::Mode == MODE_PLAYBACK returns at once; there is no replay.
    for (Skidmark& mark : marks) {
        if (mark.state != 1 || mark.id != id) {
            continue;
        }
        // CSkidmark::RegisterNewPart (inlined at 0x720ABE).
        if ((mark.type == 3) != bloodState) {
            mark.state = 2;
            mark.fadeBegin = time + 10000u;
            mark.disappearAt = time + 20000u;
            return;
        }
        mark.active = true;
        if (time - mark.lastUpdate < 101u) {
            mark.position[static_cast<std::size_t>(mark.numParts)] = position;
            return;
        }
        mark.lastUpdate = time;
        if (mark.numParts > 14) {
            mark.state = 2;
            mark.fadeBegin = time + 10000u;
            mark.disappearAt = time + 20000u;
            bloodState = false;
            return;
        }
        ++mark.numParts;
        const auto n = static_cast<std::size_t>(mark.numParts);
        mark.position[n] = position;
        const Vector3& prev = mark.position[n - 1];
        // The strip's direction across: (y - prev.y, prev.x - x), normalised (CVector2D::Normalise).
        float acrossX = position.y - prev.y;
        float acrossY = prev.x - position.x;
        const float acrossLength = std::sqrt(acrossY * acrossY + acrossX * acrossX);
        if (acrossLength > kZero || std::isnan(acrossLength)) {
            const float inverse = kOne / acrossLength;
            acrossX = inverse * acrossX;
            acrossY = inverse * acrossY;
        } else {
            acrossX = kOne;
        }
        const float dirLength = std::sqrt(dirX * dirX + dirY * dirY);
        if (dirLength > kZero || std::isnan(dirLength)) {
            const float inverse = kOne / dirLength;
            dirX = inverse * dirX;
            dirY = inverse * dirY;
        } else {
            dirX = kOne;
        }
        const float dot = std::fabs(acrossX * dirX + acrossY * dirY) + kOne;
        mark.partDirX[n] = dot * acrossX * length * kHalf;
        mark.partDirY[n] = dot * acrossY * length * kHalf;
        if (mark.numParts == 1) {
            mark.partDirX[0] = mark.partDirX[1];
            mark.partDirY[0] = mark.partDirY[1];
        }
        if (mark.numParts > 8) {
            bloodState = false;
        }
        return;
    }
    int slot = kCount;
    for (int i = 0; i < kCount; ++i) {
        if (marks[static_cast<std::size_t>(i)].state == 0) {
            slot = i;
            break;
        }
    }
    if (slot == kCount) {
        // The oldest mark not registered this frame that the camera does not see.
        std::uint32_t oldest = 0xFFFFFFFFu;
        int found = -1;
        for (int i = 0; i < kCount; ++i) {
            const Skidmark& mark = marks[static_cast<std::size_t>(i)];
            if (mark.active || !(mark.lastUpdate < oldest)) {
                continue;
            }
            const Vector3& last = mark.position[static_cast<std::size_t>(mark.numParts)];
            const Vector3& first = mark.position[0];
            const Vector3 centre{(last.x + first.x) * kHalf, (last.y + first.y) * kHalf, (last.z + first.z) * kHalf};
            const float dx = first.x - centre.x;
            const float dy = first.y - centre.y;
            const float dz = first.z - centre.z;
            const float radius = std::sqrt((dx * dx + dy * dy) + dz * dz);
            if (!(sphereVisible && sphereVisible(centre, radius))) {
                oldest = mark.lastUpdate;
                found = i;
            }
        }
        if (found >= 0) {
            slot = found;
        }
    }
    if (slot >= kCount) {
        bloodState = false;
        return;
    }
    // CSkidmark::Init (inlined at 0x720E21).
    Skidmark& mark = marks[static_cast<std::size_t>(slot)];
    mark.id = id;
    mark.state = 1;
    mark.position[0] = position;
    mark.partDirX[0] = 0.0f;
    mark.partDirY[0] = 0.0f;
    mark.active = true;
    mark.numParts = 0;
    mark.lastUpdate = time - 1000u;
    mark.type = bloodState ? 3u : type;
}

bool Skidmarks::Strip(int index, std::uint32_t time, float dnBalance, std::vector<SkidmarkVertex>& out) const {
    out.clear();
    const Skidmark& mark = marks[static_cast<std::size_t>(index)];
    if (mark.state == 0 || mark.numParts < 1) {
        return false;
    }
    // The type's colour (0x8D5D78..), darkened by the day and night balance (0x72070A).
    std::array<std::uint8_t, 3> colour{};
    switch (mark.type) {
    case 1: colour = {45, 31, 4}; break;
    case 2: colour = {69, 69, 61}; break;
    case 3: colour = {32, 0, 0}; break;
    default: break;
    }
    const float balance = (kOne - dnBalance) * B(0x3F19999Au) + B(0x3ECCCCCDu); // 0.6, 0.4
    for (std::uint8_t& c : colour) {
        c = static_cast<std::uint8_t>(Ftol(static_cast<float>(c) * balance));
    }
    std::uint32_t alpha = 255;
    if (mark.state != 1 && time >= mark.fadeBegin) {
        alpha = ((mark.disappearAt - time) * 255u) / (mark.disappearAt - mark.fadeBegin);
    }
    const auto a16 = static_cast<std::int32_t>(static_cast<std::int16_t>(alpha));
    for (int part = 0; part <= mark.numParts; ++part) {
        const auto p = static_cast<std::size_t>(part);
        std::int32_t half = 0x80;
        if (part == 0 || (part == mark.numParts && mark.state == 2)) {
            half = 0;
        }
        const auto vertexAlpha = static_cast<std::uint8_t>((half * a16) >> 8);
        const Vector3& at = mark.position[p];
        const float z = at.z + B(0x3DCCCCCDu);                                  // 0.1
        const float v = static_cast<float>(part) * B(0x40A051ECu);             // 0x8729AC: 5.01
        SkidmarkVertex a;
        a.position = {mark.partDirX[p] + at.x, mark.partDirY[p] + at.y, z};
        a.rgba = {colour[0], colour[1], colour[2], vertexAlpha};
        a.u = 0.0f;
        a.v = v;
        SkidmarkVertex b = a;
        b.position = {at.x - mark.partDirX[p], at.y - mark.partDirY[p], z};
        b.u = kOne;
        out.push_back(a);
        out.push_back(b);
    }
    return true;
}

// --- CVehicle ------------------------------------------------------------------------------------

float FindWheelWidth(const Vehicle& v, bool rear) {
    // The virtual slot (+0xFC) of a bike or a BMX returns a constant for either wheel.
    if (v.model.subClass == 9) {
        return B(0x3E19999Au);                                                  // CBike 0x6B8940: 0.15
    }
    if (v.model.subClass == 10) {
        return B(0x3D8F5C29u);                                                  // CBmx 0x6C0550: 0.07
    }
    float width = (rear ? v.model.wheelSizeRear : v.model.wheelSizeFront) * B(0x3EB6DB6Eu); // 0x87111C: 1 / 2.8
    const std::uint32_t flags = (v.physics.handlingFlags >> 8) & 0xFFu;
    if (rear) {
        if ((flags & 0xF0u) != 0) {
            if (flags & 0x10u) {
                width = width * B(0x3F266666u);                                // 0.65
            } else if (flags & 0x20u) {
                width = width * B(0x3F4CCCCDu);                                // 0.8
            } else if (flags & 0x40u) {
                width = width * B(0x3F8CCCCDu);                                // 1.1
            } else if (flags & 0x80u) {
                width = width * B(0x3FA00000u);                                // 1.25
            }
        }
    } else if ((flags & 0x0Fu) != 0) {
        if (flags & 0x01u) {
            width = width * B(0x3F266666u);
        } else if (flags & 0x02u) {
            width = width * B(0x3F4CCCCDu);
        } else if (flags & 0x04u) {
            width = width * B(0x3F8CCCCDu);
        } else if (flags & 0x08u) {
            width = width * B(0x3FA00000u);
        }
    }
    if (static_cast<std::int16_t>(v.physics.modelId) == 571) {                 // MODEL_KART
        width = width * B(0x3FC00000u);                                        // 1.5
    }
    return width;
}

void AddSparks(const Vector3& origin, const Vector3& direction, float force, std::int32_t amount,
               const Vector3& across, std::uint8_t type, float spread, float life, World& world) {
    const float d2 = DistanceSquaredZyx(world.camera, origin);
    if (d2 > B(0x46AFC800u)) {                                                  // 0x85A6FC: 22500
        return;
    }
    if (d2 > B(0x43610000u) && (world.frameCounter & 1u) != 0) {               // 0x8599D4: 225
        return;
    }
    const fx::ParticleMult mult = Mult(0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3F800000u, 0,
                                       std::bit_cast<std::uint32_t>(life * B(0x3F4CCCCDu)));
    const Vector3 step{across.x * world.timeStep, across.y * world.timeStep, across.z * world.timeStep};
    if (amount <= 0) {
        return;
    }
    const float amountF = static_cast<float>(amount);
    const float low = -spread;
    const float range = spread - low;
    for (std::int32_t i = 0; i < amount; ++i) {
        const float t = kOne - static_cast<float>(i) / amountF;
        Vector3 dir = direction;
        dir.x = RandUnit(world) * (spread - low) + low + dir.x;
        dir.y = RandUnit(world) * (spread - low) + low + dir.y;
        dir.z = RandUnit(world) * range + low + dir.z;
        const Vector3 velocity{dir.x * force, dir.y * force, dir.z * force};
        const Vector3 at{origin.x - step.x * t, origin.y - step.y * t, origin.z - step.z * t};
        Add(world, type != 0 ? StaticSystem::Spark : StaticSystem::Spark2, at, velocity, t * B(0x3D4CCCCDu), mult,
            B(0x3F99999Au), kLightMult);                                       // 0.05, brightness 1.2
    }
}

bool AddWheelDirtAndWater(Vehicle& v, const ColPoint& colPoint, bool produceDrops, bool spinning, bool inWater,
                          World& world) {
    const SurfaceInfos& s = *world.surfaces;
    const std::uint32_t surface = colPoint.surfaceB;
    const float brightness = v.physics.contactSurfaceBrightness;
    if (!produceDrops && !s.IsSand(surface)) {
        return false;
    }
    if (inWater) {
        AddWheelSpray(v, colPoint.point, spinning, true, brightness, world);
        return false;
    }
    if (s.CreatesWheelGrass(surface)) {
        AddWheelClods(v, colPoint.point, brightness, 0x3CF5C28Fu, 0x3DB851ECu, 0x3CF5C28Fu, world);
        return false;
    }
    if (s.CreatesWheelGravel(surface)) {
        AddWheelClods(v, colPoint.point, brightness, 0x3E800000u, 0x3E800000u, 0x3E800000u, world);
        return true;
    }
    if (s.CreatesWheelMud(surface)) {
        AddWheelClods(v, colPoint.point, brightness, 0x3E800000u, 0x3DF5C28Fu, 0x3D75C28Fu, world);
        return false;
    }
    const bool dust = s.CreatesWheelDust(surface);
    if (dust || s.CreatesWheelSand(surface)) {
        // Wet roads skip some of it: GetRandomNumberInRange(WetRoads, 1.01) above 0.5.
        if (world.wetRoads > kZero && RandomRange(world, world.wetRoads, B(0x3F8147AEu)) > kHalf) {
            return false;
        }
        AddWheelDustOrSand(v, colPoint.point, spinning, brightness, !dust, world);
        return false;
    }
    if (!s.CreatesWheelSpray(surface) || !(world.wetRoads > B(0x3ECCCCCDu)) || world.camNoRain) {
        return true;
    }
    AddWheelSpray(v, colPoint.point, spinning, false, brightness, world);
    return false;
}

void AddSingleWheelParticles(Vehicle& v, std::uint32_t wheelState, std::uint32_t wheelStatus, float suspensionRatio,
                             float speed, const ColPoint& colPoint, const Vector3& position, std::int32_t wheelIndex,
                             std::uint32_t skidmarkType, bool& bloodState, std::uint32_t flags, World& world) {
    if (v.state.offscreen) {
        return;
    }
    const VehiclePhysicsState& car = v.physics;
    const SurfaceInfos& s = *world.surfaces;
    const float d2 = DistanceSquaredZyx(world.camera, car.matrix.position);
    if (d2 > B(0x441C4000u) && (car.vehicleLowerFlags & 0x100u) == 0) {      // 625, bAlwaysSkidMarks
        return;
    }
    bool emit = true;
    if (d2 > B(0x43C80000u)) {
        emit = (FrameAndModel(world, v) & 3u) == 0;
    } else if (d2 > B(0x42800000u) || !world.playerVehicle) {
        emit = (FrameAndModel(world, v) & 1u) == 0;
    }
    if (!(suspensionRatio < kOne)) {
        return;
    }
    bool inWater = false;
    if (s.IsWater(colPoint.surfaceB)) {
        inWater = true;
    } else if ((car.physicalFlags & VehiclePhysicalFlag::kTouchingWater) != 0 && world.waterLevel) {
        float level = 0.0f;
        if (world.waterLevel(position, level) && !(level < position.z) && !std::isnan(level)) {
            inWater = true;
        }
    }
    const bool slow = speed < kOne;
    // Sparks of a wheel on its rim (0x6DE9F6).
    if (wheelStatus == 1 && (speed > B(0x3DCCCCCDu) || wheelState == 1) && s.GetFrictionEffect(colPoint.surfaceB) == 1) {
        Vector3 dir{car.moveSpeed.x * B(0xC2480000u), car.moveSpeed.y * B(0xC2480000u),
                    car.moveSpeed.z * B(0xC2480000u) + B(0x40200000u)};           // -50, 2.5
        float count = speed * B(0x42000000u);                                    // 32
        if (wheelState == 1 && speed < B(0x3E4CCCCDu)) {
            const Vector3 t = Scale(Scale(car.matrix.forward, car.gasPedal), B(0xC1400000u)); // -12
            dir = {t.x, t.y, t.z + B(0x40200000u)};
            count = B(0x41200000u);                                              // 10
        }
        const float force = NormaliseAndMag(dir);
        AddSparks(position, dir, force, Ftol(count), car.moveSpeed, 1, B(0x3DCCCCCDu), B(0x3E99999Au), world);
        world.unported |= Unported::kSparksAudio;
    }
    world.unported |= Unported::kMakeDirty;
    switch (wheelState) {
    case 1: { // WHEEL_STATE_SPINNING
        if (AddWheelDirtAndWater(v, colPoint, slow, true, inWater, world) && emit) {
            fx::ParticleMult mult = Mult(0x3F666666u, 0x3F666666u, 0x3F800000u, 0x3F000000u, 0x3F800000u,
                                         0x3F800000u, 0x3F000000u);
            if (Magnitude(car.moveSpeed) > B(0x3E19999Au)) {                   // 0x858FCC: 0.15
                mult.colour[3] = B(0x3E99999Au);
                mult.size = kHalf;
            }
            ScaleSmokeForSubClass(v, mult);
            const float gas = std::fabs(car.gasPedal);
            Vector3 velocity;
            velocity.x = RandomRange(world, 0.0f, gas * car.moveSpeed.x * B(0xC1F00000u)); // -30
            velocity.y = RandomRange(world, 0.0f, gas * car.moveSpeed.y * B(0xC1F00000u));
            velocity.z = static_cast<float>(world.rand() % 10000) * B(0x38D1B717u) * B(0x3F4CCCCDu); // 0.0001, 0.8
            RandomSmokeColour(mult, world);
            Add(world, StaticSystem::SmokeII3Expand, position, velocity, 0.0f, mult, car.contactSurfaceBrightness,
                kLightMult);
        }
        break;
    }
    case 2: // WHEEL_STATE_SKIDDING
        if (flags & 4u) {
            return;
        }
        [[fallthrough]];
    case 3: { // WHEEL_STATE_FIXED
        if (speed > B(0x3CF5C28Fu) && AddWheelDirtAndWater(v, colPoint, slow, false, inWater, world) && emit) {
            fx::ParticleMult mult = Mult(0x3F666666u, 0x3F666666u, 0x3F800000u, 0x3F000000u, 0x3F333333u,
                                         0x3F800000u, 0x3E99999Au);
            const float factor = ScaleSmokeForSubClass(v, mult) ? B(0x40400000u) : B(0x40000000u);
            const Vector3 step = Scale(car.moveSpeed, world.timeStep);
            std::int32_t count = Ftol(Magnitude(step) * factor);
            if (count < 1) {
                count = 1;
            }
            const float countF = static_cast<float>(count);
            for (std::int32_t i = 0; i < count; ++i) {
                RandomSmokeColour(mult, world);
                const float t = kOne - static_cast<float>(i) / countF;
                const Vector3 at = Sub(position, Scale(step, t));
                Add(world, StaticSystem::SmokeII3Expand, at, {0.0f, 0.0f, kHalf}, B(0x3E99999Au), mult,
                    car.contactSurfaceBrightness, kLightMult);
            }
        }
        break;
    }
    default: { // WHEEL_STATE_NORMAL
        if (speed > B(0x3CF5C28Fu)) {
            AddWheelDirtAndWater(v, colPoint, slow, false, inWater, world);
        }
        const bool skidder = (car.vehicleLowerFlags & 0x100u) != 0 && (wheelIndex & 1) != 0 &&
                             std::sqrt(car.moveSpeed.x * car.moveSpeed.x + car.moveSpeed.y * car.moveSpeed.y) >
                                 B(0x3D23D70Au); // 0x858CEC: 0.04
        if (!skidder && !bloodState && (flags & 2u) == 0) {
            return;
        }
        break;
    }
    }
    if (wheelStatus == 1) {
        return;
    }
    Vector3 skid = position;
    if (static_cast<std::int16_t>(car.modelId) == 471) {                       // MODEL_QUAD
        const Vector3 offset = Scale(car.matrix.right, B(0x3E19999Au));        // 0.15
        if (wheelIndex < 2) {
            skid = {skid.x + offset.x, skid.y + offset.y, skid.z + offset.z};
        } else {
            skid = Sub(skid, offset);
        }
    }
    if (inWater || !world.skidmarks) {
        return;
    }
    const float width = FindWheelWidth(v, (wheelIndex & 1) != 0);
    world.skidmarks->RegisterOne(v.state.id + static_cast<std::uint32_t>(wheelIndex), skid, car.matrix.forward.x,
                                 car.matrix.forward.y, skidmarkType, bloodState, width, world.timeInMilliseconds,
                                 world.sphereVisible);
}

void AddExhaustParticles(Vehicle& v, World& world) {
    if (v.state.offscreen) {
        return;
    }
    const VehiclePhysicsState& car = v.physics;
    const float d2 = DistanceSquaredXyz(world.camera, car.matrix.position);
    if (d2 > B(0x43800000u)) {                                                  // 0x858FB4: 256
        return;
    }
    if (d2 > B(0x42800000u) && (FrameAndModel(world, v) & 1u) == 0) {
        return;
    }
    Vector3 first = v.model.exhaust;
    Vector3 second{first.x * B(0xBF800000u), first.y, first.z};
    bool twin = ((car.handling.modelFlags >> 13) & 1u) != 0;
    if (v.model.subClass == 9) {
        // CBike: the lean matrix (the caller's vehicle.matrix) and the models with a choice of
        // exhausts by the extra.
        const auto model = static_cast<std::int16_t>(car.modelId);
        if (model == 521) {                                                     // MODEL_FCR900
            if (v.state.extra0 == 1 || v.state.extra0 == 2) {
                twin = true;
            }
        } else if (model == 522) {                                              // MODEL_NRG500
            if (v.state.extra0 == 0 || v.state.extra0 == 1) {
                second = v.model.exhaustSecondary;
            }
        } else if (model == 581) {                                              // MODEL_BF400
            if (v.state.extra0 == 2) {
                twin = true;
            }
        }
    }
    // operator!= (0x509760) against a zero vector: no exhaust dummy, no smoke.
    if (!(first.x != 0.0f || first.y != 0.0f || first.z != 0.0f)) {
        return;
    }
    const Vector3& forward = car.matrix.forward;
    const Vector3& speed = car.moveSpeed;
    Vector3 velocity{};
    // The z of the velocity stays 0 (0x6DE404); gta-reversed scales the whole speed.
    if ((forward.z * speed.z + forward.y * speed.y) + forward.x * speed.x < B(0x3D4CCCCDu)) { // 0.05
        if (!world.exhaustFactorSet) {
            world.exhaustFactorSet = true;
            world.exhaustFactor = RandomRange(world, B(0xBFE66666u), B(0xBF666666u)); // -1.8, -0.9
        }
        velocity.x = world.exhaustFactor * forward.x;
        velocity.y = world.exhaustFactor * forward.y;
    } else {
        velocity.x = speed.x * B(0x41F00000u);                                  // 30
        velocity.y = speed.y * B(0x41F00000u);
    }
    first = TransformPoint(v.matrix, first);
    const bool touching = (car.physicalFlags & VehiclePhysicalFlag::kTouchingWater) != 0 && world.waterLevel;
    bool firstSubmerged = false;
    bool secondSubmerged = false;
    float level = 0.0f;
    if (touching && world.waterLevel(first, level) && !(level < first.z) && !std::isnan(level)) {
        firstSubmerged = true;
    }
    if (twin) {
        second = TransformPoint(v.matrix, second);
        if (touching && world.waterLevel(second, level) && !(level < second.z) && !std::isnan(level)) {
            secondSubmerged = true;
        }
    }
    const float r = RandUnit(world);
    if (!((r + r + kOne) * (car.gasPedal + B(0x3F8CCCCDu)) > B(0x40200000u))) { // 1.1, 2.5
        return;
    }
    const float s = Magnitude(speed) * kHalf;
    float alpha = B(0x3E800000u) - s;                                           // 0.25
    if (kZero > alpha) {
        alpha = 0.0f;
    }
    float life = B(0x3E4CCCCDu) - s;                                            // 0.2
    if (kZero > life) {
        life = 0.0f;
    }
    fx::ParticleMult mult = Mult(0x3F666666u, 0x3F666666u, 0x3F800000u, std::bit_cast<std::uint32_t>(alpha),
                                 0x3E4CCCCDu, 0x3F800000u, std::bit_cast<std::uint32_t>(life));
    const float brightness = car.contactSurfaceBrightness;
    const auto emit = [&](const Vector3& at, bool submerged) {
        StaticSystem system = StaticSystem::SmokeII3Expand;
        if (submerged) {
            mult.colour[3] = alpha * kHalf;
            mult.size = B(0x3F19999Au);                                         // 0.6
            system = StaticSystem::Bubble;
        }
        Add(world, system, at, velocity, 0.0f, mult, brightness, kLightMult);
    };
    for (int i = 0; i < 2; ++i) {
        emit(first, firstSubmerged);
        if (twin) {
            emit(second, secondSubmerged);
        }
        if (car.gasPedal > kHalf && car.currentGear < 3) {
            if ((world.rand() & 1) != 0) {
                emit(first, firstSubmerged);
            } else if (twin) {
                emit(second, secondSubmerged);
            }
        }
    }
}

void AddDamagedVehicleParticles(Vehicle& v, World& world) {
    const VehiclePhysicsState& car = v.physics;
    if (v.model.subClass == 4) {                                                // a plane
        return;
    }
    const float health = car.health;
    if (!(health < B(0x44228000u)) || health < B(0x437A0000u) ||               // 650, 250
        (car.physicalFlags & VehiclePhysicalFlag::kSubmergedInWater) != 0) {
        if (v.state.overheatSystem >= 0) {
            if (world.kill) {
                world.kill(v.state.overheatSystem);
            }
            v.state.overheatSystem = -1;
        }
        return;
    }
    if (v.state.overheatSystem < 0 && v.state.hasClump && world.createSystem) {
        const bool electric = car.handling.transmission.engineType == 'E';
        v.state.overheatSystem = world.createSystem(electric ? "overheat_car_electric" : "overheat_car", v.model.engine);
        if (v.state.overheatSystem >= 0 && world.play) {
            world.play(v.state.overheatSystem);
        }
    }
    if (v.state.overheatSystem >= 0) {
        // 1 - (health - 250) * 0.0025 (0x86C340); gta-reversed divides by 400.
        if (world.setConstTime) {
            world.setConstTime(v.state.overheatSystem, true, kOne - (health - B(0x437A0000u)) * B(0x3B23D70Au));
        }
        if (world.setVelAdd) {
            world.setVelAdd(v.state.overheatSystem, Scale(car.moveSpeed, B(0x42480000u))); // 50
        }
    }
}

void AutomobilePreRenderParticles(Vehicle& v, World& world) {
    VehiclePhysicsState& car = v.physics;
    const Vector3& forward = car.matrix.forward;
    const Vector3& speed = car.moveSpeed;
    // The forward speed in km/h: / (0.2777778 / 50) (0xC1BFF0, set at start-up).
    const float kmh = ((speed.z * forward.z + speed.y * forward.y) + speed.x * forward.x) / B(0x3BB60B6Au);
    const float speedMagnitude = Magnitude(speed);
    const auto model = static_cast<std::int16_t>(car.modelId);
    if (model != -2 && model != 539 && model != 441) {                          // MODEL_VORTEX, MODEL_RCBANDIT
        if (car.status == 2) {
            // STATUS_SIMPLE: the wheel points come from the wheel frames (0x6AAE48).
            world.unported |= Unported::kSimpleWheels;
        }
        if (car.status <= 3) {
            const bool rearSkidding = car.wheelStates[1] == 2 || car.wheelStates[3] == 2;
            for (int i = 0; i < 4; ++i) {
                const auto w = static_cast<std::size_t>(i);
                std::uint32_t flags = ((i == 0 || i == 2) && !rearSkidding) ? 4u : 0u;
                if (v.state.wheelBloody[w]) {
                    flags += 1;
                }
                if (car.wheelSkidmarkMuddy[w]) {
                    flags += 2;
                }
                AddSingleWheelParticles(v, car.wheelStates[w], car.wheelStatus[w], car.wheelsSuspensionCompressionPrev[w],
                                        speedMagnitude, car.wheelColPoint[w], car.wheelColPoint[w].point, i,
                                        car.wheelSkidmarkType[w], v.state.wheelBloody[w], flags, world);
            }
        }
    }
    if (v.model.middleWheels) {
        // The middle wheels of a six-wheeler (0x6AB154): the rear wheels' points two metres
        // forward, as wheels 5 and 6.
        for (int k = 0; k < 2; ++k) {
            const std::size_t w = k == 0 ? 1 : 3;
            std::uint32_t flags = v.state.wheelBloody[w] ? 1u : 0u;
            if (car.wheelSkidmarkMuddy[w]) {
                flags += 2;
            }
            const Vector3& p = car.wheelColPoint[w].point;
            const Vector3 at{forward.x + forward.x + p.x, forward.y + forward.y + p.y, forward.z + forward.z + p.z};
            AddSingleWheelParticles(v, car.wheelStates[w], car.wheelStatus[w], car.wheelsSuspensionCompressionPrev[w],
                                    speedMagnitude, car.wheelColPoint[w], at, k == 0 ? 5 : 6, car.wheelSkidmarkType[w],
                                    v.state.wheelBloody[w], flags, world);
        }
    }
    if (!world.camNoRain && !world.playerNoRain && std::fabs(kmh) < B(0x41A00000u) && // 20
        world.rain > B(0x3CA3D70Au) && world.area == 0) {                       // 0.02
        AddWaterSplashParticles(v, world);
    }
    if ((car.vehicleFlags & VehicleFlag::kEngineOn) != 0 && (car.handling.modelFlags & 0x1000u) == 0 &&
        kmh < B(0x43020000u) && (car.vehicleFlags & VehicleFlag::kIsDrowning) == 0 && // 130
        (car.vehicleLowerFlags & 0x800000u) == 0) {                             // bDisableParticles
        AddExhaustParticles(v, world);
    }
    AddDamagedVehicleParticles(v, world);
}

void AddWaterSplashParticles(Vehicle& v, World& world) {
    const VehiclePhysicsState& car = v.physics;
    // Camera minus the vehicle, (dx² + dy²) + dz², against the double 100 (0x871FC8); a NaN goes on.
    const float d2 = DistanceSquaredXyz(world.camera, car.matrix.position);
    if (d2 > B(0x42C80000u)) {
        return;
    }
    const ColModel& col = car.collision;                                        // GetColModel()->m_pColData
    // m_nNumTriangles is read as a short (movsx).
    const std::int32_t triangles = static_cast<std::int16_t>(static_cast<std::uint16_t>(col.triangles.size()));
    // Per triangle 1 - ftol(Rain * -2.0) (0x858B18) drops: 1 while the rain is below 0.5.
    const fx::ParticleMult mult = Mult(0x3F800000u, 0x3F800000u, 0x3F800000u, 0x3EB33333u, 0x3CA3D70Au, 0u, 0x3CF5C28Fu);
    for (std::int32_t i = 0; i < triangles; ++i) {
        const ColTriangle& t = col.triangles[static_cast<std::size_t>(i)];
        // CCollisionData::GetTrianglePoint (0x40F5E0), then the matrix (0x59C890).
        const Vector3 a = TransformPoint(car.matrix, col.Vertex(t.a));
        const Vector3 b = TransformPoint(car.matrix, col.Vertex(t.b));
        const Vector3 c = TransformPoint(car.matrix, col.Vertex(t.c));
        const Vector3 ab = Sub(b, a);
        const Vector3 bc = Sub(c, b);
        const std::int32_t drops = 1 - Ftol(world.rain * B(0xC0000000u));
        for (std::int32_t k = 0; k < drops; ++k) {
            const float u = RandUnit(world);
            const float w = RandUnit(world) * u;
            // (ab * u + a) + bc * w, each product rounded (0x6DE14F..0x6DE213).
            const Vector3 position{(ab.x * u + a.x) + bc.x * w, (ab.y * u + a.y) + bc.y * w,
                                   (ab.z * u + a.z) + bc.z * w};
            Add(world, StaticSystem::Splash, position, Vector3{}, kZero, mult, B(0x3F99999Au), kLightMult); // 1.2
        }
    }
}

namespace {

// The wheel loop CBike::PreRender (0x6BD1E2..0x6BD39B) and CBmx::PreRender (0x6C0962..0x6C0B10)
// share, while the status is 0..3: per wheel the suspension line that touches (front 0 or 1,
// rear 3 or 2) at its contact point, shifted along the right axis by sin(lean) * the bounding
// box's min z * 0.8 (0x858C98). Only the "no skid smoke" flag (4) differs: CBike gives it to the
// front wheel while the rear one does not skid (wheelStates[1] != 2, 0x6BD1FC); CBmx gives it to
// the front wheel always and to the rear one while the rear wheel is fixed (wheelStates[1] == 3,
// 0x6C0A06), so a BMX's skidding front wheel never marks the road.
void TwoWheelParticles(Vehicle& v, World& world, bool bmx) {
    const VehiclePhysicsState& bike = v.physics;
    if (bike.status <= 3) {
        const bool rearSkidding = bike.wheelStates[1] == 2;
        const bool rearFixed = bike.wheelStates[1] == 3;
        const float speed = Magnitude(bike.moveSpeed);
        for (int wheel = 0; wheel < 2; ++wheel) {
            const auto w = static_cast<std::size_t>(wheel);
            int line = 0;
            if (wheel == 0) {
                if (!(bike.wheelsSuspensionCompression[0] < kOne) && bike.wheelsSuspensionCompression[1] < kOne) {
                    line = 1;
                }
            } else {
                line = 3;
                if (!(bike.wheelsSuspensionCompression[3] < kOne) && bike.wheelsSuspensionCompression[2] < kOne) {
                    line = 2;
                }
            }
            std::uint32_t flags = 0u;
            if (bmx ? (wheel == 0 || rearFixed) : (wheel == 0 && !rearSkidding)) {
                flags = 4u;
            }
            if (v.state.wheelBloody[w]) {
                flags += 1;
            }
            if (bike.wheelSkidmarkMuddy[w]) {
                flags += 2;
            }
            // fsin stays unrounded on the x87 stack; the product with min z rounds.
            const float side = static_cast<float>(std::sin(static_cast<double>(bike.bike.leanAngle)) *
                                                  static_cast<double>(bike.collision.boxMin.z)) * B(0x3F4CCCCDu);
            const ColPoint& cp = bike.wheelColPoint[static_cast<std::size_t>(line)];
            const Vector3& r = bike.matrix.right;
            const Vector3 position{side * r.x + cp.point.x, side * r.y + cp.point.y, side * r.z + cp.point.z};
            AddSingleWheelParticles(v, bike.wheelStates[w], bike.wheelStatus[w],
                                    bike.wheelsSuspensionCompression[static_cast<std::size_t>(line)], speed, cp, position,
                                    wheel, bike.wheelSkidmarkType[w], v.state.wheelBloody[w], flags, world);
        }
    }
}

} // namespace

void BikeWheelParticles(Vehicle& v, World& world) {
    TwoWheelParticles(v, world, false);
}

void BmxWheelParticles(Vehicle& v, World& world) {
    TwoWheelParticles(v, world, true);
}

void BikePreRenderParticles(Vehicle& v, World& world) {
    BikeWheelParticles(v, world);
    const VehiclePhysicsState& bike = v.physics;
    const Vector3& forward = bike.matrix.forward;
    const Vector3& speed = bike.moveSpeed;
    // / (0.2777778 / 50) (0xC1C81C, the same start-up value as the automobile's).
    const float kmh = ((forward.z * speed.z + forward.y * speed.y) + forward.x * speed.x) / B(0x3BB60B6Au);
    if ((bike.vehicleFlags & VehicleFlag::kEngineOn) != 0 && (bike.handling.modelFlags & 0x1000u) == 0 &&
        kmh < B(0x43020000u) && (bike.vehicleFlags & VehicleFlag::kIsDrowning) == 0) {
        AddExhaustParticles(v, world);
    }
    AddDamagedVehicleParticles(v, world);
}

} // namespace sa::vehfx
