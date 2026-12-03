#include "CarDamage.h"

#include "ObjectPhysicsInternal.h"
#include "VehiclePhysicsInternal.h"

#include <bit>
#include <cmath>

// Ported from the gta_sa.exe 1.0 US disassembly; gta-reversed served as the map of names. The
// x87 runs at precision control 24, so plain float arithmetic follows it; fsin / fcos results
// that stay on the stack keep binary64 precision (as Unicorn evaluates them).
namespace sa {
namespace {

using vehphys::Add24;
using vehphys::DotYZX;
using vehphys::DotZYX;
using vehphys::Mul24;
using Kind = CarDamageEvent::Kind;

constexpr float kRandToFloat = 3.0518509e-05f; // 0x858C7C (0x38000100): 1 / 32767

void Emit(CarDamageEvents& events, Kind kind, std::int32_t a = 0, std::int32_t b = 0, float f = 0.0f,
          const Vector3& v = {}, const Vector3& w = {}) {
    events.list.push_back({kind, a, b, f, v, w});
}

std::int32_t Rand(const CarDamageWorld& world) { return world.rand ? world.rand() : 0; }

// fild of rand() times 1 / 32767, stored as a float.
float RandUnit(const CarDamageWorld& world) {
    return static_cast<float>(static_cast<double>(Rand(world)) * static_cast<double>(kRandToFloat));
}

// CGeneral::GetRandomNumberInRange(float, float) (0x41BD90).
float RandRange(const CarDamageWorld& world, float a, float b) {
    const float r = RandUnit(world);
    return (b - a) * r + a;
}

// CGeneral::GetRandomNumberInRange(int, int) (0x407180).
std::int32_t RandRangeInt(const CarDamageWorld& world, std::int32_t a, std::int32_t b) {
    const float r = static_cast<float>(Rand(world) & 0xFFFF) * 3.0517578125e-05f; // 0x858B14: 1 / 32768
    return static_cast<std::int32_t>(r * static_cast<float>(b - a)) + a;
}

Vector3 Times(const Vector3& v, float f) { return {v.x * f, v.y * f, v.z * f}; }

// SpawnFlyingComponent, then the event its caller is reported by (v and w: the blown bonnet's
// launch speed and turn force).
std::int32_t SpawnAndEmit(const VehiclePhysicsState& car, const CarDamageState& d, std::int32_t node,
                          std::uint32_t type, const CarDamageWorld& world, CarDamageEvents& events) {
    const std::int32_t index = SpawnFlyingComponent(car, d, node, type, world, events);
    Emit(events, Kind::FlyingComponent, node, static_cast<std::int32_t>(type));
    events.list.back().object = index;
    return index;
}


bool CanDoorsBeDamaged(const CarDamageState& d) { return d.doorLock == 0 || d.doorLock == 1 || d.doorLock == 7; }

bool Damageable(const CarDamageState& d, std::int32_t node) {
    return d.nodes[static_cast<std::size_t>(node)].damageable;
}
bool Present(const CarDamageState& d, std::int32_t node) {
    return node >= 0 && node < CarNode::kCount && d.nodes[static_cast<std::size_t>(node)].present;
}

CarDamager Entity(const CarDamageWorld& world, std::int32_t id) {
    if (id == -1 || !world.entity) {
        return {};
    }
    CarDamager e = world.entity(id);
    e.id = id;
    return e;
}

// CBouncingPanel::SetPanel (0x6F4920).
void SetPanel(CarBouncingPanel& p, std::int32_t node, std::int16_t axis, float limit) {
    p.frameId = static_cast<std::int16_t>(node);
    p.axis = axis;
    p.angleLimit = limit;
    p.rotation = {};
    p.position = {};
}

// The loop of SetBumperDamage / SetPanelDamage over the bouncing panels: 1 a free panel (index
// in slot), 2 the node already has one, 0 none free. The exe walks four entries of a three
// entry array; the fourth is the start of the next member and is taken as occupied here.
int FindPanel(const CarDamageState& d, std::int32_t node, std::size_t& slot) {
    for (std::size_t i = 0; i < d.panels.size(); ++i) {
        if (d.panels[i].frameId == -1) {
            slot = i;
            return 1;
        }
        if (d.panels[i].frameId == node) {
            return 2;
        }
    }
    return 0;
}

}

void DamageManager::ResetDamageStatus() {
    engineStatus = 0;
    wheelStatus = {};
    doorStatus = {};
    lights = 0;
    panels = 0;
}

void DamageManager::SetEngineStatus(std::uint32_t status) {
    engineStatus = static_cast<std::uint8_t>(status > 250 ? 250 : status);
}

std::uint32_t DamageManager::GetDoorStatus(std::int32_t door) const {
    return door >= 0 && door < 6 ? doorStatus[static_cast<std::size_t>(door)] : 4u;
}

void DamageManager::SetDoorStatus(std::int32_t door, std::uint32_t status) {
    if (door >= 0 && door < 6) {
        doorStatus[static_cast<std::size_t>(door)] = static_cast<std::uint8_t>(status);
    }
}

std::uint32_t DamageManager::GetPanelStatus(std::int32_t panel) const {
    return (panels >> ((4 * panel) & 31)) & 0xFu;
}

void DamageManager::SetPanelStatus(std::int32_t panel, std::uint32_t status) {
    const int shift = (4 * panel) & 31;
    panels = (status << shift) | (panels & ~(0xFu << shift));
}

std::uint32_t DamageManager::GetLightStatus(std::int32_t light) const {
    return (lights >> ((2 * light) & 31)) & 3u;
}

void DamageManager::SetLightStatus(std::int32_t light, std::uint32_t status) {
    const int shift = (2 * light) & 31;
    lights = (status << shift) | (lights & ~(3u << shift));
}

bool DamageManager::ProgressWheelDamage(std::int32_t wheel) {
    auto& status = wheelStatus[static_cast<std::size_t>(wheel)];
    if (status == 2) {
        return false;
    }
    ++status;
    return true;
}

bool DamageManager::ProgressPanelDamage(std::int32_t panel, const std::function<std::int32_t()>& rand) {
    const std::uint32_t status = GetPanelStatus(panel);
    if (status == 2) {
        const std::int32_t r = rand ? rand() : 0;
        if ((r & (panel == CarPanelId::kWindscreen ? 1 : 7)) != 0) {
            return false;
        }
    } else if (status == 3) {
        return false;
    }
    SetPanelStatus(panel, (status + 1) & 0xFFu);
    return true;
}

void DamageManager::WreckCompletely(bool keepWheels, const std::function<std::int32_t()>& rand) {
    const auto next = [&] { return rand ? rand() : 0; };
    if (!keepWheels) {
        // (rand() & 0xFFFF) * 2^-15 * -3, truncated: the wheel that comes off.
        const float scaled = static_cast<float>(next() & 0xFFFF) * 3.0517578125e-05f * -3.0f;
        const auto wheel = static_cast<std::size_t>(-static_cast<std::int32_t>(scaled));
        wheelStatus[wheel & 3] = 2;
    }
    doorStatus = {4, 4, 4, 4, 4, 4};
    for (int i = 0; i < 3; ++i) {
        for (const std::int32_t panel : {CarPanelId::kFrontBumper, CarPanelId::kRearBumper}) {
            const std::uint32_t status = GetPanelStatus(panel);
            if (status == 2) {
                if ((next() & 7) != 0) {
                    continue;
                }
            } else if (status == 3) {
                continue;
            }
            SetPanelStatus(panel, (status + 1) & 0xFFu);
        }
    }
    lights = 0;
    panels = 0;
    engineStatus = 250;
}

bool DamageManager::GetComponentGroup(std::int32_t component, std::int32_t& group, std::uint8_t& index) {
    index = 0xFE;
    if (component >= 11) {
        group = component >= 16 ? 0 : 5;
        index = static_cast<std::uint8_t>(component - 11);
        return true;
    }
    if (component == 5) {
        group = 3;
        index = 0;
        return true;
    }
    if (component > 5) {
        group = component == 6 ? 4 : 2;
        index = static_cast<std::uint8_t>(component - 5);
        return true;
    }
    if (component >= 1) {
        group = 1;
        index = static_cast<std::uint8_t>(component - 1);
        return true;
    }
    if (component >= 0) {
        group = 6;
        index = 0;
        return true;
    }
    return false;
}

std::int32_t DamageManager::GetCarNodeIndexFromPanel(std::int32_t panel) {
    switch (panel) {
    case CarPanelId::kFrontLeft: return CarNode::kWingLF;
    case CarPanelId::kFrontRight: return CarNode::kWingRF;
    case CarPanelId::kWindscreen: return CarNode::kWindscreen;
    case CarPanelId::kFrontBumper: return CarNode::kBumpFront;
    case CarPanelId::kRearBumper: return CarNode::kBumpRear;
    default: return -1;
    }
}

std::int32_t DamageManager::GetCarNodeIndexFromDoor(std::int32_t door) {
    switch (door) {
    case CarDoorId::kBonnet: return CarNode::kBonnet;
    case CarDoorId::kBoot: return CarNode::kBoot;
    case CarDoorId::kLeftFront: return CarNode::kDoorLF;
    case CarDoorId::kRightFront: return CarNode::kDoorRF;
    case CarDoorId::kLeftRear: return CarNode::kDoorLR;
    case CarDoorId::kRightRear: return CarNode::kDoorRR;
    default: return -1;
    }
}

void CarDoor::Open(float ratio) {
    prevAngle = angle;
    if (ratio < 1.0f) {
        angle = ratio * openAngle;
        if (angle == 0.0f) {
            angVel = 0.0f;
        }
        return;
    }
    angle = openAngle;
    if ((dirn & 0x80) == 0) {
        state = 1;
    }
}

float CarDoor::GetAngleOpenRatio() const { return openAngle != 0.0f ? angle / openAngle : 0.0f; }

bool CarDoor::IsClosed() const { return closedAngle == angle; }

bool CarDoor::IsFullyOpen() const { return std::fabs(openAngle) - 0.5f <= std::fabs(angle); }

void SetFrameRotation(Matrix& frame, float x, float y, float z) {
    const Vector3 position = frame.position;
    const double cx = std::cos(static_cast<double>(x)), sx = std::sin(static_cast<double>(x));
    const double cy = static_cast<float>(std::cos(static_cast<double>(y))), sy = std::sin(static_cast<double>(y));
    const double cz = std::cos(static_cast<double>(z)), szStack = std::sin(static_cast<double>(z));
    const double sz = static_cast<float>(szStack);
    const double p = Mul24(szStack, sx);
    const double q = static_cast<float>(Mul24(cz, sx));
    frame.right.x = static_cast<float>(Add24(Mul24(cz, cy), -Mul24(p, sy)));
    frame.right.y = static_cast<float>(Add24(Mul24(q, sy), Mul24(sz, cy)));
    frame.right.z = static_cast<float>(-Mul24(sy, cx));
    frame.forward.x = static_cast<float>(-Mul24(sz, cx));
    frame.forward.y = static_cast<float>(Mul24(cz, cx));
    frame.forward.z = static_cast<float>(sx);
    frame.up.x = static_cast<float>(Add24(Mul24(cz, sy), Mul24(p, cy)));
    frame.up.y = static_cast<float>(Add24(Mul24(sz, sy), -Mul24(q, cy)));
    frame.up.z = static_cast<float>(Mul24(cy, cx));
    // The position the caller saved is added to SetRotate's zero.
    frame.position = {0.0f + position.x, 0.0f + position.y, 0.0f + position.z};
}

void InitCarDamage(VehiclePhysicsState& car, CarDamageState& d) {
    car.vehicleFlags |= 0x200000u;             // bCanBeDamaged (0x6D5FBC)
    car.autoFlags |= 0x30;                     // bCanBeVisiblyDamaged and bit 5 (0x6B0B68)
    d.manager.ResetDamageStatus();
    d.manager.wheelDamageEffect = 0.5f;
    d.doors = {};
    for (auto& panel : d.panels) {
        panel = {};
    }
    d.burnTimer = 0.0f;
    d.doorLock = 1;
    const std::uint32_t model = car.handling.modelFlags;
    const float halfPi = std::bit_cast<float>(0x3FC90FDBu), wide = std::bit_cast<float>(0x3FA0D97Cu);
    const float narrow = std::bit_cast<float>(0x3F71463Bu);
    const bool bus = (car.vehicleFlags & 0x200u) != 0, van = (car.vehicleFlags & 0x100u) != 0;
    auto& lf = d.doors[CarDoorId::kLeftFront];
    auto& rf = d.doors[CarDoorId::kRightFront];
    lf.axis = rf.axis = 2;
    lf.dirn = rf.dirn = 0x14;
    lf.openAngle = bus ? -halfPi : -wide;
    rf.openAngle = bus ? halfPi : wide;
    auto& lr = d.doors[CarDoorId::kLeftRear];
    auto& rr = d.doors[CarDoorId::kRightRear];
    lr.axis = rr.axis = 2;
    lr.openAngle = van ? -halfPi : -wide;
    rr.openAngle = van ? halfPi : wide;
    lr.dirn = van ? 0x10 : 0x14;
    rr.dirn = van ? 0x13 : 0x14;
    auto& bonnet = d.doors[CarDoorId::kBonnet];
    bonnet.openAngle = (model & 0x10u) != 0 ? -narrow : narrow;
    bonnet.dirn = (model & 0x10u) != 0 ? 0x24 : 0x21;
    auto& boot = d.doors[CarDoorId::kBoot];
    if ((model & 0x20u) != 0) {
        boot.openAngle = -wide;
        boot.dirn = 0x15;
    } else if ((model & 0x40u) != 0) {
        boot.openAngle = halfPi;
        boot.dirn = 0x12;
    } else {
        boot.openAngle = -narrow;
        boot.dirn = 0x14;
    }
}

bool ProgressDoorDamage(CarDamageState& d, std::int32_t door, const CarDamageWorld& world) {
    if (door < 0 || door >= 6) {
        return false;
    }
    std::uint32_t status = d.manager.doorStatus[static_cast<std::size_t>(door)];
    switch (status) {
    case 0:
    case 1:
        d.doors[static_cast<std::size_t>(door)].Open(0.0f);
        status = 2;
        break;
    case 2:
        status = 3;
        break;
    case 3:
        if ((Rand(world) & 7) != 0) {
            return false;
        }
        status = 4;
        break;
    case 4:
        return false;
    default:
        break;
    }
    d.manager.SetDoorStatus(door, status);
    return true;
}

void SetBumperDamage(VehiclePhysicsState& car, CarDamageState& d, std::int32_t panel, bool withoutEffect,
                     const CarDamageWorld& world, CarDamageEvents& events) {
    const std::uint32_t status = d.manager.GetPanelStatus(panel);
    const std::int32_t node = DamageManager::GetCarNodeIndexFromPanel(panel);
    if (!Present(d, node) || !Damageable(d, node)) {
        return;
    }
    if (status == 2) {
        if ((car.handling.modelFlags & 0x10000000u) != 0) {
            return;
        }
        std::size_t slot = 0;
        if (FindPanel(d, node, slot) == 1) {
            const float limit = RandUnit(world) * -0.3f - 0.2f;
            SetPanel(d.panels[slot], node, 0, limit);
        }
    } else if (status == 1) {
        Emit(events, Kind::ComponentVisibility, node, 2);
    } else if (status == 3) {
        if (!withoutEffect) {
            SpawnAndEmit(car, d, node, 0, world, events);
        }
        Emit(events, Kind::ComponentVisibility, node, 0);
    }
}

void SetPanelDamage(VehiclePhysicsState& car, CarDamageState& d, std::int32_t panel, bool createWindowGlass,
                    const CarDamageWorld& world, CarDamageEvents& events) {
    const std::uint32_t status = d.manager.GetPanelStatus(panel);
    const std::int32_t node = DamageManager::GetCarNodeIndexFromPanel(panel);
    if (!Present(d, node) || !Damageable(d, node)) {
        return;
    }
    if (status == 2) {
        if ((car.handling.modelFlags & 0x10000000u) != 0) {
            return;
        }
        std::size_t slot = 0;
        if (FindPanel(d, node, slot) == 1 && node != CarNode::kWindscreen && node != CarNode::kWingLF &&
            node != CarNode::kWingRF) {
            const float limit = RandRange(world, -0.2f, -0.5f);
            SetPanel(d.panels[slot], node, 1, limit);
        }
        Emit(events, Kind::ComponentVisibility, node, 2);
    } else if (status == 1) {
        if (panel == CarPanelId::kWindscreen) {
            Emit(events, Kind::Audio, 0x5B);
        }
        Emit(events, Kind::ComponentVisibility, node, 2);
    } else if (status == 3) {
        if (!createWindowGlass) {
            SpawnAndEmit(car, d, node, 5, world, events);
        } else if (panel == CarPanelId::kWindscreen) {
            Emit(events, Kind::WindscreenShatter);
        }
        Emit(events, Kind::ComponentVisibility, node, 0);
    }
}

void SetDoorDamage(VehiclePhysicsState& car, CarDamageState& d, std::int32_t doorId, bool withoutEffect,
                   const CarDamageWorld& world, CarDamageEvents& events) {
    std::uint32_t status = d.manager.GetDoorStatus(doorId);
    const std::int32_t node = DamageManager::GetCarNodeIndexFromDoor(doorId);
    if (!Present(d, node)) {
        return;
    }
    auto& door = d.doors[static_cast<std::size_t>(doorId)];
    bool bootBlock = doorId == CarDoorId::kBoot;
    if (!CanDoorsBeDamaged(d) && status > 2 && doorId != CarDoorId::kBonnet && doorId != CarDoorId::kBoot) {
        door.Open(0.0f);
        d.manager.SetDoorStatus(doorId, 2);
        return;
    }
    if (bootBlock && (car.handling.modelFlags & 0x80u) != 0) {
        if (status == 1) {
            status = Damageable(d, node) ? 2 : 4;
        } else if (status == 3) {
            status = 4;
        }
        d.manager.SetDoorStatus(CarDoorId::kBoot, status);
    }
    if (status == 2) {
        if (Damageable(d, node)) {
            Emit(events, Kind::ComponentVisibility, node, 2);
        }
        if (door.prevAngle != 0.0f) {
            door.angle = 0.0f;
            door.prevAngle = 0.0f;
            door.angVel = 0.0f;
            SetFrameRotation(d.nodes[static_cast<std::size_t>(node)].frame, 0.0f, 0.0f, 0.0f);
            Emit(events, Kind::Audio, doorId + 0x54);
        }
    } else if (status == 4) {
        if (!withoutEffect) {
            if (doorId == CarDoorId::kBonnet) {
                SpawnAndEmit(car, d, node, 3, world, events);
                Emit(events, Kind::AudioEntity, 0x5D);
            } else {
                SpawnAndEmit(car, d, node, doorId == CarDoorId::kBoot ? 4 : 2, world, events);
            }
        }
        Emit(events, Kind::ComponentVisibility, node, 0);
    } else if (status == 1 || status == 3) {
        Emit(events, Kind::FrameDontCull, node, 0x400);
        if (doorId == CarDoorId::kBonnet) {
            d.doors[CarDoorId::kBonnet].angVel = 0.2f;
        }
    }
}

bool ApplyComponentDamage(VehiclePhysicsState& car, CarDamageState& d, std::int32_t component, float intensity,
                          const CarDamageWorld& world, CarDamageEvents& events) {
    if ((car.autoFlags & 0x10) == 0) {
        return false;
    }
    static constexpr float kGroupMultiplier[] = {2.5f, 1.25f, 3.2f, 1.4f, 2.5f, 2.8f, 0.5f, 1.2f, 0.87f, 0.2f}; // 0x8D32A0
    std::int32_t group = 6;
    std::uint8_t index = 0;
    DamageManager::GetComponentGroup(component, group, index);
    float scaled = intensity * kGroupMultiplier[group];
    if (component == CarComponent::kWindscreen) {
        scaled = scaled * 0.6f;
    }
    if (!(scaled > 150.0f)) {
        return false;
    }
    switch (group) {
    case 0:
        if (d.manager.ProgressPanelDamage(index, world.rand)) {
            SetBumperDamage(car, d, index, false, world, events);
        }
        break;
    case 1:
        d.manager.ProgressWheelDamage(index);
        break;
    case 2:
    case 3:
    case 4:
        if (ProgressDoorDamage(d, index, world)) {
            SetDoorDamage(car, d, index, false, world, events);
        }
        break;
    case 5:
        d.manager.SetLightStatus(index, 1);
        if (d.manager.ProgressPanelDamage(index, world.rand)) {
            SetPanelDamage(car, d, index, false, world, events);
        }
        break;
    default:
        break;
    }
    return true;
}

namespace {

// velocity - (oldTurnSpeed x offset + oldMoveSpeed): what the door's hinge gained this frame.
Vector3 HingeAcceleration(const VehiclePhysicsState& car, const Vector3& oldMoveSpeed, const Vector3& oldTurnSpeed,
                          const Vector3& offset, Vector3* oldSpeed = nullptr) {
    const Vector3 speed = vehphys::GetSpeed(car, offset);
    const Vector3 cross = vehphys::CrossProduct(oldTurnSpeed, offset);
    const Vector3 old{cross.x + oldMoveSpeed.x, cross.y + oldMoveSpeed.y, cross.z + oldMoveSpeed.z};
    if (oldSpeed != nullptr) {
        *oldSpeed = old;
    }
    return {speed.x - old.x, speed.y - old.y, speed.z - old.z};
}

// CBouncingPanel::ProcessPanel's limit of the rate change (0x8D395C, 0.1), with the x87
// comparisons of 0x6F4AAC: a NaN passes through.
float ClampBounce(float v) {
    const float limit = 0.1f;
    if (v > limit) {
        return limit;
    }
    return v < -limit ? -limit : v;
}

// fild of the time (an unsigned int: 2^32 added below zero), fadd of a float, _ftol (0x821B40),
// as SpawnFlyingComponent sets the removal time 10 and 4 seconds ahead (0x6A884D, 0x6A887C).
std::uint32_t FloatTimeAhead(std::uint32_t now, float ahead) {
    double t = static_cast<double>(static_cast<std::int32_t>(now));
    if (static_cast<std::int32_t>(now) < 0) {
        t = pedphys::Round24(t + 4294967296.0);
    }
    t = pedphys::Round24(t + static_cast<double>(ahead));
    return static_cast<std::uint32_t>(static_cast<std::int64_t>(t));
}

objphys::Body FlyingBody(FlyingComponent& f) {
    objphys::Body b;
    b.object = &f.object;
    b.m = &f.matrix;
    b.move = &f.object.moveSpeed;
    b.turn = &f.object.turnSpeed;
    b.frictionMove = &f.object.frictionMoveSpeed;
    b.frictionTurn = &f.object.frictionTurnSpeed;
    b.mass = &f.object.mass;
    b.turnMass = &f.object.turnMass;
    b.elasticity = &f.object.elasticity;
    b.entityFlags = &f.object.entityFlags;
    b.physicalFlags = &f.object.physicalFlags;
    b.centreOfMass = f.object.centreOfMass;
    return b;
}

}

std::int32_t SpawnFlyingComponent(const VehiclePhysicsState& car, const CarDamageState& d, std::int32_t node,
                                  std::uint32_t type, const CarDamageWorld& world, CarDamageEvents& events) {
    // 0x6A8598: CObject::nNoTempObjects below 150, a frame with an atomic, a CObject from the pool.
    if (world.tempObjects == nullptr || *world.tempObjects >= 150 || !Present(d, node)) {
        return -1;
    }
    Matrix ltm;
    if (!world.componentFrame || !world.componentFrame(node, ltm)) {
        return -1;
    }
    FlyingComponent f;
    f.node = node;
    f.type = type;
    // CObject::CObject (0x5A1D10): CPhysical's defaults and CObject::Init for model -1.
    PedPhysicsObject& o = f.object;
    o.objectType = 0;
    o.objectFlags = 0x40000;
    // 0x6A876E..0x6A87A3: the cloned atomic on a new frame with the component's LTM, and
    // AttachToRwObject takes the entity's matrix from it.
    f.matrix = ltm;
    std::int32_t model = 0x178;
    if (node == CarNode::kWindscreen) {
        model = 0x179;
    } else {
        switch (type) {
        case 0: {
            model = 0x177;
            // The centre of mass on the part's side: -(LTM.pos - pos) . right (0x6A86E2).
            const Vector3 diff = vehphys::Sub(ltm.position, car.matrix.position);
            o.centreOfMass = {-DotZYX(diff, car.matrix.right), 0.0f, 0.0f};
            break;
        }
        case 1: model = 0x17B; break;
        case 2:
            model = 0x176;
            o.centreOfMass = {0.0f, -0.5f, 0.0f};
            f.drawLast = true;                 // entity flags |= 0x4000
            break;
        case 3:
            model = 0x179;
            o.centreOfMass = {0.0f, std::bit_cast<float>(0x3ECCCCCDu), 0.0f};
            break;
        case 4:
            model = 0x17A;
            o.centreOfMass = {0.0f, std::bit_cast<float>(0xBE99999Au), 0.0f};
            break;
        default: break;
        }
    }
    o.modelId = model;
    o.entityFlags |= 0x80000u;                 // bDontStream
    if (f.drawLast) {
        o.entityFlags |= 0x4000u;
    }
    o.mass = 10.0f;
    o.turnMass = 25.0f;
    o.airResistance = std::bit_cast<float>(0x3F7851ECu); // 0.97
    o.elasticity = std::bit_cast<float>(0x3DCCCCCDu);    // 0.1
    o.buoyancy = std::bit_cast<float>(0x3DDA740Fu);      // 0.106666
    o.objectType = 3;                          // OBJECT_TEMPORARY
    objphys::ObjectSetIsStatic(o, f.matrix, false);
    o.objectFlags = (o.objectFlags & ~1u) | 0x80u; // not bIsPickup, bChangesVehColor
    const auto count = static_cast<std::uint16_t>(*world.tempObjects + 1);
    *world.tempObjects = count;
    if (count > 20) {
        f.removalTime = FloatTimeAhead(world.timeInMilliseconds, 4000.0f);
    } else if (count > 10) {
        f.removalTime = FloatTimeAhead(world.timeInMilliseconds, 10000.0f);
    } else {
        f.removalTime = world.timeInMilliseconds + 20000u;
    }
    // 0x6A88B6: the vehicle's speed, the vertical part by the kind of part.
    const bool lid = type == 3 || type == 4 || node == CarNode::kWindscreen;
    o.moveSpeed = car.moveSpeed;
    if (o.moveSpeed.z > 0.0f) {
        o.moveSpeed.z = o.moveSpeed.z * 1.5f;
    } else if (car.matrix.up.z > 0.0f && lid) {
        o.moveSpeed.z = std::bit_cast<float>(0x3D23D70Au) - o.moveSpeed.z * 1.5f; // 0.04
    } else {
        o.moveSpeed.z = o.moveSpeed.z * 0.25f;
    }
    o.moveSpeed.x = o.moveSpeed.x * 0.75f;
    o.moveSpeed.y = o.moveSpeed.y * 0.75f;
    o.turnSpeed = {car.turnSpeed.x + car.turnSpeed.x, car.turnSpeed.y + car.turnSpeed.y,
                   car.turnSpeed.z + car.turnSpeed.z};
    Vector3 dir = vehphys::Sub(f.matrix.position, car.matrix.position);
    vehphys::Normalise(dir);
    if (lid) {
        dir = vehphys::Add(dir, car.matrix.up);
        if (car.matrix.up.z > 0.0f) {
            const float flat = std::sqrt(car.moveSpeed.x * car.moveSpeed.x + car.moveSpeed.y * car.moveSpeed.y);
            f.matrix.position = vehphys::Add(f.matrix.position, Times(car.matrix.up, flat));
        }
    }
    objphys::Body body = FlyingBody(f);
    objphys::ApplyMoveForce(body, dir);
    if (type == 1) {
        o.turnMass = 5.0f;
        o.turnSpeed.x = 0.5f;
        o.airResistance = std::bit_cast<float>(0x3F7D70A4u); // 0.99
    }
    if (car.status == 5 && world.vehicleVisible) {
        // 0x6A8A7A: a part of a wreck in view is thrown towards the camera.
        const Vector3 toCamera = vehphys::Sub(world.cameraPosition, car.matrix.position);
        if (DotYZX(dir, toCamera) > -0.5f) {
            Vector3 push = toCamera;
            vehphys::Normalise(push);
            push.z = push.z + 0.3f;
            objphys::Body again = FlyingBody(f);
            objphys::ApplyMoveForce(again, Times(push, 5.0f));
        }
    }
    f.ignoresVehicle = world.overlapsVehicle && world.overlapsVehicle(f);
    if ((car.physicalFlags & 0x20000000u) != 0) {
        o.physicalFlags |= 0x20000000u;        // bRenderScorched
    }
    events.flying.push_back(f);
    return static_cast<std::int32_t>(events.flying.size() - 1);
}

void ApplyFlyingComponentTurnForce(FlyingComponent& part, const Vector3& force, const Vector3& point) {
    objphys::Body body = FlyingBody(part);
    objphys::ApplyTurnForce(body, force, point);
}

ColModel TempColModel(std::int32_t modelId) {
    // CTempColModels::Initialise (0x5BAF71..0x5BB66A): spheres of SURFACE_CAR_PANEL (64), the
    // wheel's of 60; the boxes are the exe's (the door's max y is -1.2 below its min 0).
    ColModel m;
    auto sphere = [&m](float radius, Vector3 centre, std::uint8_t material) {
        ColSphere s;
        s.centre = centre;
        s.radius = radius;
        s.surface.material = material;
        s.surface.flag = 0;
        s.surface.brightness = 0xFF;           // CColSphere::Set(radius, centre, material, 0, 0xFF)
        m.spheres.push_back(s);
    };
    auto shape = [&m](Vector3 min, Vector3 max, Vector3 centre, float radius) {
        m.boxMin = min;
        m.boxMax = max;
        m.sphereCentre = centre;
        m.sphereRadius = radius;
    };
    const float f15 = std::bit_cast<float>(0x3E19999Au), f2 = std::bit_cast<float>(0x3E4CCCCDu);
    switch (modelId) {
    case 0x176: // ms_colModelDoor1
        shape({-0.3f, 0.0f, -0.6f}, {0.3f, -1.2f, 0.6f}, {0.0f, -0.6f, 0.0f}, 1.5f);
        sphere(f15, {0.0f, -0.25f, -0.35f}, 64);
        sphere(f15, {0.0f, -0.95f, -0.35f}, 64);
        sphere(0.25f, {0.0f, -0.6f, 0.25f}, 64);
        break;
    case 0x177: // ms_colModelBumper1
        shape({-1.2f, -0.3f, -0.2f}, {1.2f, 0.3f, 0.2f}, {}, 2.2f);
        sphere(f15, {0.85f, -0.05f, 0.0f}, 64);
        sphere(f15, {0.4f, 0.05f, 0.0f}, 64);
        sphere(f15, {-0.4f, 0.05f, 0.0f}, 64);
        sphere(f15, {-0.85f, -0.05f, 0.0f}, 64);
        break;
    case 0x178: // ms_colModelPanel1
        shape({-0.3f, -0.6f, -0.15f}, {0.3f, 0.6f, 0.15f}, {}, 1.4f);
        sphere(f15, {0.15f, 0.45f, 0.0f}, 64);
        sphere(f15, {0.15f, -0.45f, 0.0f}, 64);
        sphere(f15, {-0.15f, -0.45f, 0.0f}, 64);
        sphere(f15, {-0.15f, 0.45f, 0.0f}, 64);
        break;
    case 0x179: // ms_colModelBonnet1
        shape({-0.7f, -0.2f, -0.3f}, {0.7f, 1.2f, 0.3f}, {0.0f, 0.5f, 0.0f}, 1.7f);
        sphere(f2, {-0.4f, 0.1f, 0.0f}, 64);
        sphere(f2, {-0.4f, 0.9f, 0.0f}, 64);
        sphere(f2, {0.4f, 0.1f, 0.0f}, 64);
        sphere(f2, {0.4f, 0.9f, 0.0f}, 64);
        break;
    case 0x17A: // ms_colModelBoot1
        shape({-0.7f, -0.9f, -0.3f}, {0.7f, 0.2f, 0.3f}, {0.0f, -0.4f, 0.0f}, 1.4f);
        sphere(f2, {-0.4f, -0.1f, 0.0f}, 64);
        sphere(f2, {-0.4f, -0.6f, 0.0f}, 64);
        sphere(f2, {0.4f, -0.1f, 0.0f}, 64);
        sphere(f2, {0.4f, -0.6f, 0.0f}, 64);
        break;
    case 0x17B: // ms_colModelWheel1
        shape({-0.7f, -0.4f, -0.4f}, {0.7f, 0.4f, 0.4f}, {}, 1.4f);
        sphere(0.35f, {-0.3f, 0.0f, 0.0f}, 60);
        sphere(0.35f, {0.3f, 0.0f, 0.0f}, 60);
        break;
    default:
        m.hasCollisionVolumes = false;
        break;
    }
    return m;
}

bool TemporaryObjectExpired(const Vector3& position, const Vector3& centre, bool onScreen, std::uint32_t removalTime,
                            std::uint32_t timeInMilliseconds) {
    const float dx = position.x - centre.x, dy = position.y - centre.y, dz = position.z - centre.z;
    const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    return distance > 54.5f || (distance > 25.0f && !onScreen) || removalTime < timeInMilliseconds;
}

// 0x6F49A0.
void ProcessBouncingPanel(CarBouncingPanel& p, const VehiclePhysicsState& car, Matrix& frame, const Vector3& moveForce,
                          const Vector3& turnForce, float returnMultiplier, float dampMultiplier,
                          const CarDamageWorld& world) {
    const float ts = world.timeStep;
    const Vector3 offset = Multiply3x3(car.matrix, frame.position);
    // GetSpeed(offset) - (moveForce + turnForce x offset), in the vehicle's axes.
    const Vector3 local = vehphys::VectorTimesMatrix(HingeAcceleration(car, moveForce, turnForce, offset), car.matrix);
    switch (p.axis) {
    case 0:
        p.position.y = ClampBounce(local.z) * p.angleLimit + p.position.y;
        p.position.z = ClampBounce(local.y) * p.angleLimit + p.position.z;
        break;
    case 1:
        p.position.x = ClampBounce(local.z) * p.angleLimit + p.position.x;
        p.position.z = ClampBounce(local.y) * p.angleLimit + p.position.z;
        break;
    case 2:
        p.position.x = ClampBounce(local.y) * p.angleLimit + p.position.x;
        p.position.y = ClampBounce(local.x) * p.angleLimit + p.position.y;
        break;
    default:
        break;
    }
    float returnBy, damp;
    if (returnMultiplier > -1.0f && dampMultiplier > -1.0f) {
        returnBy = returnMultiplier;
        damp = dampMultiplier;
    } else if (p.axis == 2) {
        returnBy = std::bit_cast<float>(0x3CA3D70Au); // 0x8D3964: 0.02
        damp = std::bit_cast<float>(0x3F7AE148u);     // 0x8D3960: 0.98
    } else {
        returnBy = std::bit_cast<float>(0x3DCCCCCDu); // 0x8D3958: 0.1
        damp = std::bit_cast<float>(0x3F733333u);     // 0x8D3954: 0.95
    }
    p.position.x = p.position.x - returnBy * p.rotation.x * ts;
    p.position.y = p.position.y - returnBy * p.rotation.y * ts;
    p.position.z = p.position.z - returnBy * p.rotation.z * ts;
    const double factor = vehphys::PowDouble(damp, ts);
    p.position.x = vehphys::MulPow(factor, p.position.x);
    p.position.y = vehphys::MulPow(factor, p.position.y);
    p.position.z = vehphys::MulPow(factor, p.position.z);
    p.rotation.x = ts * p.position.x + p.rotation.x;
    p.rotation.y = ts * p.position.y + p.rotation.y;
    p.rotation.z = ts * p.position.z + p.rotation.z;
    // Two entries of the frame's CMatrix, then CMatrix::UpdateRW.
    switch (p.axis) {
    case 0:
        frame.right.y = p.rotation.z;
        frame.right.z = p.rotation.y;
        break;
    case 1:
        frame.forward.x = p.rotation.z;
        frame.forward.z = p.rotation.x;
        break;
    case 2:
        frame.up.y = p.rotation.x;
        frame.up.x = p.rotation.y;
        break;
    default:
        break;
    }
}

bool ProcessDoor(CarDoor& door, const VehiclePhysicsState& car, const CarDamageState& d, const Vector3& oldMoveSpeed,
                 const Vector3& oldTurnSpeed, const Vector3& offset, const CarDamageWorld& world) {
    const float ts = world.timeStep;
    Vector3 acceleration = HingeAcceleration(car, oldMoveSpeed, oldTurnSpeed, offset);
    // 0x87149C is 0x3AD1B718, one ulp above the float nearest 0.0016.
    acceleration.z = ts * ((door.dirn & 0x20) != 0 ? std::bit_cast<float>(0x3AD1B718u) : 0.008f) + acceleration.z;
    const Vector3 local = vehphys::VectorTimesMatrix(acceleration, car.matrix);
    Vector3 dir{};
    switch (door.dirn & 0xF) {
    case 0: dir.x = 1.0f; break;
    case 1: dir.y = 1.0f; break;
    case 2: dir.z = 1.0f; break;
    case 3: dir.x = -1.0f; break;
    case 4: dir.y = -1.0f; break;
    case 5: dir.z = -1.0f; break;
    default: break;
    }
    const float s = static_cast<float>(std::sin(static_cast<double>(door.angle)));
    const float c = static_cast<float>(std::cos(static_cast<double>(door.angle)));
    float ang;
    if (door.axis == 0) {
        const float a = c * dir.z + s * dir.y;
        const float b = c * dir.y - s * dir.z;
        dir.y = b;
        dir.z = a;
        ang = vehphys::CrossProduct(local, dir).x;
    } else if (door.axis == 2) {
        const float a = c * dir.y + s * dir.x;
        const float b = c * dir.x - s * dir.y;
        dir.x = b;
        dir.y = a;
        ang = vehphys::CrossProduct(local, dir).z;
    } else {
        ang = s;                                // 0x6F429C: an axis the exe has no doors on
    }
    const bool chassis = (door.dirn & 0x40) != 0;
    // The cutscene camera, or an automobile with no wheel on the ground.
    const bool loose = world.wideScreen || (d.vehicleType == 0 && car.numContactWheels == 0);
    if (chassis) {
        door.angVel = (loose ? 0.0f : 0.025f) * ang + door.angVel;
    } else if (std::fabs(ang) > 0.001f || std::fabs(door.angVel) > 0.001f) {
        door.angVel = ang + door.angVel;
    }
    if (chassis) {
        const double p = vehphys::PowDouble(loose ? 0.95f : 0.98f, ts);
        const float damped = vehphys::MulPow(p, door.angVel);
        door.angVel = damped - ts * door.angle * 0.06f;
    } else if (d.vehicleType == 5) {
        door.angVel = 0.98f * door.angVel;
    } else if (car.modelId == 544) {
        const float damped = 0.92f * door.angVel;
        door.angVel = damped - ts * door.angle * 0.01f;
    } else {
        door.angVel = 0.97f * door.angVel;     // 0x872318 for a bonnet and 0x87230C are both 0.97
    }
    float cap = 0.5f;
    if (chassis) {
        cap = 0.02f;
    } else if ((door.dirn & 0x100) != 0) {
        cap = 0.05f;
    }
    if (cap < door.angVel) {
        door.angVel = cap;
    } else if (-cap > door.angVel) {
        door.angVel = -cap;
    }
    door.angle = door.angVel + door.angle;
    const bool fixed = (door.dirn & 0x80) != 0;
    if (!fixed) {
        door.state = 0;
    }
    bool hitOpen = false, hitClosed = false;
    if (door.openAngle < door.closedAngle) {
        if (door.angle < door.openAngle) {
            hitOpen = true;
        } else if (door.angle > door.closedAngle) {
            hitClosed = true;
        }
    } else if (door.angle > door.openAngle) {
        hitOpen = true;
    } else if (door.angle < door.closedAngle) {
        hitClosed = true;
    }
    if (hitOpen) {
        door.angVel = door.angVel * -0.8f;
        door.angle = door.openAngle;
        if (!fixed) {
            door.state = 1;
        }
    } else if (hitClosed) {
        door.angle = door.closedAngle;
        if ((door.dirn & 0x10) != 0 && !fixed && std::fabs(door.angVel) > 0.1f) {
            door.angVel = 0.0f;
            door.state = 4;
            return true;
        }
        door.angVel = door.angVel * ((door.dirn & 0x20) != 0 ? -0.9f : -0.4f);
        if (!fixed) {
            door.state = 2;
        }
    }
    return false;
}

bool ProcessDoorImpact(const CarDoor& door, const VehiclePhysicsState& car, const Vector3& oldMoveSpeed,
                       const Vector3& oldTurnSpeed, const Vector3& offset, const CarDamageWorld& world) {
    Vector3 old{};
    const Vector3 acceleration = HingeAcceleration(car, oldMoveSpeed, oldTurnSpeed, offset, &old);
    Vector3 dir{};
    switch (door.dirn & 0xF) {
    case 0: dir = car.matrix.right; break;
    case 1: dir = car.matrix.forward; break;
    case 2: dir = car.matrix.up; break;
    case 3: dir = vehphys::Neg(car.matrix.right); break;
    case 4: dir = vehphys::Neg(car.matrix.forward); break;
    case 5: dir = vehphys::Neg(car.matrix.up); break;
    default: break;
    }
    float ang;
    if (door.axis == 0) {
        ang = vehphys::CrossProduct(acceleration, dir).x;
    } else if (door.axis == 2) {
        ang = vehphys::CrossProduct(acceleration, dir).z;
    } else {
        ang = old.y;                            // 0x6F46EC reads the slot the old speed's y was left in
    }
    const float limit = (RandUnit(world) * 0.75f + 0.75f) * 0.1f; // POP_OPEN_DOOR_ACCEL_LIMIT (0x8D3968)
    return door.openAngle < door.closedAngle ? -limit > ang : ang > limit;
}

void VehicleCollisionDamage(VehiclePhysicsState& car, CarDamageState& d, float intensity, std::int32_t component,
                            std::int32_t damagerId, const Vector3& coordsIn, const Vector3& directionIn,
                            std::int32_t weapon, const CarDamageWorld& world, CarDamageEvents& events) {
    if ((car.vehicleFlags & 0x200000u) == 0) {
        return;
    }
    float collisionForce = std::bit_cast<float>(0x3EAA7EFAu); // 0.333
    float minimum = 25.0f;
    Vector3 coords = coordsIn, direction = directionIn;
    std::uint16_t piece = static_cast<std::uint16_t>(component);
    CarDamager damager;
    const bool isPlayerVehicle = world.playerVehicle == d.id;
    if (intensity == 0.0f) {
        minimum = car.mass * std::bit_cast<float>(0x3A2EC33Eu) * 25.0f;
        intensity = car.damageIntensity;
        damager = Entity(world, car.damageEntity);
        piece = car.pieceType;
        collisionForce = 1.0f;
        coords = car.lastCollisionPosn;
        direction = car.lastCollisionImpactVelocity;
        if (car.matrix.up.z < 0.0f && !isPlayerVehicle) {
            if ((car.autoFlags & 8) != 0 || car.status == 8 ||
                (car.physicalFlags & VehiclePhysicalFlag::kSubmergedInWater) != 0) {
                return;
            }
            if (car.status != 5) {
                float health = car.health - world.timeStep * 4.0f;
                if (0.0f > health) {
                    health = 0.0f;
                }
                car.health = health;
            }
        }
        if (intensity == 0.0f || (car.physicalFlags & 0x100000u) != 0) {
            return;
        }
        if (d.subType == 2) {
            // CBike::DamageKnockOffRider for a quad bike: taken as "the rider stays on".
            Emit(events, Kind::KnockOffRider);
            ++events.unportedPaths;
        }
        const float forwardDot = DotZYX(car.matrix.forward, direction);
        if (car.status == 3 && d.createdBy != 2 && forwardDot < -0.4f && intensity / car.mass > 0.1f) {
            d.tempAction = 0x13;                // TEMPACT_HEADON_COLLISION for four seconds
            d.tempActionTime = world.timeInMilliseconds + 4000;
        }
        if (world.currArea != 0 && std::fabs(forwardDot) > 0.4f && damager.id != -1 && damager.type == 2) {
            intensity = intensity * std::bit_cast<float>(0x3EAA7EFAu);
        }
        if (damager.id != -1 && damager.type == 3 && damager.standing) {
            const float along = DotZYX(Times(damager.forward, damager.animMovingShiftY), direction);
            if (along < 0.0f) {
                const float reduced = along * damager.mass + intensity;
                intensity = 0.0f > reduced ? 0.0f : reduced;
            }
        }
    } else {
        damager = Entity(world, damagerId);
        if (world.canBeDamaged && !world.canBeDamaged(damagerId, weapon)) {
            return;
        }
    }
    if (damager.id != -1 && damager.type == 1 && DotZYX(car.matrix.up, direction) > 0.6f) {
        return;
    }
    if (car.status != 0) {
        if ((car.physicalFlags & 0x400000u) != 0 && damager.id != -1 && damager.id != world.playerPed &&
            damager.id != world.playerVehicle) {
            return;
        }
    } else if (world.percentageProgress >= 100.0f) {
        intensity = intensity * 0.5f;
    }
    // m_pTowingVehicle and m_pVehicleBeingTowed (+0x4C4, +0x4C8): towing is not ported.
    if (intensity > minimum && car.status != 5) {
        if ((car.vehicleFlags & 1u) != 0 && world.playerVehicle != -1 && damager.id == world.playerVehicle &&
            car.status != 4) {
            const float own = pedphys::StackLength(car.moveSpeed.x, car.moveSpeed.y, car.moveSpeed.z);
            const float other = pedphys::StackLength(damager.moveSpeed.x, damager.moveSpeed.y, damager.moveSpeed.z);
            if (!(other < own) && other > 0.1f) {
                Emit(events, Kind::WantedLevel, 1);
            }
        }
        if (car.status == 0 && intensity > 50.0f) {
            float shake = intensity / car.mass * 800.0f + 100.0f;
            if (250.0f < shake) {
                shake = 250.0f;
            }
            const auto frequency = static_cast<std::uint8_t>(static_cast<std::int32_t>(shake));
            Emit(events, Kind::PadShake, 40000 / frequency, frequency);
        }
        if (damager.id != -1 && damager.type == 2) {
            d.lastWeaponDamageType = 0x31;
            d.lastDamageEntity = damager.id;
        }
        std::array<std::uint32_t, 4> lightsBefore{};
        for (int i = 0; i < 4; ++i) {
            lightsBefore[static_cast<std::size_t>(i)] = d.manager.GetLightStatus(i);
        }
        if (car.status == 0 && world.vehicleTimeCounter != nullptr) {
            *world.vehicleTimeCounter = world.timeInMilliseconds;
        }
        const float speedSquared = vehphys::SquaredXYZ(car.moveSpeed);
        if (speedSquared > std::bit_cast<float>(0x39D1B717u)) {
            Emit(events, Kind::CollidingParticles, weapon, 0, collisionForce * intensity, coords);
        }
        if (car.matrix.up.z > 0.0f || speedSquared > 0.3f) {
            const float applied = intensity * 4.0f;
            const auto apply = [&](std::int32_t part) { ApplyComponentDamage(car, d, part, applied, world, events); };
            // The hit's side: (coords - position) . right over the bounding box's max x.
            const auto side = [&] {
                const Vector3 offset{coords.x - car.matrix.position.x, coords.y - car.matrix.position.y,
                                     coords.z - car.matrix.position.z};
                return DotZYX(offset, car.matrix.right) / car.collision.boxMax.x;
            };
            const float heavy = 0.35f * car.mass;
            switch (piece) {
            case 1: apply(CarComponent::kBonnet); break;
            case 2: apply(CarComponent::kBoot); break;
            case 3: {
                apply(CarComponent::kBumpFront);
                const float directionRight = DotZYX(direction, car.matrix.right);
                const float where = side();
                std::uint32_t parts = 0;
                if (where > 0.7f || (where > 0.5f && directionRight < -0.5f && heavy < intensity)) {
                    parts = 8;
                } else if (where < -0.7f || (where < -0.5f && directionRight > 0.5f && heavy < intensity)) {
                    parts = 4;
                }
                if (d.manager.GetPanelStatus(CarPanelId::kFrontBumper) >= 1) {
                    if (0.3f * car.mass < intensity) {
                        parts |= 1;
                    } else if (weapon < 47 && (Rand(world) & 3) == 0) {
                        parts |= 1;
                    }
                }
                if (d.manager.GetPanelStatus(CarPanelId::kFrontBumper) >= 2 && 0.2f * car.mass < intensity) {
                    parts |= 2;
                }
                if ((parts & 1) != 0) {
                    apply(CarComponent::kBonnet);
                }
                if ((parts & 4) != 0) {
                    apply(CarComponent::kWingLF);
                }
                if ((parts & 8) != 0) {
                    apply(CarComponent::kWingRF);
                }
                if ((parts & 2) != 0) {
                    apply(CarComponent::kWindscreen);
                }
                break;
            }
            case 4: {
                apply(CarComponent::kBumpRear);
                const float where = side();
                std::uint32_t parts = 0;
                if ((car.vehicleFlags & 0x100u) != 0) {
                    if (where > 0.1f && heavy < intensity) {
                        parts = 0x40;
                    } else if (where < -0.1f && heavy < intensity) {
                        parts = 0x20;
                    }
                }
                if (d.manager.GetPanelStatus(CarPanelId::kRearBumper) < 2) {
                    parts |= 0x10;
                }
                if ((parts & 0x10) != 0) {
                    apply(CarComponent::kBoot);
                }
                if ((parts & 0x20) != 0) {
                    apply(CarComponent::kDoorLR);
                }
                if ((parts & 0x40) != 0) {
                    apply(CarComponent::kDoorRR);
                }
                break;
            }
            case 5: apply(CarComponent::kDoorLF); break;
            case 6: apply(CarComponent::kDoorRF); break;
            case 7: apply(CarComponent::kDoorLR); break;
            case 8: apply(CarComponent::kDoorRR); break;
            case 9: apply(CarComponent::kWingLF); break;
            case 10: apply(CarComponent::kWingRF); break;
            case 19: apply(CarComponent::kWindscreen); break;
            default: break;
            }
        }
        // The health lost; from here on the exe reads m_pDamageEntity, not the damager argument.
        const CarDamager record = Entity(world, car.damageEntity);
        float loss = (intensity - minimum) * car.handling.collisionDamageMultiplier * 0.6f * collisionForce;
        if (car.modelId == 428 && record.id != -1 && record.status == 0) {
            loss = loss * 7.0f;
        }
        if (car.modelId == 465 || car.modelId == 501 || car.modelId == 564) {
            loss = loss * 30.0f;
        }
        const bool rhino = record.id != -1 && record.modelId == 432;
        if (rhino) {
            loss = loss * 15.0f;
        }
        if (loss > 0.0f) {
            if (loss > 5.0f) {
                if (record.id != -1 && record.type == 2 && record.hasDriver && d.hasDriver) {
                    const Vector3 relative{record.moveSpeed.x - car.moveSpeed.x, record.moveSpeed.y - car.moveSpeed.y,
                                           record.moveSpeed.z - car.moveSpeed.z};
                    Emit(events, Kind::CollisionEvent,
                         DotYZX(relative, car.lastCollisionImpactVelocity) < 0.0f ? 1 : 0);
                }
                if (d.hasDriver && record.id != -1 && record.type == 2 &&
                    !(isPlayerVehicle && record.createdBy == 2) && record.hasDriver) {
                    // 0x6A823E: CPed::Say(context, 0, 0.66).
                    Emit(events, Kind::DriverSay,
                         world.audioVehicleType == 0 ? 0x43 : world.audioVehicleType == 1 ? 0x42 : 0x44, 0, 0.66f);
                }
                if (isPlayerVehicle && record.id != -1 && world.hasPassenger) {
                    Emit(events, Kind::PassengerSay, record.type == 3 ? 0x24 : 0x1D);
                }
                Emit(events, Kind::InterestingEvent, 0x11);
            }
            const auto before = static_cast<std::int16_t>(static_cast<std::int32_t>(car.health));
            float share;
            if (isPlayerVehicle) {
                share = (car.vehicleFlags & VehicleFlag::kTakeLessDamage) != 0
                    ? loss * std::bit_cast<float>(0x3E2AAAABu) : loss * 0.5f;
            } else if ((car.vehicleFlags & VehicleFlag::kTakeLessDamage) != 0) {
                share = loss * std::bit_cast<float>(0x3DAAAAABu);
            } else if (record.id != -1 && record.id == world.playerVehicle) {
                share = loss * std::bit_cast<float>(0x3F2AAAABu);
            } else {
                share = loss * 0.25f;
            }
            car.health = car.health - share;
            if (world.smashNBoom && record.id != -1 && record.id == world.playerVehicle) {
                BlowUpVehicle(car, d, record.id, false, world, events);
            } else if (car.health <= 0.0f && before > 0) {
                car.health = 1.0f;
                if (rhino && !isPlayerVehicle) {
                    BlowUpVehicle(car, d, record.id, false, world, events);
                }
            }
        }
        for (int i = 0; i < 4; ++i) {
            if (lightsBefore[static_cast<std::size_t>(i)] != 1 && d.manager.GetLightStatus(i) == 1) {
                Emit(events, Kind::Audio, 0x5C);
                break;
            }
        }
    }
    if (car.health < 250.0f) {
        if (d.manager.GetEngineStatus() >= 225) {
            return;
        }
        d.manager.SetEngineStatus(225);
        d.burnTimer = 0.0f;
        d.explosionVictim = car.damageEntity;
        if (world.hasPassenger) {
            Emit(events, Kind::PassengerSay, 0x21, 1500);
        }
    } else if (car.modelId == 424) {
        if (car.health < 400.0f) {
            d.manager.SetEngineStatus(200);
        } else if (car.health < 600.0f) {
            d.manager.SetEngineStatus(100);
        }
    }
}

void BlowUpCar(VehiclePhysicsState& car, CarDamageState& d, std::int32_t culprit, bool hideExplosion,
               const CarDamageWorld& world, CarDamageEvents& events) {
    if ((car.vehicleFlags & 0x200000u) == 0) {
        return;
    }
    if (culprit == world.playerPed || culprit == world.playerVehicle) {
        if (world.havocCaused != nullptr) {
            *world.havocCaused += 20;
        }
        if (world.currentChaseValue != nullptr) {
            *world.currentChaseValue = *world.currentChaseValue + 10.0f;
        }
        Emit(events, Kind::PlayerHavoc, 0, 0, static_cast<float>(Rand(world) % 6000 + 4000));
    }
    if (car.modelId == 488) {
        Emit(events, Kind::NewsHeliOff);
    }
    car.status = 5;
    car.moveSpeed.z = car.moveSpeed.z + 0.13f;
    car.physicalFlags |= 0x20000000u;          // bRenderScorched
    d.timeWhenBlownUp = world.timeInMilliseconds;
    Emit(events, Kind::ClumpNoExtraPasses, 0x4000);
    d.manager.WreckCompletely(false, world.rand);
    const bool radioControlled = car.modelId == 564 || car.modelId == 441;
    if (!radioControlled) {
        SetBumperDamage(car, d, CarPanelId::kFrontBumper, false, world, events);
        SetBumperDamage(car, d, CarPanelId::kRearBumper, false, world, events);
        for (std::int32_t door = 0; door < 6; ++door) {
            SetDoorDamage(car, d, door, false, world, events);
        }
        SpawnAndEmit(car, d, CarNode::kWheelLF, 1, world, events);
        if (Present(d, CarNode::kWheelLF)) {
            Emit(events, Kind::WheelHidden, CarNode::kWheelLF);
        }
    }
    d.bombAndLights &= 0xF8;
    car.health = 0.0f;
    d.bombTimer = 0;
    Emit(events, Kind::CamShake, 0, 0, 0.4f, car.matrix.position);
    Emit(events, Kind::KillPedsInVehicle);
    Emit(events, Kind::KillPedsGettingIn);
    d.bombAndLights &= 0xE7;
    car.vehicleFlags &= ~0x50u;                // bEngineOn, bLightsOn
    car.vehicleLowerFlags &= ~VehicleFlag::kSirenOrAlarm;
    car.autoFlags &= 0xFE;                     // bTaxiLight
    if ((car.vehicleFlags & 2u) != 0) {
        car.vehicleFlags &= ~2u;
        Emit(events, Kind::AmbulanceOffDuty);
    }
    if ((car.vehicleFlags & 4u) != 0) {
        car.vehicleFlags &= ~4u;
        Emit(events, Kind::FireTruckOffDuty);
    }
    Emit(events, Kind::LawEnforcerState);
    Emit(events, Kind::StartFire, culprit);
    Emit(events, Kind::DarkelRegister);
    Vector3 position = car.matrix.position;
    const float reach = (d.subType == 0 || d.subType == 2) ? 0.75f : 0.1f;
    const float low = -reach;
    const float r1 = RandUnit(world);
    const float sideways = ((reach - low) * r1 + low) * car.collision.boxMax.x;
    position.x = sideways * car.matrix.right.x + position.x;
    const float sidewaysY = sideways * car.matrix.right.y, sidewaysZ = sideways * car.matrix.right.z;
    position.y = position.y + sidewaysY;
    position.z = sidewaysZ + position.z;
    const float r2 = RandUnit(world);
    const float along = ((reach - low) * r2 + low) * car.collision.boxMax.y;
    position.x = along * car.matrix.forward.x + position.x;
    const float alongY = along * car.matrix.forward.y, alongZ = along * car.matrix.forward.z;
    position.y = alongY + position.y;
    const float r3 = RandUnit(world);
    position.z = (alongZ + position.z) - (r3 + 0.5f) * car.collision.boxMax.z;
    Emit(events, Kind::Explosion, culprit, radioControlled ? 5 : 4, hideExplosion ? 1.0f : 0.0f, position);
}

namespace {

// The common part of CHeli::BlowUpCar and CPlane::BlowUpCar after the crash check. They differ
// from CAutomobile::BlowUpCar: no upward kick, no KillPedsGettingIn, the explosion at the exact
// position (type 7, or 12 for the remote-controlled models) and never hidden.
void BlowUpAircraft(VehiclePhysicsState& car, CarDamageState& d, std::int32_t culprit, bool plane, bool remote,
                    const CarDamageWorld& world, CarDamageEvents& events) {
    if (culprit == world.playerPed || culprit == world.playerVehicle) {
        if (world.havocCaused != nullptr) {
            *world.havocCaused += 20;
        }
        if (world.currentChaseValue != nullptr) {
            *world.currentChaseValue = *world.currentChaseValue + 10.0f;
        }
        Emit(events, Kind::PlayerHavoc, 0, 0, static_cast<float>(Rand(world) % 6000 + 4000));
    }
    if (!plane && car.modelId == 488) {
        Emit(events, Kind::NewsHeliOff);       // 0x6C6DF4
    }
    if (car.status == 0) {
        if (plane) {                           // 0x6CCDB5: bDontRender on the driver and passengers
            if (d.hasDriver) {
                Emit(events, Kind::OccupantHidden, 0);
            }
            for (std::int32_t seat = 0; seat < 8; ++seat) {
                if ((d.passengers & (1u << seat)) != 0) {
                    Emit(events, Kind::OccupantHidden, seat + 1);
                }
            }
        }
        car.entityFlags &= 0xFFFFFF7Eu;        // +0x1C
        car.moveSpeed = {};
        car.turnSpeed = {};
    }
    car.status = 5;
    car.physicalFlags |= 0x20000000u;          // bRenderScorched
    d.timeWhenBlownUp = world.timeInMilliseconds;
    Emit(events, Kind::ClumpNoExtraPasses, 0x4000);
    d.manager.WreckCompletely(false, world.rand);
    if (!remote) {
        SetBumperDamage(car, d, CarPanelId::kFrontBumper, false, world, events);
        SetBumperDamage(car, d, CarPanelId::kRearBumper, false, world, events);
        for (std::int32_t door = 0; door < 6; ++door) {
            SetDoorDamage(car, d, door, false, world, events);
        }
        SpawnAndEmit(car, d, CarNode::kWheelLF, 1, world, events);
        if (Present(d, CarNode::kWheelLF)) {
            Emit(events, Kind::WheelHidden, CarNode::kWheelLF);
        }
    }
    d.bombAndLights &= 0xF8;
    car.health = 0.0f;
    d.bombTimer = 0;
    Emit(events, Kind::CamShake, 0, 0, 0.4f, car.matrix.position);
    Emit(events, Kind::KillPedsInVehicle);
    d.bombAndLights &= 0xE7;
    car.vehicleFlags &= ~0x50u;                // bEngineOn, bLightsOn
    if (plane) {
        d.smokeEjector = false;
    }
    car.vehicleLowerFlags &= ~VehicleFlag::kSirenOrAlarm;
    car.autoFlags &= 0xFE;
    if ((car.vehicleFlags & 2u) != 0) {
        car.vehicleFlags &= ~2u;
        Emit(events, Kind::AmbulanceOffDuty);
    }
    if ((car.vehicleFlags & 4u) != 0) {
        car.vehicleFlags &= ~4u;
        Emit(events, Kind::FireTruckOffDuty);
    }
    Emit(events, Kind::LawEnforcerState);
    Emit(events, Kind::StartFire, culprit);
    Emit(events, Kind::DarkelRegister);
    Emit(events, Kind::Explosion, culprit, remote ? 12 : 7, 0.0f, car.matrix.position);
}

} // namespace

// 0x6C6D30. RC Raider (465) and RC Goblin (501) blow up at once.
void BlowUpHeli(VehiclePhysicsState& car, CarDamageState& d, std::int32_t culprit, const CarDamageWorld& world,
                CarDamageEvents& events) {
    if ((car.vehicleFlags & 0x200000u) == 0) {
        return;
    }
    const bool remote = car.modelId == 465 || car.modelId == 501;
    if (car.status != 0 && d.carMission != 58 && !remote) {
        d.carMission = 58;                     // MISSION_HELI_CRASH_AND_BURN
        car.health = 0.0f;
        return;
    }
    BlowUpAircraft(car, d, culprit, false, remote, world, events);
}

// 0x6CCCF0. The RC Baron (464) blows up at once.
void BlowUpPlane(VehiclePhysicsState& car, CarDamageState& d, std::int32_t culprit, const CarDamageWorld& world,
                 CarDamageEvents& events) {
    if ((car.vehicleFlags & 0x200000u) == 0) {
        return;
    }
    const bool remote = car.modelId == 464;
    if (car.status != 0 && d.carMission != 57 && !remote) {
        d.carMission = 57;                     // MISSION_PLANE_CRASH_AND_BURN
        car.health = 0.0f;
        return;
    }
    BlowUpAircraft(car, d, culprit, true, remote, world, events);
}

void BlowUpVehicle(VehiclePhysicsState& car, CarDamageState& d, std::int32_t culprit, bool hideExplosion,
                   const CarDamageWorld& world, CarDamageEvents& events) {
    if (d.subType == 3) {
        BlowUpHeli(car, d, culprit, world, events);
    } else if (d.subType == 4) {
        BlowUpPlane(car, d, culprit, world, events);
    } else {
        BlowUpCar(car, d, culprit, hideExplosion, world, events);
    }
}

bool ProgressAeroplaneDamage(DamageManager& manager, std::int32_t node) {
    const auto shift = static_cast<std::uint32_t>((node - 12) * 2) & 0x1Fu;
    const std::uint32_t status = (manager.panels >> shift) & 3u;
    if (status == 2) {
        return false;
    }
    manager.panels = (manager.panels & ~(3u << shift)) | ((status + 1) << shift);
    return true;
}

std::uint32_t GetAeroplaneCompStatus(const DamageManager& manager, std::int32_t node) {
    return (manager.panels >> (static_cast<std::uint32_t>((node - 12) * 2) & 0x1Fu)) & 3u;
}

void PlaneVehicleDamage(VehiclePhysicsState& car, CarDamageState& d, float intensity, std::int32_t component,
                        std::int32_t damagerId, const Vector3& coordsIn, const Vector3& direction, std::int32_t weapon,
                        const CarDamageWorld& world, CarDamageEvents& events) {
    if (car.modelId == 539) {
        VehicleCollisionDamage(car, d, intensity, component, damagerId, coordsIn, direction, weapon, world, events);
        return;
    }
    if ((car.vehicleFlags & 0x200000u) == 0) {
        return;
    }
    // 0x6CC516: both calls test m_pDamageEntity (+0xDC), not the weapon's damager.
    if (car.status != 0 && (car.physicalFlags & 0x400000u) != 0 && car.damageEntity != world.playerPed &&
        car.damageEntity != world.playerVehicle) {
        return;
    }
    float collisionForce = std::bit_cast<float>(0x3EAA7EFAu); // 0.333
    float smokeAbove = 500.0f, blowAbove = 5000.0f;
    bool heavyWeapon = false;
    Vector3 coords = coordsIn;
    if (intensity == 0.0f) {
        const float share = car.mass / 10000.0f;
        smokeAbove = (1.0f > share ? 1.0f : share) * 500.0f;
        blowAbove = share * 5000.0f;
        collisionForce = 1.0f;
        coords = car.lastCollisionPosn;
        intensity = car.damageIntensity;
        if (intensity <= 0.0f || (car.physicalFlags & 0x100000u) != 0) {
            return;
        }
        if (car.damageEntity != -1 && Entity(world, car.damageEntity).type == 3) {
            return;                             // 0x6CC5E6: a ped does not damage a plane
        }
    } else {
        if (world.canBeDamaged && !world.canBeDamaged(damagerId, weapon)) {
            return;
        }
        if (weapon != 19 && weapon != 20 && weapon != 21 && weapon != 51) {
            return;
        }
        heavyWeapon = true;
        intensity = 0.0f;
    }
    float loss = intensity * car.handling.collisionDamageMultiplier;
    const float before = car.health;
    const bool takeLess = (car.vehicleFlags & VehicleFlag::kTakeLessDamage) != 0;
    if (world.playerVehicle == d.id) {
        loss = loss * (takeLess ? std::bit_cast<float>(0x3E2AAAABu) : 0.5f);
    } else if (takeLess) {
        loss = loss * std::bit_cast<float>(0x3DAAAAABu);
    } else if (car.damageEntity != -1 && car.damageEntity == world.playerVehicle) {
        loss = loss * std::bit_cast<float>(0x3F2AAAABu);
    } else {
        loss = loss * 0.25f;
    }
    car.health = car.health - loss;
    if (car.health <= 0.0f && before > 0.0f) {
        car.health = 1.0f;
    }
    if (intensity > blowAbove || (car.health <= 1.0f && before > 0.0f)) {
        BlowUpVehicle(car, d, d.id, false, world, events); // 0x6CCA2E: BlowUpCar(this, false)
        return;
    }
    if (!(intensity > smokeAbove) && !heavyWeapon) {
        return;
    }
    if (car.status == 5 || car.mass <= 1000.0f) {
        return;
    }
    const Vector3 offset{coords.x - car.matrix.position.x, coords.y - car.matrix.position.y,
                         coords.z - car.matrix.position.z};
    const Vector3 local = vehphys::VectorTimesMatrix(offset, car.matrix);
    float nearest = 1000.0f;
    std::int32_t node = -1;
    for (std::int32_t n = 12; n < 25; ++n) {
        if (!Present(d, n)) {
            continue;
        }
        const Vector3& at = d.nodes[static_cast<std::size_t>(n)].frame.position;
        const Vector3 delta{at.x - local.x, at.y - local.y, at.z - local.z};
        const float squared = vehphys::SquaredXYZ(delta);
        if (squared < nearest * nearest) {
            nearest = std::sqrt(squared);
            node = n;
        }
    }
    if (node == -1) {
        return;
    }
    if (node == 16 && (Rand(world) & 1) != 0) {  // the nose: sometimes a wing (17 or 18) instead
        if (Present(d, 17) && (Rand(world) & 1) != 0) {
            node = 17;
        } else if (Present(d, 18)) {
            node = 18;
        }
    }
    if (ProgressAeroplaneDamage(d.manager, node)) {
        const std::uint32_t status = GetAeroplaneCompStatus(d.manager, node);
        if (status == 1 && node >= 16 && node <= 22) {
            // The first free bouncing panel takes the node; one already holding it stops the
            // search. The exe looks at four entries of the three (0x6CC8D4); the fourth is
            // m_swingingChassis, not ported.
            for (auto& panel : d.panels) {
                if (panel.frameId == -1) {
                    SetPanel(panel, node, 0, std::bit_cast<float>(0xBCA3D70Au)); // -0.02
                    break;
                }
                if (panel.frameId == node) {
                    break;
                }
            }
        } else if (status == 2) {
            Emit(events, Kind::ComponentVisibility, node, 2);
        }
    }
    Emit(events, Kind::CollidingParticles, weapon, 0, collisionForce * intensity, coords);
    const Vector3 at = d.nodes[static_cast<std::size_t>(node)].frame.position;
    if (d.planeSmoke) {
        Emit(events, Kind::SmokeFxKill);
        d.planeSmoke = false;
    }
    d.planeSmoke = true;
    Emit(events, Kind::SmokeFxCreate, 0, 0, 0.0f, at);
    Emit(events, Kind::SmokeFxVelocity, 0, 0, 0.0f,
         Vector3{-car.moveSpeed.x * 5.0f, -car.moveSpeed.y * 5.0f, -car.moveSpeed.z * 5.0f});
    d.planeSmokeTimer = static_cast<std::uint32_t>(RandRangeInt(world, 2000, 4000));
}

void FixHeli(VehiclePhysicsState& car, CarDamageState& d) {
    d.manager.ResetDamageStatus();
    car.vehicleFlags &= ~0x10000u;             // bIsDamaged: byte +0x42A bit 0
}

void FixPlane(VehiclePhysicsState& car, CarDamageState& d) {
    d.manager.ResetDamageStatus();
    if ((car.handling.modelFlags & 0x100u) != 0) {
        d.manager.SetDoorStatus(CarDoorId::kLeftFront, 4);
        d.manager.SetDoorStatus(CarDoorId::kRightFront, 4);
        d.manager.SetDoorStatus(CarDoorId::kLeftRear, 4);
        d.manager.SetDoorStatus(CarDoorId::kRightRear, 4);
    }
    car.vehicleFlags &= ~0x10000u;
}

namespace {

// The burn timer's step: the frame's truncated milliseconds (sim-rate: this step's share;
// HighFpsFixes burnTimers).
std::uint32_t BurnMilliseconds(const CarDamageWorld& world) {
    return world.rate.FrameMs(
        static_cast<std::uint32_t>(static_cast<std::int32_t>(world.timeStep * 0.02f * 1000.0f)));
}

// The remote-controlled models whose fire burns at full rate and looks smaller (0x6A720B).
bool RemoteControlledAircraftOrCar(std::int32_t model) {
    return model == 464 || model == 465 || model == 501 || model == 441 || model == 564;
}

} // namespace

bool IsAutomobileInAir(const VehiclePhysicsState& car) {
    if ((car.physicalFlags & VehiclePhysicalFlag::kDontApplySpeed) != 0) { // +0x40 bit 0x2000
        return true;
    }
    if ((car.physicalFlags & VehiclePhysicalFlag::kSubmergedInWater) != 0) {
        return false;
    }
    for (const float compression : car.wheelsSuspensionCompression) { // +0x7D4: < 1 touches the ground
        if (compression < 1.0f) {
            return false;
        }
    }
    return car.moveSpeed.x != 0.0f || car.moveSpeed.y != 0.0f || car.moveSpeed.z != 0.0f;
}

namespace {

// 0x6A71CD..0x6A7521: a helicopter or plane below 250 health. The counter at +0x981 remembers
// whether the fire started in the air (2: the timer runs at a fifth of the rate). Above 5000 ms
// it blows up; otherwise every other frame a fire particle near its position, and an aircraft
// that is not the player's (status 0) or 8 has a 3-in-250 chance a step of a small explosion.
// The player's catches the large fire at 2500 ms.
void ProcessAircraftOnFire(VehiclePhysicsState& car, CarDamageState& d, const CarDamageWorld& world,
                           CarDamageEvents& events) {
    if (d.fireParticleCounter == 0) {
        d.fireParticleCounter = static_cast<std::uint8_t>(IsAutomobileInAir(car) ? 2 : 1);
    }
    const bool remote = RemoteControlledAircraftOrCar(car.modelId);
    // fild, fmul 0.2 in the air, fadd the timer: the x87 at 24-bit precision rounds each step.
    const auto milliseconds = static_cast<float>(BurnMilliseconds(world));
    const float step = d.fireParticleCounter == 1 || remote ? milliseconds : milliseconds * 0.2f;
    d.burnTimer = step + d.burnTimer;
    if (d.burnTimer > 5000.0f) {
        BlowUpVehicle(car, d, d.explosionVictim, false, world, events);
    } else {
        // FxPrtMult_c(0, 0, 0, 0.4, 1, 1, 0.3); remote-controlled: alpha, size and life
        // 0.5, 0.1, 0.1 at status 8, else 0.15, 0.3, 0.3.
        float alpha = 0.4f;
        if (remote) {
            alpha = car.status == 8 ? 0.5f : 0.15f;
        }
        if ((world.frameCounter & 1u) == 0) {
            Vector3 position = car.matrix.position;
            Vector3 velocity{};
            const float spread = remote ? 0.5f : 1.5f, rise = remote ? 0.4f : 1.0f, place = remote ? 0.7f : 2.0f;
            velocity.x = RandRange(world, -spread, spread);
            velocity.y = RandRange(world, -spread, spread);
            velocity.z = RandRange(world, 0.0f, rise);
            position.x = RandRange(world, -place, place) + position.x;
            position.y = RandRange(world, -place, place) + position.y;
            Emit(events, Kind::FireParticle, 0, 0, alpha, position, velocity);
        }
    }
    if (car.status != 0 && car.status != 8) {
        if (!remote && RandRangeInt(world, 0, 250) < 3) {
            Emit(events, Kind::Explosion, d.explosionVictim, 2, 0.0f, car.matrix.position);
        }
        return;
    }
    if (!d.fireParticle && d.burnTimer > 2500.0f) {
        d.fireParticle = true;
        Emit(events, Kind::FireFxCreate, 2);   // "fire_large" at the engine dummy
    }
}

} // namespace

void ProcessCarOnFireAndExplode(VehiclePhysicsState& car, CarDamageState& d, const CarDamageWorld& world,
                                CarDamageEvents& events) {
    const std::uint32_t engine = d.manager.GetEngineStatus();
    const bool aircraft = d.subType == 3 || d.subType == 4;
    if (car.health < 250.0f && car.status != 5 && (car.vehicleFlags & VehicleFlag::kIsDrowning) == 0) {
        if (aircraft) {
            ProcessAircraftOnFire(car, d, world, events);
        } else {
            const bool create = !d.fireParticle;
            d.burnTimer = static_cast<float>(BurnMilliseconds(world)) + d.burnTimer;
            if (d.burnTimer > 5000.0f) {
                BlowUpVehicle(car, d, d.explosionVictim, false, world, events);
            }
            if (create) {
                d.fireParticle = true;
                Emit(events, Kind::FireFxCreate, 1); // "fire_car"
            }
        }
        if (d.fireParticle) {
            Emit(events, Kind::FireFxVelocity, 0, 0, 0.0f, Times(car.moveSpeed, 50.0f));
        }
    } else {
        d.burnTimer = 0.0f;
        if (d.fireParticle) {
            Emit(events, Kind::FireFxKill);
            d.fireParticle = false;
        }
    }
    if (engine > 225 && car.health > 250.0f) {
        car.health = car.health - 2.0f;
    }
    // CVehicle::ProcessDelayedExplosion.
    if (d.bombTimer != 0) {
        const auto period = static_cast<std::uint32_t>(static_cast<std::int32_t>(world.timeStep * std::bit_cast<float>(0x41855555u)));
        d.bombTimer = d.bombTimer > period ? static_cast<std::uint16_t>(d.bombTimer - period) : std::uint16_t{0};
        if (d.bombTimer == 0) {
            BlowUpVehicle(car, d, d.whoDetonatedMe, false, world, events);
        }
    }
}

void ProcessSwingingDoor(VehiclePhysicsState& car, CarDamageState& d, std::int32_t node, std::int32_t doorId,
                         const CarDamageWorld& world, CarDamageEvents& events) {
    std::uint32_t status = d.manager.GetDoorStatus(doorId);
    if (!Present(d, node)) {
        return;
    }
    if (status != 1 && status != 3) {
        if (status > 3 || !(car.damageIntensity > 100.0f) || doorId < 1 || (car.status != 0 && car.status != 3)) {
            return;
        }
    }
    auto& frame = d.nodes[static_cast<std::size_t>(node)].frame;
    auto& door = d.doors[static_cast<std::size_t>(doorId)];
    if ((status == 0 || status == 2) && CanDoorsBeDamaged(d)) {
        const Vector3 offset = Multiply3x3(car.matrix, frame.position);
        if (ProcessDoorImpact(door, car, d.oldMoveSpeed, d.oldTurnSpeed, offset, world)) {
            ++status;
            d.manager.SetDoorStatus(doorId, status);
        }
    }
    if (status != 1 && status != 3) {
        return;
    }
    if (doorId == CarDoorId::kBonnet && (door.dirn & 0xF) == 1) {
        // The wind under an open bonnet: (sin(angle) + 0.1) * 0.05 * (forward . speed).
        const double lift = Mul24(Add24(std::sin(static_cast<double>(door.angle)), static_cast<double>(0.1f)),
                                  static_cast<double>(0.05f));
        const double z = Mul24(Mul24(lift, car.matrix.forward.z), car.moveSpeed.z);
        const double y = Mul24(Mul24(lift, car.matrix.forward.y), car.moveSpeed.y);
        const double x = Mul24(Mul24(lift, car.matrix.forward.x), car.moveSpeed.x);
        door.angVel = static_cast<float>(Add24(Add24(Add24(y, z), x), door.angVel));
    }
    const Vector3 offset = Multiply3x3(car.matrix, frame.position);
    if (ProcessDoor(door, car, d, d.oldMoveSpeed, d.oldTurnSpeed, offset, world)) {
        --status;
        d.manager.SetDoorStatus(doorId, status);
        Emit(events, Kind::Audio, doorId + 0x54);
    }
    Vector3 rotation{};
    (door.axis == 0 ? rotation.x : door.axis == 1 ? rotation.y : rotation.z) = door.angle;
    SetFrameRotation(frame, rotation.x, rotation.y, rotation.z);
    if (doorId == CarDoorId::kBonnet && door.state == 1 && DotZYX(car.moveSpeed, car.matrix.forward) > 0.4f) {
        // A bonnet at its open end above 0.4 forward speed is torn off (0x6A9FC5).
        const std::int32_t index = SpawnAndEmit(car, d, CarNode::kBonnet, 2, world, events);
        Emit(events, Kind::AudioEntity, 0x5D);
        Emit(events, Kind::ComponentVisibility, CarNode::kBonnet, 0);
        d.manager.SetDoorStatus(CarDoorId::kBonnet, 4);
        if (index >= 0) {
            // Its launch: 0.4 of the vehicle's speed, 0.1 right, and half of up one way or the
            // other by rand() & 1, then ApplyTurnForce(up * 10, forward).
            const bool right = (Rand(world) & 1) != 0;
            const Vector3 up = Times(car.matrix.up, 0.5f), side = Times(car.matrix.right, 0.1f);
            const Vector3 move = Times(car.moveSpeed, 0.4f);
            const Vector3 base = right ? Vector3{move.x + side.x, move.y + side.y, move.z + side.z}
                                       : Vector3{move.x - side.x, move.y - side.y, move.z - side.z};
            const Vector3 speed{base.x + up.x, base.y + up.y, base.z + up.z};
            const Vector3 force = Times(car.matrix.up, 10.0f);
            FlyingComponent& bonnet = events.flying[static_cast<std::size_t>(index)];
            bonnet.object.moveSpeed = speed;
            objphys::Body body = FlyingBody(bonnet);
            objphys::ApplyTurnForce(body, force, car.matrix.forward);
            for (auto it = events.list.rbegin(); it != events.list.rend(); ++it) {
                if (it->kind == Kind::FlyingComponent) {
                    it->v = speed;
                    it->w = force;
                    break;
                }
            }
        }
    }
}

void PreRenderCarDamage(VehiclePhysicsState& car, CarDamageState& d, const CarDamageWorld& world,
                        CarDamageEvents& events) {
    if (car.modelId != 432) {
        ProcessSwingingDoor(car, d, CarNode::kDoorLF, CarDoorId::kLeftFront, world, events);
        ProcessSwingingDoor(car, d, CarNode::kDoorRF, CarDoorId::kRightFront, world, events);
        ProcessSwingingDoor(car, d, CarNode::kDoorLR, CarDoorId::kLeftRear, world, events);
        ProcessSwingingDoor(car, d, CarNode::kDoorRR, CarDoorId::kRightRear, world, events);
        ProcessSwingingDoor(car, d, CarNode::kBonnet, CarDoorId::kBonnet, world, events);
        ProcessSwingingDoor(car, d, CarNode::kBoot, CarDoorId::kBoot, world, events);
        // 0x6AC073: the three bouncing panels with the default multipliers (-1, -1).
        for (auto& panel : d.panels) {
            if (panel.frameId > -1 && Present(d, panel.frameId)) {
                ProcessBouncingPanel(panel, car, d.nodes[static_cast<std::size_t>(panel.frameId)].frame, d.oldMoveSpeed,
                                     d.oldTurnSpeed, -1.0f, -1.0f, world);
            }
        }
        // 0x6AC0E2..0x6AC232: m_swingingChassis (CAutomobile +0x717, the fire truck's ladder) is not ported.
    }
    d.oldMoveSpeed = {car.moveSpeed.x + car.frictionMoveSpeed.x, car.moveSpeed.y + car.frictionMoveSpeed.y,
                      car.moveSpeed.z + car.frictionMoveSpeed.z};
    d.oldTurnSpeed = {car.turnSpeed.x + car.frictionTurnSpeed.x, car.turnSpeed.y + car.frictionTurnSpeed.y,
                      car.turnSpeed.z + car.frictionTurnSpeed.z};
}

std::int32_t RemoveBonnetInPedCollision(const VehiclePhysicsState& car, CarDamageState& d, const CarDamageWorld& world,
                                        CarDamageEvents& events) {
    if (!Present(d, CarNode::kBonnet)) {
        return -2;
    }
    const std::uint32_t status = d.manager.GetDoorStatus(CarDoorId::kBonnet);
    if (status != 1 && status != 3) {
        return -2;
    }
    const auto& bonnet = d.doors[CarDoorId::kBonnet];
    if (!(bonnet.openAngle * 0.4f < bonnet.angle)) {
        return -2;
    }
    const std::int32_t index = SpawnAndEmit(car, d, CarNode::kBonnet, 2, world, events);
    Emit(events, Kind::AudioEntity, 0x5D);
    Emit(events, Kind::ComponentVisibility, CarNode::kBonnet, 0);
    d.manager.SetDoorStatus(CarDoorId::kBonnet, 4);
    return index;
}

// 0x6A3440.
void FixCar(VehiclePhysicsState& car, CarDamageState& d, CarDamageEvents& events) {
    d.manager.ResetDamageStatus();
    if ((car.handling.modelFlags & 0x100u) != 0) { // m_pHandlingData +0xCC, TEST CH,1
        d.manager.SetDoorStatus(CarDoorId::kLeftFront, 4);
        d.manager.SetDoorStatus(CarDoorId::kRightFront, 4);
        d.manager.SetDoorStatus(CarDoorId::kLeftRear, 4);
        d.manager.SetDoorStatus(CarDoorId::kRightRear, 4);
    }
    car.vehicleFlags &= ~0x10000u; // bIsDamaged: byte +0x42A bit 0
    Emit(events, Kind::AllComponentsIntact);
    // m_aCarNodes[8..24]: CMatrix of the frame's modelling matrix, SetTranslate(own position).
    for (std::int32_t node = CarNode::kDoorRF; node < CarNode::kCount; ++node) {
        auto& n = d.nodes[static_cast<std::size_t>(node)];
        if (n.present) {
            const Vector3 position = n.frame.position;
            n.frame = {};
            n.frame.position = position;
        }
    }
    for (std::int32_t wheel = 0; wheel < 4; ++wheel) {
        d.manager.wheelStatus[static_cast<std::size_t>(wheel)] = 0; // SetWheelStatus (0x6C21A0)
    }
    // CBouncingPanel::ResetPanel on four entries of the three at +0x6AC; the fourth's frame id is
    // the low half of m_swingingChassis.m_fOpenAngle, which is not ported.
    for (auto& panel : d.panels) {
        ResetBouncingPanel(panel);
    }
}

// CBouncingPanel::ResetPanel, 0x6F4910. Keep axis, limit, rotation and rate unchanged.
void ResetBouncingPanel(CarBouncingPanel& panel) { panel.frameId = -1; }

// 0x6B7050.
void FixBike(VehiclePhysicsState& bike) {
    bike.vehicleFlags &= ~0x10000u;
    bike.bike.flags = static_cast<std::uint8_t>(bike.bike.flags & 0xBFu);
    bike.wheelStatus[0] = 0;
    bike.wheelStatus[1] = 0;
}

// 0x570C10..0x570F19 (CPlayerInfo::Process). The speed is CVector::Magnitude (0x4082C0): the
// squares summed and the root taken on the x87 stack, compared before any rounding to float.
void ProcessPlayerUpsideDown(PlayerUpsideDownState& player, std::uint32_t frameCounter, VehiclePhysicsState* vehicle,
                             CarDamageState* damage) {
    if ((frameCounter & 0x1Fu) != 0) {
        return;
    }
    bool counts = false;
    if (vehicle != nullptr && damage != nullptr && vehicle->matrix.up.z < 0.0f) {
        const Vector3& v = vehicle->moveSpeed;
        const double speed = std::sqrt(static_cast<double>(v.x) * v.x + static_cast<double>(v.y) * v.y +
                                       static_cast<double>(v.z) * v.z);
        counts = speed < static_cast<double>(std::bit_cast<float>(0x3D4CCCCDu)) && // 0.05 (0x858C28)
                 (damage->vehicleType == 0 || damage->vehicleType == 5) &&
                 (vehicle->physicalFlags & VehiclePhysicalFlag::kSubmergedInWater) == 0;
    }
    if (!counts) {
        player.timesUpsideDownInARow = 0;
    } else if (vehicle->matrix.up.z < -0.5f) {   // 0x858F40
        player.timesUpsideDownInARow += 2;
    } else {
        player.timesUpsideDownInARow += 1;
    }
    if (player.timesUpsideDownInARow <= 6 || vehicle == nullptr || damage == nullptr ||
        (vehicle->vehicleFlags & 0x200000u) == 0) { // bCanBeDamaged (+0x42A & 0x20)
        return;
    }
    vehicle->health = vehicle->health > 249.0f ? 249.0f : vehicle->health; // 0x865040
    if (damage->vehicleType == 0) {
        damage->manager.SetEngineStatus(225);
        damage->explosionVictim = -1;          // +0x928 = null
    }
}

}
