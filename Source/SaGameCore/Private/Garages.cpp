#include "Garages.h"

#include "GarageCamera.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

// CGarages / CGarage of gta_sa.exe 1.0 US (docs/notes/garages.ru.md). The arithmetic is single
// precision in the executable's order (x87 with PC=24); the comments give the address of each
// function and the places where gta-reversed differs from the executable.
namespace sa::garages {
namespace {

constexpr float kHalf = 0.5f;                       // 0x858B8C
constexpr float kDoorUpClosedAt = 0.4f;             // 0x858EE8
constexpr float kNearTargetSq = 64.0f;              // 0x859A44
constexpr float kFarFromCentreSq = 900.0f;          // 0x858978
constexpr float kInteriorZ = 950.0f;                // 0x858F4C
constexpr float kResprayRepairBelow = 970.0f;       // 0x859A40
constexpr float kRgbScale = 0.003921568859368563f;  // 0x859A3C, 1 / 255
constexpr float kChaseMargin = 10.0f;               // 0x85862C
constexpr float kFreezeOpenSq = 289.0f;             // 0x8599D8
constexpr float kHideoutNearSq = 12.25f;            // 0x8599C8
constexpr float kHideoutFarSq = 100.0f;             // 0x858628
constexpr float kDoorNearSq = 25.0f;                // 0x858FE8
constexpr float kHideoutCloseSq = 225.0f;           // 0x8599D4
constexpr float kHideoutCloseOnFootSq = 16.0f;      // 0x8599D0
constexpr float kHideoutAwaySq = 4900.0f;           // 0x8599CC
constexpr float kImpoundZMargin = 2.0f;             // 0x858CA0
constexpr float kImpoundNearSq = 3600.0f;           // 0x8599B8
constexpr float kImpoundFarSq = 4225.0f;            // 0x8599BC
constexpr float kHangarOpenSpeed = 0.0010999999940395355f;  // 0x8599AC
constexpr float kDoorOpenSpeed = 0.010999999940395355f;     // 0x8599A8
constexpr float kHangarCloseSpeed = 0.0013000000035390258f; // 0x8599B4
constexpr float kDoorCloseSpeed = 0.013000000268220901f;    // 0x8599B0
constexpr float kStaticSpeed = 0.009999999776482582f;       // 0x858C58
constexpr float kStaticSpeedSq = 9.999999747378752e-05f;    // 0x858FC4
constexpr float kTidyRange = 40.0f;                 // 0x858A10
constexpr float kThrowSpeed = 0.019999999552965164f; // 0x858B38
constexpr float kDoorSearchStart = 99999.8984375f;  // 0x85999C
constexpr float kLineUpStep = 4.0f;                 // 0x858B90
constexpr float kPackScale = 100.0f;                // 0x858628
constexpr float kRandToFloat = 3.0518509e-05f;      // 0x858C7C, 1 / 32767

constexpr std::int32_t kModelKart = 571;            // 0x23B
constexpr std::int32_t kModelMrWhoopee = 423;       // 0x1A7
constexpr std::int32_t kModelDetonator = 364;       // 0x16C
constexpr std::uint32_t kLowRider = 0x2000000;      // handling flag LOW_RIDER
constexpr std::uint32_t kStreetRacer = 0x4000000;   // handling flag STREET_RACER
constexpr std::uint32_t kHydraulicInst = 0x20000;   // VEHICLE_HANDLING_HYDRAULIC_INST
constexpr std::uint32_t kNosInst = 0x80000;         // VEHICLE_HANDLING_NOS_INST

// AddOne's comparisons as the executable makes them.
float Lesser(float a, float b) { return b <= a ? b : a; }
float Greater(float a, float b) { return a <= b ? b : a; }
float LesserLast(float sofar, float fourth) { return fourth <= sofar ? fourth : sofar; }
float GreaterLast(float sofar, float fourth) { return fourth < sofar ? sofar : fourth; }

// FUN_00420800: the greater value (max(1000, health) in the respray).
float Max(float a, float b) { return a < b ? b : a; }

// CVector::Normalise (0x59C910): a zero vector becomes (1, y, z).
Vector3 Normalised(Vector3 v) {
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(squared > 0.0f)) {
        v.x = 1.0f;
        return v;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    return {inverse * v.x, inverse * v.y, inverse * v.z};
}

// _ftol (0x821B40): truncation, the low byte stored.
std::int8_t Ftol8(float v) { return static_cast<std::int8_t>(static_cast<std::int32_t>(v)); }

float RandRange(GarageWorld& world, float a, float b) { // CGeneral::GetRandomNumberInRange (0x41BD90)
    const float r = static_cast<float>(static_cast<double>(world.Rand()) * static_cast<double>(kRandToFloat));
    return (b - a) * r + a;
}

float CentreDistSq(const Garage& g, Vector3 p) {
    const float dy = p.y - (g.front + g.back) * kHalf;
    const float dx = p.x - (g.right + g.left) * kHalf;
    return dx * dx + dy * dy;
}

bool PosInsideBox(const Garage& g, Vector3 p, float r, bool strict) {
    if (strict) {
        return g.left - r < p.x && p.x < r + g.right && g.front - r < p.y && p.y < r + g.back;
    }
    return g.left - r <= p.x && p.x <= r + g.right && g.front - r <= p.y && p.y <= r + g.back &&
           g.position.z - r <= p.z && p.z <= r + g.topZ;
}

// Money as CGarage::Update charges it: only a positive balance is charged, clamped at 0.
void Charge(std::int32_t& money, std::int32_t amount) {
    if (money > 0) {
        const std::int32_t left = money - amount;
        money = left < 0 ? 0 : left;
    }
}

} // namespace

void StoredCar::Write(std::uint8_t* out) const {
    std::memset(out, 0, kSize);
    std::memcpy(out + 0x00, &position.x, 4);
    std::memcpy(out + 0x04, &position.y, 4);
    std::memcpy(out + 0x08, &position.z, 4);
    std::memcpy(out + 0x0C, &handlingFlags, 4);
    std::memcpy(out + 0x10, &flags, 2);
    std::memcpy(out + 0x12, &model, 2);
    std::memcpy(out + 0x14, upgrades.data(), 30);
    std::memcpy(out + 0x32, colours.data(), 4);
    out[0x36] = radioStation;
    out[0x37] = extras[0];
    out[0x38] = extras[1];
    out[0x39] = bombType;
    out[0x3A] = static_cast<std::uint8_t>(remap);
    out[0x3B] = nitroBoosts;
    out[0x3C] = static_cast<std::uint8_t>(forward[0]);
    out[0x3D] = static_cast<std::uint8_t>(forward[1]);
    out[0x3E] = static_cast<std::uint8_t>(forward[2]);
    out[0x3F] = pad;
}

StoredCar StoredCar::Read(const std::uint8_t* in) {
    StoredCar c;
    std::memcpy(&c.position.x, in + 0x00, 4);
    std::memcpy(&c.position.y, in + 0x04, 4);
    std::memcpy(&c.position.z, in + 0x08, 4);
    std::memcpy(&c.handlingFlags, in + 0x0C, 4);
    std::memcpy(&c.flags, in + 0x10, 2);
    std::memcpy(&c.model, in + 0x12, 2);
    std::memcpy(c.upgrades.data(), in + 0x14, 30);
    std::memcpy(c.colours.data(), in + 0x32, 4);
    c.radioStation = in[0x36];
    c.extras = {in[0x37], in[0x38]};
    c.bombType = in[0x39];
    c.remap = static_cast<std::int8_t>(in[0x3A]);
    c.nitroBoosts = in[0x3B];
    c.forward = {static_cast<std::int8_t>(in[0x3C]), static_cast<std::int8_t>(in[0x3D]), static_cast<std::int8_t>(in[0x3E])};
    c.pad = in[0x3F];
    return c;
}

// CStoredCar::StoreCar (0x449760). The stored flags start at 1 for bullet proof (a 16-bit store),
// the other bits are or-ed into the low byte; bombType only for automobiles and bikes (else the
// slot keeps what it held, which a fresh slot has as 0).
StoredCar StoreCar(const VehicleSnapshot& v, const StoredCar& previous) {
    StoredCar c = previous;
    c.model = v.model;
    c.position = v.position;
    c.forward = {Ftol8(v.forward.x * kPackScale), Ftol8(v.forward.y * kPackScale), Ftol8(v.forward.z * kPackScale)};
    c.colours = v.colours;
    c.radioStation = v.radioStation;
    c.handlingFlags = v.handlingFlags;
    c.extras = v.extras;
    c.flags = v.bulletProof ? stored_flag::BulletProof : 0;
    if (v.fireProof) c.flags |= stored_flag::FireProof;
    if (v.explosionProof) c.flags |= stored_flag::ExplosionProof;
    if (v.collisionProof) c.flags |= stored_flag::CollisionProof;
    if (v.meleeProof) c.flags |= stored_flag::MeleeProof;
    if (v.upgradedStereo) c.flags |= stored_flag::UpgradedStereo;
    if (v.handlingFlags & kHydraulicInst) c.flags |= stored_flag::Hydraulics;
    if (v.handlingFlags & kNosInst) c.flags |= stored_flag::Nitro;
    if (v.automobileOrBike) c.bombType = static_cast<std::uint8_t>(v.bombType & 7);
    c.upgrades = v.upgrades;
    c.remap = v.remap;
    c.nitroBoosts = v.nitroBoosts;
    return c;
}

// CStoredCar::RestoreCar (0x447E40) without the creation: the forward is the packed bytes
// times 0.01, right = (forward.y, -forward.x, 0), up = (0, 0, 1).
RestoredCar RestoreCar(const StoredCar& c) {
    RestoredCar r;
    VehicleSnapshot& v = r.vehicle;
    v.model = c.model;
    v.position = c.position;
    v.forward = {static_cast<float>(static_cast<std::int32_t>(c.forward[0])) * kStaticSpeed,
                 static_cast<float>(static_cast<std::int32_t>(c.forward[1])) * kStaticSpeed,
                 static_cast<float>(static_cast<std::int32_t>(c.forward[2])) * kStaticSpeed};
    r.right = {v.forward.y, -v.forward.x, 0.0f};
    r.up = {0.0f, 0.0f, 1.0f};
    v.radioStation = c.radioStation;
    v.handlingFlags = c.handlingFlags;
    v.bombType = c.bombType & 7;
    v.bulletProof = (c.flags & stored_flag::BulletProof) != 0;
    v.fireProof = (c.flags & stored_flag::FireProof) != 0;
    v.explosionProof = (c.flags & stored_flag::ExplosionProof) != 0;
    v.collisionProof = (c.flags & stored_flag::CollisionProof) != 0;
    v.meleeProof = (c.flags & stored_flag::MeleeProof) != 0;
    v.upgradedStereo = (c.flags & stored_flag::UpgradedStereo) != 0;
    if (c.flags & stored_flag::Hydraulics) v.handlingFlags |= kHydraulicInst;
    if (c.flags & stored_flag::Nitro) v.handlingFlags |= kNosInst;
    v.upgrades = c.upgrades;
    v.remap = c.remap;
    v.nitroBoosts = c.nitroBoosts;
    v.colours = c.colours;
    v.extras = c.extras;
    return r;
}

Vector3 TransformPoint(const EntityShape& e, Vector3 v) {
    return {e.up.x * v.z + e.forward.x * v.y + e.right.x * v.x + e.position.x,
            e.up.y * v.z + e.right.y * v.x + e.forward.y * v.y + e.position.y,
            e.up.z * v.z + e.right.z * v.x + e.forward.z * v.y + e.position.z};
}

float CalcDistToGarageRectangleSquared(const Garage& g, float x, float y) {
    float dx;
    if (x < g.left) {
        dx = x - g.left;
    } else if (x <= g.right) {
        dx = 0.0f;
    } else {
        dx = x - g.right;
    }
    float dy;
    if (y < g.front) {
        dy = y - g.front;
    } else if (y <= g.back) {
        dy = 0.0f;
    } else {
        dy = y - g.back;
    }
    return dx * dx + dy * dy;
}

bool IsPointInsideGarage(const Garage& g, Vector3 p) {
    if (!(p.z >= g.position.z) || !(p.z <= g.topZ)) {
        return false;
    }
    const float ox = p.x - g.position.x;
    const float oy = p.y - g.position.y;
    const float a = ox * g.dirAx + oy * g.dirAy;
    if (!(a >= 0.0f) || !(a <= g.width)) {
        return false;
    }
    const float b = ox * g.dirBx + oy * g.dirBy;
    return b >= 0.0f && b <= g.height;
}

bool IsPointInsideGarage(const Garage& g, Vector3 p, float r) {
    if (!(g.position.z - r <= p.z) || !(r + g.topZ >= p.z)) {
        return false;
    }
    const float ox = p.x - g.position.x;
    const float oy = p.y - g.position.y;
    const float a = oy * g.dirAy + ox * g.dirAx;
    const float minus = -r;
    if (!(a >= minus) || !(a <= r + g.width)) {
        return false;
    }
    const float b = oy * g.dirBy + ox * g.dirBx;
    return b >= minus && b <= r + g.height;
}

bool IsEntityEntirelyInside3D(const Garage& g, const EntityShape& e, float r) {
    if (!PosInsideBox(g, e.position, r, false)) {
        return false;
    }
    for (const ColSphere& s : e.spheres) {
        if (!IsPointInsideGarage(g, TransformPoint(e, s.centre), r - s.radius)) {
            return false;
        }
    }
    return true;
}

bool IsEntityEntirelyOutside(const Garage& g, const EntityShape& e, float r) {
    if (PosInsideBox(g, e.position, r, true)) {
        return false;
    }
    for (const ColSphere& s : e.spheres) {
        if (IsPointInsideGarage(g, TransformPoint(e, s.centre), r + s.radius)) {
            return false;
        }
    }
    return true;
}

bool IsEntityTouching3D(const Garage& g, const EntityShape& e) {
    if (!PosInsideBox(g, e.position, e.boundRadius, false)) {
        return false;
    }
    for (const ColSphere& s : e.spheres) {
        if (IsPointInsideGarage(g, TransformPoint(e, s.centre), s.radius)) {
            return true;
        }
    }
    return false;
}

bool EntityHasASphereWayOutsideGarage(const Garage& g, const EntityShape& e, float r) {
    for (const ColSphere& s : e.spheres) {
        if (!IsPointInsideGarage(g, TransformPoint(e, s.centre), r + s.radius)) {
            return true;
        }
    }
    return false;
}

bool IsCarSprayable(const GarageVehicle& v) {
    if (v.lawEnforcement || v.subclass == 10) {
        return false;
    }
    switch (v.model) {
    case 431: // bus (0x1AF)
    case 407: // firetruk (0x197)
    case 416: // ambulan (0x1A0)
    case 437: // coach (0x1B5)
        return false;
    default:
        return true; // the executable also compares with -2, which no model has
    }
}

bool RightModTypeForThisGarage(std::uint8_t t, const GarageVehicle* v) {
    if (!v) {
        return false;
    }
    switch (t) {
    case type::LocoLowCo: return (v->modelHandlingFlags & kLowRider) != 0;
    case type::WheelArchAngels: return (v->modelHandlingFlags & kStreetRacer) != 0;
    case type::TransFender: return (v->modelHandlingFlags & (kLowRider | kStreetRacer)) == 0;
    default: return false;
    }
}

std::int32_t FindSafeHouseIndexForGarageType(std::uint8_t t) {
    switch (t) {
    case 17: return 1;
    case 18: return 2;
    case 24: return 3;
    case 25: return 4;
    case 26: return 5;
    case 27: return 6;
    case 28: return 7;
    case 29: return 8;
    case 30: return 9;
    case 31: return 10;
    case 32: return 11;
    case 33: return 12;
    case 34: return 13;
    case 35: return 14;
    case 39: return 15;
    case 40: return 16;
    case 41: return 17;
    case 42: return 18;
    case 45: return 19;
    default: return 0; // Ganton (16) included
    }
}

// The hideout types of CloseHideOutGaragesBeforeSave (0x44A170): the AT-400 hangar (44) is not
// one, the abandoned airport hangar (45) is.
bool IsHideOut(std::uint8_t t) {
    return (t >= 16 && t <= 18) || (t >= 24 && t <= 32) || (t >= 39 && t <= 42) || t == 45;
}

// ---- CGarages ---------------------------------------------------------------------------

void Garages::Init() {
    numGarages = 0;
    messageEnd = 0;
    messageStart = 0;
    playerInGarage = false;
    bombsAreFree = false;
    carsCollected = 0;
    bankVansCollected = 0;
    policeCarsCollected = 0;
    carTypesCollected = {};
    crushedCarId = -1;
    lastTimeHelpMessage = 0;
    lastGaragePlayerWasIn = -1;
    noResprays = false;
    for (auto& house : carsInSafehouse) {
        for (auto& car : house) {
            car.model = 0;
        }
    }
}

// CGarage::InitDoorsAtStart (0x447600).
void InitDoorsAtStart(Garage& g) {
    g.flags = static_cast<std::uint8_t>((g.flags & 0x39) | flag::DoorClosed);
    g.doorState = door::Closed;
    g.timeToOpen = 0;
    switch (g.type) {
    case 2: case 3: case 4: case 5:
        g.doorState = door::Open;
        g.doorPosition = 1.0f;
        break;
    case 0: case 13:
        break;
    default:
        if (g.type <= 45) {
            g.doorState = door::Closed;
            g.doorPosition = 0.0f;
        }
        break;
    }
}

void Garages::InitAfterRestart() {
    for (std::int32_t i = 0; i < numGarages; ++i) {
        Garage& g = garages[static_cast<std::size_t>(i)];
        g.type = g.originalType;
        InitDoorsAtStart(g);
    }
    noResprays = false;
    for (auto& house : carsInSafehouse) {
        for (auto& car : house) {
            car.model = 0;
        }
    }
}

std::int32_t Garages::AddOne(float x1, float y1, float z1, float frontX, float frontY, float x2, float y2, float z2,
                             std::uint8_t garageType, std::string_view name, std::uint32_t lineFlags) {
    Garage& g = garages[static_cast<std::size_t>(numGarages)];
    // The bounding box: the least of the three corners and the fourth (front + second - first).
    const float fourthX = (frontX + x2) - x1;
    const float fourthY = (frontY + y2) - y1;
    g.left = LesserLast(Lesser(Lesser(x1, frontX), x2), fourthX);
    g.right = GreaterLast(Greater(Greater(x1, frontX), x2), fourthX);
    g.front = LesserLast(Lesser(Lesser(y1, frontY), y2), fourthY);
    g.back = GreaterLast(Greater(Greater(y1, frontY), y2), fourthY);
    g.position = {x1, y1, z1};
    g.dirAx = frontX - x1;
    g.dirAy = frontY - y1;
    g.dirBx = x2 - x1;
    g.dirBy = y2 - y1;
    g.topZ = z2;
    g.width = std::sqrt(g.dirAx * g.dirAx + g.dirAy * g.dirAy);
    g.dirAx = g.dirAx / g.width;
    g.dirAy = g.dirAy / g.width;
    g.height = std::sqrt(g.dirBx * g.dirBx + g.dirBy * g.dirBy);
    g.dirBx = g.dirBx / g.height;
    g.dirBy = g.dirBy / g.height;
    g.type = garageType;
    g.originalType = garageType;
    g.name = {};
    // strncpy(name, 7): the eighth byte keeps what the zeroed array held.
    for (std::size_t i = 0; i < 7 && i < name.size() && name[i] != '\0'; ++i) {
        g.name[i] = name[i];
    }
    g.flags = static_cast<std::uint8_t>((lineFlags & 1) ? (g.flags | flag::DoorOpensUp) : (g.flags & ~flag::DoorOpensUp));
    g.flags = static_cast<std::uint8_t>((lineFlags & 2) ? (g.flags | flag::DoorGoesIn) : (g.flags & ~flag::DoorGoesIn));
    g.flags = static_cast<std::uint8_t>((lineFlags & 4) ? (g.flags | flag::CameraFollowsPlayer)
                                                        : (g.flags & ~flag::CameraFollowsPlayer));
    return numGarages++;
}

bool Garages::LoadGarageLine(std::string_view line) {
    std::string text(line);
    for (char& c : text) {
        if (c == ',' || static_cast<unsigned char>(c) < ' ') {
            c = ' ';
        }
    }
    // sscanf("%f %f %f %f %f %f %f %f %d %d %s") == 11, as strtof / strtol read the fields.
    float v[8];
    long flags = 0, garageType = 0;
    std::string name;
    const char* at = text.c_str();
    char* end = nullptr;
    for (float& f : v) {
        f = std::strtof(at, &end);
        if (end == at) return false;
        at = end;
    }
    flags = std::strtol(at, &end, 10);
    if (end == at) return false;
    at = end;
    garageType = std::strtol(at, &end, 10);
    if (end == at) return false;
    at = end;
    while (*at == ' ') ++at;
    while (*at != '\0' && *at != ' ') name.push_back(*at++);
    if (name.empty() || numGarages >= kMaxGarages) {
        return false;
    }
    AddOne(v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], static_cast<std::uint8_t>(garageType), name,
           static_cast<std::uint32_t>(flags));
    return true;
}

std::int16_t Garages::GetGarageNumberByName(std::string_view name) const {
    // _stricmp(m_anName, name).
    auto lower = [](std::string_view t) {
        std::string out;
        for (char ch : t) {
            if (ch == '\0') break;
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
        }
        return out;
    };
    const std::string wanted = lower(name);
    for (std::int32_t i = 0; i < numGarages; ++i) {
        const auto& n = garages[static_cast<std::size_t>(i)].name;
        if (lower(std::string_view(n.data(), n.size())) == wanted) {
            return static_cast<std::int16_t>(i);
        }
    }
    return -1;
}

// 0x4476D0 (body 0x1561690).
void Garages::ChangeGarageType(std::int16_t index, std::uint8_t t) {
    Garage& g = garages[static_cast<std::size_t>(index)];
    g.type = t;
    if (t >= 2 && t <= 5) {
        if (g.doorState == door::Closed) {
            g.doorState = door::Open;
            g.doorPosition = 1.0f;
        }
        return;
    }
    if (t == type::Burglary) {
        return;
    }
    g.doorState = door::Closed;
    g.doorPosition = 0.0f;
}

// 0x447CD0 (body 0x15677F0). gta-reversed opens a closes-on-touch garage whose door is not
// closed; the executable opens it only when it is closed.
void Garages::ActivateGarage(std::int16_t index) {
    Garage& g = garages[static_cast<std::size_t>(index)];
    g.flags = static_cast<std::uint8_t>(g.flags & ~flag::Inactive);
    if (g.type == type::ClosesOnTouch && g.doorState == door::Closed) {
        g.doorState = door::Opening;
    }
}

void Garages::DeActivateGarage(std::int16_t index) {
    Garage& g = garages[static_cast<std::size_t>(index)];
    g.flags = static_cast<std::uint8_t>(g.flags | flag::Inactive);
}

// 0x447C40 (body 0x1560BD0).
void Garages::SetTargetCarForMissionGarage(std::int16_t index, Handle vehicle) {
    Garage& g = garages[static_cast<std::size_t>(index)];
    g.targetCar = vehicle;
    if (vehicle != kNone && g.doorState == door::ClosedDroppedCar) {
        g.doorState = door::Closed;
    }
}

bool Garages::IsGarageOpen(std::int16_t index) const { return garages[static_cast<std::size_t>(index)].IsOpen(); }

bool Garages::IsGarageClosed(std::int16_t index) const {
    return garages[static_cast<std::size_t>(index)].doorState == door::Closed;
}

void Garages::OpenThisGarage(std::int16_t index) {
    Garage& g = garages[static_cast<std::size_t>(index)];
    if (g.doorState == door::Closed || g.doorState == door::Closing || g.doorState == door::ClosedDroppedCar) {
        g.doorState = door::Opening;
    }
}

void Garages::CloseThisGarage(std::int16_t index) {
    Garage& g = garages[static_cast<std::size_t>(index)];
    if (g.doorState == door::Open || g.doorState == door::Opening) {
        g.doorState = door::Closing;
    }
}

bool Garages::HasResprayHappened(std::int16_t index) {
    Garage& g = garages[static_cast<std::size_t>(index)];
    const bool happened = (g.flags & flag::UsedRespray) != 0;
    g.flags = static_cast<std::uint8_t>(g.flags & ~flag::UsedRespray);
    return happened;
}

bool Garages::HasCarBeenDroppedOffYet(std::int16_t index) const {
    return garages[static_cast<std::size_t>(index)].doorState == door::ClosedDroppedCar;
}

void Garages::AllRespraysCloseOrOpen(bool open) {
    for (std::int32_t i = 0; i < numGarages; ++i) {
        Garage& g = garages[static_cast<std::size_t>(i)];
        if (g.type == type::PayNSpray) {
            g.doorState = open ? door::Open : door::Closed;
        }
    }
}

void PlayerArrestedOrDied(Garage& g) {
    if (g.type == type::Invalid || g.type > 45) {
        return;
    }
    switch (g.type) {
    case 2: case 3: case 4: case 5: case 13:
        if (g.doorState == door::Closed || g.doorState == door::Closing || g.doorState == door::Opening) {
            g.doorState = door::Opening;
        }
        break;
    default:
        if (g.doorState != door::Closed && g.doorState < 4) {
            g.doorState = door::Closing;
        }
        break;
    }
}

// CGarages::PlayerArrestedOrDied (0x449E60): each garage, then the message stops.
void Garages::PlayerArrestedOrDied() {
    for (Garage& g : garages) {
        sa::garages::PlayerArrestedOrDied(g);
    }
    messageEnd = 0;
    messageStart = 0;
}

bool IsLawEnforcementVehicle(std::int32_t model) {
    switch (model) {
    case 427: case 430: case 432: case 433: case 490: case 523: case 528: case 596: case 597: case 598: case 599:
    case 601:
        return true;
    default:
        return false;
    }
}

std::int32_t FindGarageForObject(const Garages& garages, Vector3 p) {
    // The x87 runs at single precision (PC=24), so each operation rounds to float.
    std::int32_t found = -1;
    float best = 99999.9f; // 0x44A251
    for (std::int32_t i = 0; i < garages.numGarages; ++i) {
        const Garage& g = garages.garages[static_cast<std::size_t>(i)];
        if (!IsPointInsideGarage(g, p, 7.0f)) { // 0x40E00000
            continue;
        }
        // 0x44A2A5..0x44A346 in its order of operations.
        const float halfA = g.width * kHalf;
        const float aX = g.dirAx * halfA;
        const float aY = g.dirAy * halfA;
        const float cornerX = aX + g.position.x;
        const float cornerY = aY + g.position.y;
        const float cornerZ = halfA * 0.0f + g.position.z; // 0x858B50
        const float halfB = g.height * kHalf;
        const float bX = g.dirBx * halfB;
        const float bY = g.dirBy * halfB;
        const float centreX = bX + cornerX;
        const float centreY = bY + cornerY;
        const float centreZ = halfB * 0.0f + cornerZ;
        const float dx = p.x - centreX;
        const float dy = p.y - centreY;
        const float dz = p.z - centreZ;
        const float d = std::sqrt(dz * dz + dy * dy + dx * dx);
        if (d < best) {
            best = d;
            found = i;
        }
    }
    return found;
}

void BuildRotatedDoorMatrix(Matrix& m, float doorPosition) {
    const float angle = doorPosition * -1.5707963705062866f; // 0x859998
    const float s = static_cast<float>(std::sin(static_cast<double>(angle)));
    const float c = static_cast<float>(std::cos(static_cast<double>(angle)));
    const Vector3 up{-(s * m.forward.y), s * m.forward.x, c};
    // CVector::CrossProduct (0x59C730) of forward and up, in its operand order.
    const Vector3 f = m.forward;
    m.right = {up.z * f.y - f.z * up.y, f.z * up.x - up.z * f.x, f.x * up.y - up.x * f.y};
    m.up = up;
}

GarageDoorPose ProcessGarageDoorBehaviour(const Garage& g, const Matrix& object, Vector3 dummy, float minZ, float maxZ) {
    GarageDoorPose pose{object, false};
    // CGarages::FindDoorHeightForMI's expression: the box height minus 0.1 (0x858B1C).
    const float height = (maxZ - minZ) - 0.1f;
    if (g.flags & flag::DoorOpensUp) {
        pose.matrix.position.z = height * g.doorPosition * 0.48f + dummy.z; // 0x8599A4
        BuildRotatedDoorMatrix(pose.matrix, (g.flags & flag::DoorGoesIn) ? -g.doorPosition : g.doorPosition);
    } else if (g.type == type::HangarAt400) {
        pose.matrix.position.z = dummy.z - height * g.doorPosition;
    } else if (g.type == type::HangarAbandonedAirport) {
        pose.matrix.position.x = dummy.x - g.doorPosition * object.right.x * 14.0f; // 0x859030
    } else {
        pose.matrix.position.z = height * g.doorPosition * 0.9090908765792847f + dummy.z; // 0x8599A0
    }
    // 0x44A5F3: m_bUsesCollision = the DoorClosed flag (bit 6).
    pose.usesCollision = (g.flags & flag::DoorClosed) != 0;
    return pose;
}

bool SlideDoorOpen(Garage& g, float timeStep) {
    const float speed = (g.type == type::HangarAt400 || g.type == type::HangarAbandonedAirport) ? kHangarOpenSpeed
                                                                                               : kDoorOpenSpeed;
    g.doorPosition = timeStep * speed + g.doorPosition;
    if (g.doorPosition >= 1.0f) {
        g.doorPosition = 1.0f;
        return true;
    }
    return false;
}

bool SlideDoorClosed(Garage& g, float timeStep) {
    const float speed = (g.type == type::HangarAt400 || g.type == type::HangarAbandonedAirport) ? kHangarCloseSpeed
                                                                                               : kDoorCloseSpeed;
    g.doorPosition = g.doorPosition - timeStep * speed;
    if (g.doorPosition > 0.0f) {
        return false;
    }
    g.doorPosition = 0.0f;
    return true;
}

std::int32_t Garages::CountCarsInHideoutGarage(std::uint8_t t) const {
    std::int32_t n = 0;
    for (const StoredCar& c : carsInSafehouse[static_cast<std::size_t>(FindSafeHouseIndexForGarageType(t))]) {
        if (c.model != 0) {
            ++n;
        }
    }
    return n;
}

bool Garages::IsPointInAGarageCameraZone(Vector3 point) const {
    for (const Garage& g : garages) {
        if (g.type != type::Invalid && IsPointInsideGarage(g, point, 0.5f)) {
            return true;
        }
    }
    return false;
}

// 0x447B80 (body 0x156CC60). The same key while it shows restarts at most every 500 ms; the
// executable restarts a finished key only after its end time (gta-reversed: at the end time).
void Garages::TriggerMessage(std::string_view key, std::int16_t a, std::uint16_t time, std::int16_t b) {
    char text[8] = {};
    for (std::size_t i = 0; i < 7 && i < key.size(); ++i) {
        text[i] = key[i];
    }
    const bool same = std::strncmp(text, messageKey.data(), 8) == 0;
    if (same && now >= messageStart && now <= messageEnd) {
        if (now - messageStart <= 500) {
            return;
        }
        messageStart = now - 500;
    } else {
        std::memcpy(messageKey.data(), text, 8);
        messageStart = now;
    }
    messageEnd = messageStart + time;
    messageA = a;
    messageB = b;
}

bool Garages::MessageShowing(std::uint32_t timeMs) {
    if (timeMs < messageStart || timeMs >= messageEnd) {
        messageKey[0] = '\0';
        return false;
    }
    return true;
}

void Garages::CloseHideOutGaragesBeforeSave(GarageWorld& world) {
    for (std::int32_t i = 0; i < kMaxGarages; ++i) {
        Garage& g = garages[static_cast<std::size_t>(i)];
        if (!IsHideOut(g.type) || g.doorState == door::Closed) {
            continue;
        }
        g.doorState = door::Closed;
        auto& cars = carsInSafehouse[static_cast<std::size_t>(FindSafeHouseIndexForGarageType(g.type))];
        // CGarage::StoreAndRemoveCarsForThisHideOut (0x449900).
        for (auto& c : cars) c.model = 0;
        std::int32_t stored = 0;
        const auto pool = world.Vehicles();
        for (auto it = pool.rbegin(); it != pool.rend(); ++it) {
            const GarageVehicle* v = world.Vehicle(*it);
            if (!v || !IsPointInsideGarage(g, world.Shape(*it).position) || v->createdBy == 2) continue;
            if (stored < 4 && !EntityHasASphereWayOutsideGarage(g, world.Shape(*it), 1.0f)) {
                {
                auto& slot = cars[static_cast<std::size_t>(stored++)];
                slot = StoreCar(world.Snapshot(*it), slot);
            }
            }
            world.CancelPlayerEnteringCars(*it);
            world.RemoveVehicle(*it);
        }
        for (std::int32_t k = stored; k < 4; ++k) cars[static_cast<std::size_t>(k)].model = 0;
        // RemoveCarsBlockingDoorNotInside (0x449690): one car at most.
        const auto pool2 = world.Vehicles();
        for (auto it = pool2.rbegin(); it != pool2.rend(); ++it) {
            const GarageVehicle* v = world.Vehicle(*it);
            const EntityShape shape = world.Shape(*it);
            if (v && IsEntityTouching3D(g, shape) && !IsPointInsideGarage(g, shape.position) && !v->locked &&
                v->canBeDeleted) {
                world.RemoveVehicle(*it);
                break;
            }
        }
        g.doorPosition = 0.0f;
    }
}

std::vector<std::uint8_t> Garages::Save() const {
    std::vector<std::uint8_t> out;
    auto put = [&](const void* p, std::size_t n) {
        const auto* b = static_cast<const std::uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    };
    put(&numGarages, 4);
    out.push_back(bombsAreFree ? 1 : 0);
    out.push_back(respraysAreFree ? 1 : 0);
    out.push_back(noResprays ? 1 : 0);
    put(&carsCollected, 4);
    put(&bankVansCollected, 4);
    put(&policeCarsCollected, 4);
    put(carTypesCollected.data(), 16);
    put(&lastTimeHelpMessage, 4);
    // The executable writes the stored cars column by column: slot c of every safehouse.
    for (std::size_t c = 0; c < kCarsPerSafehouse; ++c) {
        for (std::size_t r = 0; r < kMaxSafehouses; ++r) {
            std::uint8_t raw[StoredCar::kSize];
            carsInSafehouse[r][c].Write(raw);
            put(raw, sizeof raw);
        }
    }
    // CSaveGarage (0x50 bytes, CopyGarageIntoSaveGarage 0x5D3020).
    for (std::int32_t i = 0; i < numGarages; ++i) {
        const Garage& g = garages[static_cast<std::size_t>(i)];
        std::uint8_t s[0x50];
        std::memcpy(s, saveRecords[static_cast<std::size_t>(i)].data(), sizeof s);
        s[0] = g.type;
        s[1] = g.doorState;
        s[2] = g.flags;
        std::memcpy(s + 0x04, &g.position, 12);
        std::memcpy(s + 0x10, &g.dirAx, 4);
        std::memcpy(s + 0x14, &g.dirAy, 4);
        std::memcpy(s + 0x18, &g.dirBx, 4);
        std::memcpy(s + 0x1C, &g.dirBy, 4);
        std::memcpy(s + 0x20, &g.topZ, 4);
        std::memcpy(s + 0x24, &g.width, 4);
        std::memcpy(s + 0x28, &g.height, 4);
        std::memcpy(s + 0x2C, &g.left, 4);
        std::memcpy(s + 0x30, &g.right, 4);
        std::memcpy(s + 0x34, &g.front, 4);
        std::memcpy(s + 0x38, &g.back, 4);
        std::memcpy(s + 0x3C, &g.doorPosition, 4);
        std::memcpy(s + 0x40, &g.timeToOpen, 4);
        for (std::size_t c = 0; c < g.name.size(); ++c) { // strcpy
            s[0x44 + c] = static_cast<std::uint8_t>(g.name[c]);
            if (g.name[c] == 0) {
                break;
            }
        }
        s[0x4C] = g.originalType;
        put(s, sizeof s);
    }
    return out;
}

bool Garages::Load(std::span<const std::uint8_t> block, GarageWorld* world) {
    constexpr std::size_t head = 39 + 4 * 20 * StoredCar::kSize;
    if (block.size() < head) {
        return false;
    }
    if (world) {
        CloseHideOutGaragesBeforeSave(*world);
    }
    std::int32_t count = 0;
    std::memcpy(&count, block.data(), 4);
    if (count < 0 || count > kMaxGarages || block.size() < head + static_cast<std::size_t>(count) * 0x50) {
        return false;
    }
    numGarages = count;
    bombsAreFree = block[4] != 0;
    respraysAreFree = block[5] != 0;
    noResprays = block[6] != 0;
    std::memcpy(&carsCollected, block.data() + 7, 4);
    std::memcpy(&bankVansCollected, block.data() + 11, 4);
    std::memcpy(&policeCarsCollected, block.data() + 15, 4);
    std::memcpy(carTypesCollected.data(), block.data() + 19, 16);
    std::memcpy(&lastTimeHelpMessage, block.data() + 35, 4);
    std::size_t at = 39;
    for (std::size_t c = 0; c < kCarsPerSafehouse; ++c) {
        for (std::size_t r = 0; r < kMaxSafehouses; ++r) {
            carsInSafehouse[r][c] = StoredCar::Read(block.data() + at);
            at += StoredCar::kSize;
        }
    }
    for (std::int32_t i = 0; i < count; ++i) {
        const std::uint8_t* s = block.data() + at;
        std::memcpy(saveRecords[static_cast<std::size_t>(i)].data(), s, 0x50);
        Garage& g = garages[static_cast<std::size_t>(i)];
        g.type = s[0];
        g.doorState = s[1];
        g.flags = s[2];
        std::memcpy(&g.position, s + 0x04, 12);
        std::memcpy(&g.dirAx, s + 0x10, 4);
        std::memcpy(&g.dirAy, s + 0x14, 4);
        std::memcpy(&g.dirBx, s + 0x18, 4);
        std::memcpy(&g.dirBy, s + 0x1C, 4);
        std::memcpy(&g.topZ, s + 0x20, 4);
        std::memcpy(&g.width, s + 0x24, 4);
        std::memcpy(&g.height, s + 0x28, 4);
        std::memcpy(&g.left, s + 0x2C, 4);
        std::memcpy(&g.right, s + 0x30, 4);
        std::memcpy(&g.front, s + 0x34, 4);
        std::memcpy(&g.back, s + 0x38, 4);
        std::memcpy(&g.doorPosition, s + 0x3C, 4);
        std::memcpy(&g.timeToOpen, s + 0x40, 4);
        std::memcpy(g.name.data(), s + 0x44, 8);
        g.originalType = s[0x4C];
        g.targetCar = kNone;
        at += 0x50;
    }
    messageEnd = 0;
    messageStart = 0;
    camShouldBeOutside = false;
    return true;
}

// ---- CGarage::Update ----------------------------------------------------------------------

namespace {

struct Ctx {
    Garages& s;
    GarageWorld& w;
    Garage& g;
    std::int32_t index;

    Vector3 Pos(Handle h) const { return w.Shape(h).position; }
    std::array<Handle, 2> Doors() const {
        // FUN_00449FF0 (FindDoorsWithGarage): the nearest two door objects to the garage centre.
        const auto doors = w.DoorsOf(index);
        std::vector<Vector3> positions;
        positions.reserve(doors.size());
        for (const auto& door : doors) {
            positions.push_back(door.second);
        }
        const std::array<std::int32_t, 2> found = FindDoorsWithGarage(g, positions);
        return {found[0] >= 0 ? doors[static_cast<std::size_t>(found[0])].first : kNone,
                found[1] >= 0 ? doors[static_cast<std::size_t>(found[1])].first : kNone};
    }
    void DoorAudio(std::int32_t event) {
        const Handle d = Doors()[0];
        if (d != kNone) {
            for (const auto& [h, p] : w.DoorsOf(index)) {
                if (h == d) {
                    w.DoorAudio(index, event, p);
                    break;
                }
            }
        }
    }
    // FUN_0044A660 (SlideDoorOpen) and FUN_0044A750 (SlideDoorClosed) with the door sound.
    bool SlideOpen() {
        const bool done = SlideDoorOpen(g, s.timeStep);
        DoorAudio(done ? 0xA0 : 0x9F);
        return done;
    }
    bool SlideClosed() {
        const bool done = SlideDoorClosed(g, s.timeStep);
        DoorAudio(done ? 0xA2 : 0xA1);
        return done;
    }
    bool PlayerOutside(float r) { // 0x448E50 (body 0x1569180)
        const Handle v = w.PlayerVehicle();
        return IsEntityEntirelyOutside(g, w.Shape(v != kNone ? v : w.PlayerPed()), r);
    }
    bool StaticPlayerCarInside() { // 0x44A830
        const Handle h = w.PlayerVehicle();
        const GarageVehicle* v = h != kNone ? w.Vehicle(h) : nullptr;
        if (!v || (v->vehicleType != 0 && v->vehicleType != 9) || w.PlayerLeavingCar()) {
            return false;
        }
        const Vector3 p = Pos(h);
        if (!(p.x >= g.left) || !(p.x <= g.right) || !(p.y >= g.front) || !(p.y <= g.back)) {
            return false;
        }
        const float sx = std::fabs(v->moveSpeed.x), sy = std::fabs(v->moveSpeed.y), sz = std::fabs(v->moveSpeed.z);
        if (!(sx <= kStaticSpeed) || !(sy <= kStaticSpeed) || !(sz <= kStaticSpeed)) {
            return false;
        }
        if (!(sx * sx + sy * sy + sz * sz <= kStaticSpeedSq)) {
            return false;
        }
        return IsEntityEntirelyInside3D(g, w.Shape(h), 0.0f);
    }
    // FUN_00449220 (ThrowCarsNearDoorOutOfGarage).
    void ThrowCars(Handle ignored) {
        const auto pool = w.Vehicles();
        for (auto it = pool.rbegin(); it != pool.rend(); ++it) {
            if (*it == ignored) continue;
            const EntityShape e = w.Shape(*it);
            if (!IsEntityTouching3D(g, e)) continue;
            for (const ColSphere& sphere : e.spheres) {
                if (!IsPointInsideGarage(g, TransformPoint(e, sphere.centre), 0.0f)) {
                    Vector3 d = Normalised({e.position.x - (g.right + g.left) * kHalf,
                                            e.position.y - (g.back + g.front) * kHalf, 0.0f});
                    GarageVehicle* v = w.Vehicle(*it);
                    if (v) {
                        const float zz = d.z * kThrowSpeed;
                        Vector3 sp = v->moveSpeed;
                        sp.x = d.x * kThrowSpeed * s.timeStep + sp.x;
                        sp.y = s.timeStep * d.y * kThrowSpeed + sp.y;
                        sp.z = zz * s.timeStep + sp.z;
                        v->moveSpeed = sp;
                        w.SetMoveSpeed(*it, sp);
                    }
                    break;
                }
            }
        }
    }
    // 0x4494F0 (body 0x156D610): a car touching the garage with a sphere not inside it.
    bool AnyCarBlockingDoor() {
        const auto pool = w.Vehicles();
        for (auto it = pool.rbegin(); it != pool.rend(); ++it) {
            const EntityShape e = w.Shape(*it);
            if (!IsEntityTouching3D(g, e)) continue;
            for (const ColSphere& sphere : e.spheres) {
                if (!IsPointInsideGarage(g, TransformPoint(e, sphere.centre), sphere.radius)) return true;
            }
        }
        return false;
    }
    // 0x449100 (body 0x1566680): another car, not wrecked, touching with a sphere inside.
    bool AnyOtherCarTouching(Handle ignored) {
        const auto pool = w.Vehicles();
        for (auto it = pool.rbegin(); it != pool.rend(); ++it) {
            if (*it == ignored) continue;
            const GarageVehicle* v = w.Vehicle(*it);
            if (v && v->wrecked) continue;
            const EntityShape e = w.Shape(*it);
            if (!IsEntityTouching3D(g, e)) continue;
            for (const ColSphere& sphere : e.spheres) {
                if (IsPointInsideGarage(g, TransformPoint(e, sphere.centre), sphere.radius)) return true;
            }
        }
        return false;
    }
    // 0x4495F0 (body 0x1561400).
    std::int32_t CountCarsWithCentreInside(Handle ignored) {
        std::int32_t n = 0;
        const auto pool = w.Vehicles();
        for (auto it = pool.rbegin(); it != pool.rend(); ++it) {
            if (*it != ignored && IsPointInsideGarage(g, Pos(*it))) ++n;
        }
        return n;
    }
    bool GarageEmpty() { // 0x44A9C0
        for (Handle h : w.EntitiesInCube({g.left, g.front, g.position.z}, {g.right, g.back, g.topZ})) {
            if (IsEntityTouching3D(g, w.Shape(h))) return false;
        }
        return true;
    }
    void RemoveCarsBlockingDoorNotInside() { // 0x449690
        const auto pool = w.Vehicles();
        for (auto it = pool.rbegin(); it != pool.rend(); ++it) {
            const GarageVehicle* v = w.Vehicle(*it);
            const EntityShape e = w.Shape(*it);
            if (v && IsEntityTouching3D(g, e) && !IsPointInsideGarage(g, e.position) && !v->locked && v->canBeDeleted) {
                w.RemoveVehicle(*it);
                return;
            }
        }
    }
    // 0x449900 and 0x449A50, the same code: the hideout and impound stores.
    void StoreAndRemove(std::array<StoredCar, 4>& cars, std::int32_t maxSlot) {
        for (auto& c : cars) c.model = 0;
        std::int32_t stored = 0;
        const auto pool = w.Vehicles();
        for (auto it = pool.rbegin(); it != pool.rend(); ++it) {
            const GarageVehicle* v = w.Vehicle(*it);
            if (!v || !IsPointInsideGarage(g, Pos(*it)) || v->createdBy == 2) continue;
            if (stored < std::min(maxSlot, 4) && !EntityHasASphereWayOutsideGarage(g, w.Shape(*it), 1.0f)) {
                {
                auto& slot = cars[static_cast<std::size_t>(stored++)];
                slot = StoreCar(w.Snapshot(*it), slot);
            }
            }
            w.CancelPlayerEnteringCars(*it);
            w.RemoveVehicle(*it);
        }
        for (std::int32_t k = stored; k < 4; ++k) cars[static_cast<std::size_t>(k)].model = 0;
    }
    // 0x448550 (body 0x156D8D0): every stored car restored, bImpounded cleared; true when all
    // four slots are empty afterwards.
    bool RestoreHideOut(std::array<StoredCar, 4>& cars) {
        for (StoredCar& c : cars) {
            if (c.model != 0 && w.CreateStoredCar(RestoreCar(c), false) != kNone) c.model = 0;
        }
        return std::all_of(cars.begin(), cars.end(), [](const StoredCar& c) { return c.model == 0; });
    }
    // 0x4485C0 (body 0x1561490): three slots, bImpounded set, placed on the road.
    bool RestoreImpound(std::array<StoredCar, 4>& cars) {
        for (std::size_t i = 0; i < 3; ++i) {
            StoredCar& c = cars[i];
            if (c.model == 0) continue;
            const Handle h = w.CreateStoredCar(RestoreCar(c), true);
            if (h == kNone) continue;
            w.PlaceOnRoadProperly(h);
            c.model = 0;
        }
        return cars[0].model == 0 && cars[1].model == 0 && cars[2].model == 0;
    }
    // 0x448330 (NeatlyLineUpStoredCars): the filled slots from the first, at most three, in a
    // row along A from the centre, 4 m apart, facing (A.y, -A.x).
    void NeatlyLineUp(std::array<StoredCar, 4>& cars) {
        const float ax = g.dirAx * g.width * kHalf, ay = g.dirAy * g.width * kHalf, az = g.width * 0.0f * kHalf;
        const float bx = g.dirBx * g.height * kHalf, by = g.height * g.dirBy * kHalf, bz = g.height * 0.0f * kHalf;
        const float cx = bx + (ax + g.position.x);
        const float cy = by + (ay + g.position.y);
        const float cz = bz + (az + (g.position.z + kHalf));
        const Vector3 n = Normalised({g.dirAx, g.dirAy, 0.0f});
        const float fx = n.y, fy = -n.x;
        const Vector3 step{n.x * kLineUpStep, n.y * kLineUpStep, n.z * kLineUpStep};
        const Vector3 start{cx - step.x, cy - step.y, cz - step.z};
        for (std::int32_t i = 0; i < 3 && cars[static_cast<std::size_t>(i)].model != 0; ++i) {
            StoredCar& c = cars[static_cast<std::size_t>(i)];
            const float k = static_cast<float>(i);
            c.position = {step.x * k + start.x, step.y * k + start.y, k * step.z + start.z};
            c.forward = {Ftol8(fx * kPackScale), Ftol8(fy * kPackScale), 0};
        }
    }
    void CallOffChase() {
        w.CallOffChaseForArea(g.left - kChaseMargin, g.front - kChaseMargin, g.right + kChaseMargin, g.back + kChaseMargin);
    }
    void ReleasePlayer() { // LAB_0044BBCC
        w.SetGarageControlsDisabled(false);
        w.SetPoliceBackOffGarage(false);
    }
    float PlayerVehicleDist() {
        const Vector3 p = Pos(w.PlayerVehicle());
        return CalcDistToGarageRectangleSquared(g, p.x, p.y);
    }
    std::int32_t HideoutLimit() const { return g.type != type::SafehouseGanton ? 4 : 2; }
};

} // namespace

void Garages::Update(GarageWorld& world, std::uint32_t timeMs, float step, std::uint32_t frame, Vector3 camera) {
    now = timeMs;
    timeStep = step;
    frameCounter = frame;
    oldGarageWeAreIn = garageWeAreIn;
    garageWeAreIn = -1;
    garageForHackAvoidFirstPerson = -1;
    camShouldBeOutside = false;
    for (std::int32_t i = 0; i < kMaxGarages; ++i) {
        if (garages[static_cast<std::size_t>(i)].type != type::Invalid) {
            UpdateGarage(world, i);
        }
    }
    if ((frame & 0xF) != 0xC) {
        return;
    }
    // The executable advances the index before it uses it (gta-reversed: after).
    if (++lastUpdatedGarage > 49) {
        lastUpdatedGarage = 0;
    }
    Garage& g = garages[lastUpdatedGarage];
    if (g.type == type::Invalid) {
        return;
    }
    const float dx = camera.x - g.left;
    const float dy = camera.y - g.front;
    const bool close = (dx >= 0.0f ? dx : -dx) <= kTidyRange && (dy >= 0.0f ? dy : -dy) <= kTidyRange;
    const auto pool = world.Vehicles();
    if (close) {
        // TidyUpGarageClose (0x449D10): wrecked automobiles and bikes touching the garage; with
        // the door not closed, only those with a sphere outside. Pool index 0 is never visited.
        for (std::size_t k = pool.size(); k-- > 0;) {
            const GarageVehicle* v = world.Vehicle(pool[k]);
            if (world.PoolSlot(pool[k]) == 0) continue;
            if (!v || (v->vehicleType != 0 && v->vehicleType != 9) || !v->wrecked) continue;
            const EntityShape e = world.Shape(pool[k]);
            if (!IsEntityTouching3D(g, e)) continue;
            bool outside = g.doorState == door::Closed;
            for (const ColSphere& s : e.spheres) {
                if (!IsPointInsideGarage(g, TransformPoint(e, s.centre), s.radius)) outside = true;
            }
            if (outside) world.RemoveVehicle(pool[k]);
        }
    } else {
        // TidyUpGarage (0x449C50): automobiles and bikes inside that are wrecked or upside down.
        for (std::size_t k = pool.size(); k-- > 0;) {
            const GarageVehicle* v = world.Vehicle(pool[k]);
            if (world.PoolSlot(pool[k]) == 0) continue;
            if (!v || (v->vehicleType != 0 && v->vehicleType != 9)) continue;
            const EntityShape e = world.Shape(pool[k]);
            if (IsPointInsideGarage(g, e.position) && (v->wrecked || e.up.z < kHalf)) world.RemoveVehicle(pool[k]);
        }
    }
}

void Garages::UpdateGarage(GarageWorld& w, std::int32_t index) {
    Garage& g = garages[static_cast<std::size_t>(index)];
    Ctx c{*this, w, g, index};

    // The camera: the player (or the kart he drives) entirely inside, the player's vehicle
    // partly inside, Mr Whoopee's position within half a metre of the box.
    if (g.type != type::Thirteen && g.doorState < 6 && w.PlayerPed() != kNone && !(g.flags & flag::CameraFollowsPlayer)) {
        const Handle vehicle = w.PlayerVehicle();
        Handle entity = w.PlayerPed();
        if (w.PlayerInVehicleFlag() && w.PlayerPedVehicle() != kNone) {
            const GarageVehicle* pv = w.Vehicle(w.PlayerPedVehicle());
            if (pv && pv->model == kModelKart) entity = w.PlayerPedVehicle();
        }
        if (IsEntityEntirelyInside3D(g, w.Shape(entity), 0.25f)) {
            camShouldBeOutside = true;
            garageWeAreIn = index;
        }
        if (vehicle != kNone) {
            if (!IsEntityEntirelyOutside(g, w.Shape(vehicle), 0.0f)) garageForHackAvoidFirstPerson = index;
            const GarageVehicle* v = w.Vehicle(vehicle);
            if (v && v->model == kModelMrWhoopee) {
                const Vector3 p = c.Pos(vehicle);
                if (g.left - kHalf < p.x && p.x < g.right + kHalf && g.front - kHalf < p.y && p.y < g.back + kHalf) {
                    camShouldBeOutside = true;
                    garageWeAreIn = index;
                }
            }
        }
    }
    if ((g.flags & flag::Inactive) && g.doorState == door::Closed) {
        return;
    }
    if (g.flags & flag::DoorOpensUp) {
        if ((g.doorState == door::Opening && g.doorPosition > kDoorUpClosedAt) || g.doorState == door::Open) {
            g.flags = static_cast<std::uint8_t>(g.flags & ~flag::DoorClosed);
        } else {
            g.flags = static_cast<std::uint8_t>(g.flags | flag::DoorClosed);
        }
    }

    const Handle pv = w.PlayerVehicle();
    auto TargetNearOpening = [&]() { // switchD_0044c20c_caseD_0
        if (w.PlayerVehicle() != g.targetCar || g.targetCar == kNone) return;
        if (c.PlayerVehicleDist() < kNearTargetSq) g.doorState = door::Opening;
    };
    auto OpenStep = [&]() { // switchD_0044bceb_caseD_3
        if (c.SlideOpen()) g.doorState = door::Open;
    };
    auto CloseStepToClosed = [&]() { // LAB_0044c69d
        if (c.SlideClosed()) g.doorState = door::Closed;
    };

    switch (g.type) {
    case type::OnlyTargetVehicle:
        switch (g.doorState) {
        case door::Closed: TargetNearOpening(); return;
        case door::Open:
            if (CentreDistSq(g, w.PlayerCoors()) <= kFarFromCentreSq) {
                const Handle t = g.targetCar;
                if (w.PlayerVehicle() == t || t == kNone) return;
                if (!IsEntityEntirelyInside3D(g, w.Shape(t), 0.0f)) return;
                const Handle v = w.PlayerVehicle();
                if (!IsEntityEntirelyOutside(g, w.Shape(v != kNone ? v : w.PlayerPed()), 2.0f)) return;
                w.SetGarageControlsDisabled(true);
                w.SetPoliceBackOffGarage(true);
                g.flags = static_cast<std::uint8_t>(g.flags & ~flag::LeaveCarInside);
                g.doorState = door::Closing;
                return;
            }
            if ((frameCounter & 0x1F) != 0) return;
            if (g.targetCar != kNone && IsEntityTouching3D(g, w.Shape(g.targetCar))) return;
            g.flags |= flag::LeaveCarInside;
            g.doorState = door::Closing;
            return;
        case door::Closing:
            if (g.targetCar != kNone) c.ThrowCars(g.targetCar);
            if (!c.SlideClosed()) return;
            if (g.flags & flag::LeaveCarInside) {
                g.doorState = door::Closed;
                return;
            }
            if (g.targetCar != kNone) {
                g.doorState = door::ClosedDroppedCar;
                w.DestroyVehicleAndDriverAndPassengers(g.targetCar);
                g.targetCar = kNone;
            } else {
                g.doorState = door::Closed;
            }
            c.ReleasePlayer();
            return;
        case door::Opening: OpenStep(); return;
        default: break;
        }
        [[fallthrough]];
    case type::BombShopTimed:
    case type::BombShopEngine:
    case type::BombShopRemote:
        switch (g.doorState) {
        case door::Closed: {
            if (now <= g.timeToOpen) return;
            if (g.type == type::BombShopRemote && !w.ModelLoaded(kModelDetonator)) {
                w.RequestModel(kModelDetonator, 2);
                return;
            }
            if (g.type == type::BombShopTimed) w.ReportFrontendAudio(0x12);
            else if (g.type == type::BombShopEngine) w.ReportFrontendAudio(0x13);
            else if (g.type == type::BombShopRemote) w.ReportFrontendAudio(0x14);
            g.doorState = door::Opening;
            if (!bombsAreFree) Charge(w.PlayerMoney(), 500);
            const Handle v = w.PlayerVehicle();
            const GarageVehicle* gv = v != kNone ? w.Vehicle(v) : nullptr;
            if (gv && (gv->vehicleType == 0 || gv->vehicleType == 9)) {
                w.SetBomb(v, static_cast<std::uint8_t>((g.type - 1) & 7), w.PlayerPed());
                if (g.type == type::BombShopRemote) w.GivePlayerDetonator();
                w.IncrementStat(0x7F, 10.0f);
            }
            const std::uint16_t mode = w.PadMode();
            if (g.type == type::BombShopTimed) {
                if (mode < 3) w.HelpMessage("GA_6");
                else if (mode == 3) w.HelpMessage("GA_6B");
            } else if (g.type == type::BombShopEngine) {
                if (mode < 3) w.HelpMessage("GA_7");
                else if (mode == 3) w.HelpMessage("GA_7B");
            } else if (g.type == type::BombShopRemote) {
                w.HelpMessage("GA_8");
            }
            return;
        }
        case door::Open:
            if (c.StaticPlayerCarInside() && pv != kNone) {
                const GarageVehicle* gv = w.Vehicle(pv);
                if (gv && gv->subclass != 9 && gv->subclass != 10) {
                    if ((w.Bomb(pv) & 7) != 0) {
                        TriggerMessage("GA_5", -1, 4000, -1);
                        g.doorState = door::WaitingPlayerToExit;
                        w.ReportFrontendAudio(0x11);
                        return;
                    }
                    if (!bombsAreFree && w.PlayerMoney() < 500) {
                        TriggerMessage("GA_4", -1, 4000, -1);
                        g.doorState = door::WaitingPlayerToExit;
                        w.ReportFrontendAudio(0xE);
                        return;
                    }
                    g.doorState = door::Closing;
                    w.SetGarageControlsDisabled(true);
                    w.SetPoliceBackOffGarage(true);
                    return;
                }
            }
            return;
        case door::Closing:
            if (pv != kNone) c.ThrowCars(pv);
            if (c.SlideClosed()) {
                g.doorState = door::Closed;
                g.timeToOpen = now + 2000;
            }
            if (g.type == type::BombShopRemote) w.RequestModel(kModelDetonator, 2);
            return;
        case door::Opening:
            if (c.SlideOpen()) g.doorState = door::WaitingPlayerToExit;
            if (g.doorPosition > kHalf) {
                c.ReleasePlayer();
            }
            return;
        case door::WaitingPlayerToExit:
            if (c.PlayerOutside(0.0f)) g.doorState = door::Open;
            return;
        default: return;
        }

    case type::PayNSpray: {
        if (w.PlayerCoors().z >= kInteriorZ) return;
        switch (g.doorState) {
        case door::Closed: {
            if (noResprays) return;
            if (now <= g.timeToOpen) {
                c.CallOffChase();
                return;
            }
            g.doorState = door::Opening;
            bool repaired = false;
            const bool hadWanted = w.WantedLevel() != 0;
            if (hadWanted) {
                repaired = true;
                w.ClearWantedLevelAndGoOnParole();
            }
            bool newColour = hadWanted;
            const Handle v = w.PlayerVehicle();
            const GarageVehicle* gv = v != kNone ? w.Vehicle(v) : nullptr;
            if (gv && (gv->vehicleType == 0 || gv->vehicleType == 9)) {
                if (w.Health(v) < kResprayRepairBelow) repaired = true;
                w.SetHealth(v, Max(1000.0f, w.Health(v)));
                w.ClearBurnTimer(v, gv->vehicleType == 0);
                w.Fix(v);
                w.IncrementStat(0x8A, 1.0f);
                if (w.Shape(v).up.z < 0.0f) w.FlipUpright(v);
                newColour = false;
                if (!gv->shouldNotChangeColour && w.GetRemapIndex(v) < 0) {
                    const auto colours = w.ChooseVehicleColour(gv->model);
                    if (colours != w.Colours(v)) newColour = true;
                    w.SetColours(v, colours);
                    w.SetRemap(v, -1);
                    if (newColour) {
                        for (int k = 0; k < 10; ++k) {
                            Vector3 p = c.Pos(v);
                            p.x = RandRange(w, -3.0f, 3.0f) + p.x;
                            p.y = RandRange(w, -3.0f, 3.0f) + p.y;
                            const float vz = RandRange(w, 0.0f, 0.05f);
                            w.RespraySmoke(p, {0.0f, 0.0f, vz}, colours[0]);
                        }
                    }
                }
                w.SetDirt(v, 0.0f);
                w.SetDisableParticles(v, false);
            }
            if (g.flags & flag::RespraysAlwaysFree) {
                TriggerMessage("GA_22", -1, 4000, -1);
            } else if (repaired && !respraysAreFree) {
                Charge(w.PlayerMoney(), 100);
                w.IncrementStat(0x10, 100.0f);
                TriggerMessage(hadWanted ? "GA_2" : "GA_XX", -1, 4000, -1);
            } else if (newColour) {
                TriggerMessage((w.Rand() & 1) ? "GA_15" : "GA_16", -1, 4000, -1);
            }
            g.flags |= flag::UsedRespray;
            if (w.PlayerVehicle() != kNone) w.SetHasBeenResprayed(w.PlayerVehicle());
            c.CallOffChase();
            return;
        }
        case door::Open: {
            if (noResprays) return;
            if (!c.StaticPlayerCarInside()) {
                if (!c.PlayerOutside(0.0f)) {
                    w.SetPoliceBackOffGarage(true);
                    lastGaragePlayerWasIn = index;
                } else if (index == lastGaragePlayerWasIn) {
                    w.SetPoliceBackOffGarage(false);
                }
            } else {
                const GarageVehicle* gv = w.Vehicle(w.PlayerVehicle());
                if (!gv || !IsCarSprayable(*gv)) {
                    TriggerMessage(gv && gv->subclass == 10 ? "GA_1B" : "GA_1", -1, 4000, -1);
                    g.doorState = door::WaitingPlayerToExit;
                    w.ReportFrontendAudio(0xF);
                } else if (w.PlayerMoney() < 100 && !respraysAreFree) {
                    TriggerMessage("GA_3", -1, 4000, -1);
                    g.doorState = door::WaitingPlayerToExit;
                    w.ReportFrontendAudio(0xE);
                } else {
                    g.doorState = door::Closing;
                    w.SetGarageControlsDisabled(true);
                    w.SetDirt(w.PlayerVehicle(), 0.0f);
                }
                w.SetPoliceBackOffGarage(true);
                lastGaragePlayerWasIn = index;
            }
            if (w.PlayerVehicle() == kNone) return;
            if (c.PlayerVehicleDist() >= kNearTargetSq) return;
            c.CallOffChase();
            return;
        }
        case door::Closing:
            if (pv != kNone) c.ThrowCars(pv);
            if (c.SlideClosed()) {
                g.doorState = door::Closed;
                w.ReportFrontendAudio(0x10);
                g.timeToOpen = now + 2000;
                w.IncrementStat(0xB1, w.GetStat(0xB0));
                w.SetStat(0xB0, 0.0f);
            }
            if (w.PlayerVehicle() != kNone) {
                w.ClearBurnTimer(w.PlayerVehicle(), true); // +0x8E4 whatever the vehicle class
                w.SetDisableParticles(w.PlayerVehicle(), true);
            }
            c.CallOffChase();
            return;
        case door::Opening:
            if (c.SlideOpen()) g.doorState = door::WaitingPlayerToExit;
            if (g.doorPosition > kHalf) c.ReleasePlayer();
            return;
        case door::WaitingPlayerToExit:
            if (c.PlayerOutside(0.0f)) g.doorState = door::Open;
            return;
        default: return;
        }
    }

    case type::ClosesOnTouch:
        if (g.doorState == door::Open) {
            if (c.GarageEmpty()) g.doorState = door::Closing;
            return;
        }
        if (g.doorState == door::Closing) {
            if (c.SlideClosed()) g.doorState = door::Closed;
            if (!c.GarageEmpty()) g.doorState = door::Opening;
            return;
        }
        if (g.doorState == door::Opening) OpenStep();
        return;

    case type::OpenForTargetFreezePlayer:
    case type::CloseWithCarDontOpenAgain:
        switch (g.doorState) {
        case door::Closed:
            if (g.targetCar != kNone && w.PlayerVehicle() == g.targetCar && c.PlayerVehicleDist() < kFreezeOpenSq) {
                g.doorState = door::Opening;
            }
            return;
        case door::Open:
            if (CentreDistSq(g, w.PlayerCoors()) <= kFarFromCentreSq && g.targetCar != kNone) {
                if (g.targetCar != w.PlayerVehicle()) return;
                if (!c.StaticPlayerCarInside()) return;
                if (!c.AnyCarBlockingDoor()) {
                    w.SetGarageControlsDisabled(true);
                    w.SetPoliceBackOffGarage(true);
                    g.flags = static_cast<std::uint8_t>(g.flags & ~flag::LeaveCarInside);
                    g.doorState = door::Closing;
                }
                return;
            }
            g.flags |= flag::LeaveCarInside;
            g.doorState = door::Closing;
            return;
        case door::Closing:
            if (g.targetCar != kNone) c.ThrowCars(g.targetCar);
            if (!c.SlideClosed()) return;
            if (g.flags & flag::LeaveCarInside) {
                g.doorState = door::Closed;
                return;
            }
            if (g.targetCar != kNone) {
                g.doorState = door::ClosedDroppedCar;
                g.timeToOpen = now + 2000;
                g.targetCar = kNone;
            } else {
                g.doorState = door::Closed;
            }
            c.ReleasePlayer();
            return;
        case door::Opening: OpenStep(); return;
        case door::ClosedDroppedCar:
            if (g.type == type::OpenForTargetFreezePlayer && g.timeToOpen < now) g.doorState = door::Opening;
            return;
        default: return;
        }

    case type::ScriptOnlyOpen:
        if (g.doorState == door::Opening) OpenStep();
        return;

    case 16: case 17: case 18: case 24: case 25: case 26: case 27: case 28: case 29: case 30: case 31: case 32:
    case 39: case 40: case 41: case 42: case 44: case 45:
        switch (g.doorState) {
        case door::Closed: {
            if (w.PlayerCoors().z >= kInteriorZ) return;
            const Vector3 p = w.PlayerCoors();
            const float d = CalcDistToGarageRectangleSquared(g, p.x, p.y);
            if (d >= kHideoutNearSq) {
                if (d >= kHideoutFarSq) return;
                if (pv == kNone) return;
                const GarageVehicle* gv = w.Vehicle(pv);
                if (gv && gv->subclass == 10) return;
            }
            if (w.PlayerVehicle() == kNone || g.type == type::HangarAt400 ||
                CountCarsInHideoutGarage(g.type) < c.HideoutLimit()) {
                if (g.type != type::HangarAt400 &&
                    !c.RestoreHideOut(carsInSafehouse[static_cast<std::size_t>(FindSafeHouseIndexForGarageType(g.type))])) {
                    return;
                }
                g.doorState = door::Opening;
                return;
            }
            // The garage is full: GA_21 near a door, at most every 18 seconds.
            const auto doors = c.Doors();
            const Vector3 vp = c.Pos(w.PlayerVehicle());
            auto nearDoor = [&](Handle d0) {
                Vector3 dp{};
                for (const auto& [h, pos] : w.DoorsOf(index)) {
                    if (h == d0) dp = pos;
                }
                return (dp.x - vp.x) * (dp.x - vp.x) + (dp.y - vp.y) * (dp.y - vp.y) < kDoorNearSq;
            };
            bool near = doors[0] != kNone && nearDoor(doors[0]);
            if (!near) {
                if (doors[1] == kNone || !nearDoor(doors[1])) return;
            }
            if (now - lastTimeHelpMessage < 0x4651) return;
            const GarageVehicle* gv = w.Vehicle(w.PlayerVehicle());
            if (gv && (gv->appearance == 3 || gv->appearance == 5)) return;
            w.HelpMessage("GA_21");
            lastTimeHelpMessage = now;
            return;
        }
        case door::Open: {
            const Vector3 p = w.PlayerCoors();
            const float d = CalcDistToGarageRectangleSquared(g, p.x, p.y);
            const GarageVehicle* gv = pv != kNone ? w.Vehicle(pv) : nullptr;
            if ((d > kHideoutCloseSq || (d > kHideoutCloseOnFootSq && (pv == kNone || (gv && gv->subclass == 10)))) &&
                !c.AnyCarBlockingDoor()) {
                g.doorState = door::Closing;
                return;
            }
            if (pv != kNone && c.CountCarsWithCentreInside(pv) >= c.HideoutLimit() && c.PlayerOutside(0.25f)) {
                g.doorState = door::Closing;
                return;
            }
            if (d > kHideoutAwaySq) {
                g.doorState = door::Closing;
                c.RemoveCarsBlockingDoorNotInside();
            }
            return;
        }
        case door::Closing:
            c.SlideClosed();
            if (c.PlayerOutside(0.0f)) {
                if (g.doorPosition != 0.0f) return;
                g.doorState = door::Closed;
                if (g.type == type::HangarAt400) return;
                c.StoreAndRemove(carsInSafehouse[static_cast<std::size_t>(FindSafeHouseIndexForGarageType(g.type))], 4);
                return;
            }
            g.doorState = door::Opening;
            return;
        case door::Opening: OpenStep(); return;
        default: break;
        }
        [[fallthrough]];
    case type::ScriptControlled:
        if (g.doorState == door::Closing) {
            CloseStepToClosed();
            return;
        }
        if (g.doorState == door::Opening) OpenStep();
        return;

    case type::StayOpenWithCarInside:
        switch (g.doorState) {
        case door::Closed: TargetNearOpening(); return;
        case door::Open:
            if (CentreDistSq(g, w.PlayerCoors()) > kFarFromCentreSq && g.targetCar != kNone &&
                IsEntityEntirelyOutside(g, w.Shape(g.targetCar), 0.0f)) {
                g.flags |= flag::LeaveCarInside;
                g.doorState = door::Closing;
            }
            return;
        case door::Closing:
            if (g.targetCar != kNone) c.ThrowCars(g.targetCar);
            CloseStepToClosed();
            return;
        case door::Opening: OpenStep(); return;
        default: return;
        }

    case type::ScriptOpenFreezeWhenClosing:
        if (g.doorState == door::Open) {
            if (g.targetCar == kNone) return;
            if (!IsEntityEntirelyInside3D(g, w.Shape(g.targetCar), 0.0f)) return;
            if (c.AnyCarBlockingDoor()) return;
            if (!c.PlayerOutside(0.0f)) return;
            w.SetGarageControlsDisabled(true);
            g.flags = static_cast<std::uint8_t>(g.flags & ~flag::LeaveCarInside);
            g.doorState = door::Closing;
            return;
        }
        if (g.doorState == door::Closing) {
            if (!c.SlideClosed()) return;
            g.doorState = door::Closed;
            w.SetGarageControlsDisabled(false);
            return;
        }
        if (g.doorState == door::Opening) OpenStep();
        return;

    case type::ImpoundLs:
    case type::ImpoundSf:
    case type::ImpoundLv: {
        const Vector3 p = w.PlayerCoors();
        auto& cars = carsInSafehouse[static_cast<std::size_t>(FindSafeHouseIndexForGarageType(g.type))];
        if (g.doorState == door::Closed) {
            const float d = CalcDistToGarageRectangleSquared(g, p.x, p.y);
            const bool inside = w.PlayerCoors().z < g.topZ - kImpoundZMargin && g.position.z < w.PlayerCoors().z;
            if (d < kImpoundNearSq && inside) {
                c.NeatlyLineUp(cars);
                if (c.RestoreImpound(cars)) g.doorState = door::Open;
            }
        } else if (g.doorState < 3) {
            const float d = CalcDistToGarageRectangleSquared(g, p.x, p.y);
            const bool inside = w.PlayerCoors().z < g.topZ - kImpoundZMargin && g.position.z < w.PlayerCoors().z;
            if (d > kImpoundFarSq || !inside || g.doorState == door::Closing) {
                g.doorState = door::Closed;
                c.StoreAndRemove(cars, 3);
            }
        }
        return;
    }

    case type::LocoLowCo:
    case type::WheelArchAngels:
    case type::TransFender:
        switch (g.doorState) {
        case door::Closed: {
            const Handle v = w.PlayerVehicle();
            if (!RightModTypeForThisGarage(g.type, v != kNone ? w.Vehicle(v) : nullptr)) return;
            if (c.PlayerVehicleDist() < kNearTargetSq) g.doorState = door::Opening;
            return;
        }
        case door::Open: {
            if (CentreDistSq(g, w.PlayerCoors()) <= kFarFromCentreSq) return;
            if ((frameCounter & 0x1F) != 0) return;
            const Handle v = w.PlayerVehicle();
            if (RightModTypeForThisGarage(g.type, v != kNone ? w.Vehicle(v) : nullptr) &&
                IsEntityTouching3D(g, w.Shape(v))) {
                return;
            }
            if (c.AnyOtherCarTouching(kNone)) return;
            g.flags |= flag::LeaveCarInside;
            g.doorState = door::Closing;
            return;
        }
        case door::Closing:
            if (w.PlayerVehicle() != kNone) c.ThrowCars(w.PlayerVehicle());
            CloseStepToClosed();
            return;
        case door::Opening: OpenStep(); return;
        default: break;
        }
        [[fallthrough]];
    case type::Burglary:
        if (g.doorState == door::Open) {
            if (CentreDistSq(g, w.PlayerCoors()) <= kFarFromCentreSq) return;
            if (c.AnyOtherCarTouching(kNone)) return;
            g.doorState = door::Closing;
            return;
        }
        if (g.doorState == door::Closing) {
            if (w.PlayerVehicle() != kNone) c.ThrowCars(w.PlayerVehicle());
            CloseStepToClosed();
            return;
        }
        if (g.doorState == door::Opening) OpenStep();
        return;

    default:
        return;
    }
}

} // namespace sa::garages
