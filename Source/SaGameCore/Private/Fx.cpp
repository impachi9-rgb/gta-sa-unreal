#include "Fx.h"

#include "ClothesBuilder.h"
#include "IkChain.h"
#include "PedPhysicsInternal.h"

#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>

// Ported from gta_sa.exe 1.0 US; addresses next to each function. docs/notes/fx.ru.md.
namespace sa::fx {
namespace {

constexpr float B(std::uint32_t bits) { return std::bit_cast<float>(bits); }

constexpr float kOne256 = 0.00390625f;               // 0x859AA0
constexpr float kOne128 = 0.0078125f;                // 0x858B88
constexpr float kOne1000 = B(0x3A83126Fu);           // 0x858CDC: 0.001
constexpr float kOne64 = 0.015625f;                  // 0x85A7D4
constexpr float kOne255 = B(0x3B808081u);            // 0x859A3C
constexpr float kOne32767 = B(0x38000100u);          // 0x858C7C
constexpr float kRand1 = B(0x38D1B717u);             // 0x858FC4: 0.0001
constexpr float kRand2 = B(0x3951B717u);             // 0x85A7D0: 0.0002
constexpr float kTwoPi = B(0x40C90FD0u);             // 0x85A7C0: 6.28318
constexpr float kDegToRad = B(0x3C8EFA2Eu);          // 0x85A7BC
constexpr float kRadToTable = B(0x4222F983u);        // 0x85A778: 256 / 2 pi
constexpr float kQuarterTurn = 64.0f;                // 0x859A44
constexpr float kSinStep = B(0x3CC90FDBu);           // 0x859BBC: 2 pi / 256

// _ftol (0x821B40): truncation; out of range gives 0x80000000.
std::int32_t Ftol(float v) {
    if (!(v > -2147483648.0f && v < 2147483648.0f)) {
        return std::numeric_limits<std::int32_t>::min();
    }
    return static_cast<std::int32_t>(v);
}

std::uint8_t ByteOf(float v) { return static_cast<std::uint8_t>(Ftol(v) & 0xFF); }
std::uint16_t WordOf(float v) { return static_cast<std::uint16_t>(Ftol(v) & 0xFFFF); }

// (float)(rand() % 10000) * 0.0001: 0..1.
float RandUnit(FxWorld& world) { return static_cast<float>(world.Rand() % 10000) * kRand1; }
// (float)(rand() % 10000) * 0.0002 - 1: -1..1.
float RandSigned(FxWorld& world) { return static_cast<float>(world.Rand() % 10000) * kRand2 - 1.0f; }

float Length(const Vector3& v) {  // RwV3dLength (0x7EDAC0)
    std::array<float, 3> out{};
    return RwV3dNormalize(out, {v.x, v.y, v.z});
}

Vector3 Normalised(const Vector3& v) {  // RwV3dNormalize (0x7ED9B0)
    std::array<float, 3> out{};
    RwV3dNormalize(out, {v.x, v.y, v.z});
    return {out[0], out[1], out[2]};
}

// _rwV3dTransformVectors (0x7ED7D0) and _rwV3dTransformPoints (0x7ED670) for one vector.
Vector3 TransformVector(const Vector3& v, const AnimRwMatrix& m) {
    return {m.at.x * v.z + (m.up.x * v.y + v.x * m.right.x), m.at.y * v.z + (m.up.y * v.y + m.right.y * v.x),
            m.at.z * v.z + (m.up.z * v.y + m.right.z * v.x)};
}

Vector3 TransformPoint(const Vector3& v, const AnimRwMatrix& m) {
    return {(m.at.x * v.z + (m.up.x * v.y + v.x * m.right.x)) + m.pos.x,
            m.pos.y + (m.at.y * v.z + (m.up.y * v.y + m.right.y * v.x)),
            m.pos.z + (m.at.z * v.z + (m.up.z * v.y + m.right.z * v.x))};
}

AnimRwMatrix Identity() {
    AnimRwMatrix m;
    m.flags = 0x20003;
    return m;
}

struct SinTable {
    std::array<float, 256> values{};
    SinTable() {
        for (std::uint32_t i = 0; i < 256; ++i) {
            // fild i; fmul 2pi/256; fsin at precision control 24.
            const float x = static_cast<float>(static_cast<double>(i) * static_cast<double>(kSinStep));
            values[i] = static_cast<float>(std::sin(static_cast<double>(x)));
        }
    }
};

// ---- loading -----------------------------------------------------------------------------

struct Reader {
    std::string_view text;
    std::size_t position{};
    std::size_t line{};
    std::string error;

    // CFileMgr::ReadLine (0x5389B0, fgets of a text-mode file): one line without its end.
    bool Line(std::string_view& out) {
        if (position >= text.size()) {
            return false;
        }
        std::size_t end = text.find('\n', position);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        out = text.substr(position, end - position);
        if (!out.empty() && out.back() == '\r') {
            out.remove_suffix(1);
        }
        position = end + 1;
        ++line;
        return true;
    }
    bool Fail(const char* what) {
        if (error.empty()) {
            error = std::string(what) + " at line " + std::to_string(line);
        }
        return false;
    }
};

// sscanf's %s: the first word.
std::string_view Word(std::string_view line, std::size_t& at) {
    while (at < line.size() && std::isspace(static_cast<unsigned char>(line[at]))) {
        ++at;
    }
    const std::size_t start = at;
    while (at < line.size() && !std::isspace(static_cast<unsigned char>(line[at]))) {
        ++at;
    }
    return line.substr(start, at - start);
}

bool Field(Reader& r, std::string_view& value) {
    std::string_view line;
    if (!r.Line(line)) {
        return r.Fail("end of file");
    }
    std::size_t at = 0;
    Word(line, at);
    value = line.substr(at);
    return true;
}

bool FieldName(Reader& r, std::string_view& name, std::string_view& rest) {
    std::string_view line;
    if (!r.Line(line)) {
        return r.Fail("end of file");
    }
    std::size_t at = 0;
    name = Word(line, at);
    rest = line.substr(at);
    return true;
}

// "%s %f": the value as sscanf stores a float (through a double).
bool FloatField(Reader& r, float& out) {
    std::string_view value;
    if (!Field(r, value)) {
        return false;
    }
    const std::string text(value);
    out = static_cast<float>(std::strtod(text.c_str(), nullptr));
    return true;
}

bool IntField(Reader& r, std::int32_t& out) {
    std::string_view value;
    if (!Field(r, value)) {
        return false;
    }
    const std::string text(value);
    out = static_cast<std::int32_t>(std::strtol(text.c_str(), nullptr, 10));
    return true;
}

bool StringField(Reader& r, std::string& out) {
    std::string_view value;
    if (!Field(r, value)) {
        return false;
    }
    std::size_t at = 0;
    out = std::string(Word(value, at));
    return true;
}

bool Skip(Reader& r) {
    std::string_view line;
    return r.Line(line) || r.Fail("end of file");
}

// FxInterpInfoFloat_c::Load (0x5C16F0), FxInterpInfoU255_c::Load (0x5C18F0),
// FxInterpInfo32_c::Load (0x5C1B10), FxInterpInfo255_c::Load (0x5C1D30).
bool LoadInterp(Reader& r, InterpInfo& interp) {
    interp.floats.assign(interp.kind == InterpKind::Float ? interp.count : 0, {});
    interp.raw.assign(interp.kind == InterpKind::Float ? 0 : interp.count, {});
    for (std::int32_t i = 0; i < interp.count; ++i) {
        std::int32_t looped = 0, keys = 0;
        if (!Skip(r) || !Skip(r) || !IntField(r, looped) || !IntField(r, keys)) {
            return false;
        }
        interp.looped = static_cast<std::uint8_t>(looped) != 0;
        interp.numKeys = static_cast<std::int8_t>(keys);
        const std::int32_t n = interp.numKeys;
        if (i == 0) {
            interp.times.assign(n > 0 ? n : 0, 0);
        }
        if (interp.kind == InterpKind::Float) {
            interp.floats[i].assign(n > 0 ? n : 0, 0.0f);
        } else {
            interp.raw[i].assign(n > 0 ? n : 0, 0);
        }
        for (std::int32_t k = 0; k < n; ++k) {
            float time = 0.0f, value = 0.0f;
            if (!Skip(r) || !FloatField(r, time) || !FloatField(r, value)) {
                return false;
            }
            if (k < static_cast<std::int32_t>(interp.times.size())) {
                interp.times[k] = WordOf(time * 256.0f);
            }
            switch (interp.kind) {
            case InterpKind::Float: interp.floats[i][k] = value; break;
            case InterpKind::U255: interp.raw[i][k] = WordOf(value * 256.0f); break;
            case InterpKind::I1000: interp.raw[i][k] = WordOf(value * 1000.0f); break;
            case InterpKind::I128: interp.raw[i][k] = WordOf(value * 128.0f); break;
            }
        }
    }
    return true;
}

constexpr struct {
    std::uint16_t type;
    const char* name;
} kInfoNames[] = {
    {info::EmRate, "FX_INFO_EMRATE_DATA:"}, {info::EmSize, "FX_INFO_EMSIZE_DATA:"},
    {info::EmSpeed, "FX_INFO_EMSPEED_DATA:"}, {info::EmDir, "FX_INFO_EMDIR_DATA:"},
    {info::EmAngle, "FX_INFO_EMANGLE_DATA:"}, {info::EmLife, "FX_INFO_EMLIFE_DATA:"},
    {info::EmPos, "FX_INFO_EMPOS_DATA:"}, {info::EmWeather, "FX_INFO_EMWEATHER_DATA:"},
    {info::EmRotation, "FX_INFO_EMROTATION_DATA:"}, {info::Noise, "FX_INFO_NOISE_DATA:"},
    {info::Force, "FX_INFO_FORCE_DATA:"}, {info::Friction, "FX_INFO_FRICTION_DATA:"},
    {info::AttractPt, "FX_INFO_ATTRACTPT_DATA:"}, {info::AttractLine, "FX_INFO_ATTRACTLINE_DATA:"},
    {info::GroundCollide, "FX_INFO_GROUNDCOLLIDE_DATA:"}, {info::Wind, "FX_INFO_WIND_DATA:"},
    {info::Jitter, "FX_INFO_JITTER_DATA:"}, {info::RotSpeed, "FX_INFO_ROTSPEED_DATA:"},
    {info::Float, "FX_INFO_FLOAT_DATA:"}, {info::Underwater, "FX_INFO_UNDERWATER_DATA:"},
    {info::Colour, "FX_INFO_COLOUR_DATA:"}, {info::Size, "FX_INFO_SIZE_DATA:"},
    {info::SpriteRect, "FX_INFO_SPRITERECT_DATA:"}, {info::HeatHaze, "FX_INFO_HEATHAZE_DATA:"},
    {info::Trail, "FX_INFO_TRAIL_DATA:"}, {info::Flat, "FX_INFO_FLAT_DATA:"}, {info::Dir, "FX_INFO_DIR_DATA:"},
    {info::AnimTex, "FX_INFO_ANIMTEX_DATA:"}, {info::ColourRange, "FX_INFO_COLOURRANGE_DATA:"},
    {info::SelfLit, "FX_INFO_SELFLIT_DATA:"}, {info::ColourBright, "FX_INFO_COLOURBRIGHT_DATA:"},
    {info::Smoke, "FX_INFO_SMOKE_DATA:"},
};

// FxInfoManager_c::Load (0x5C0B70) with FxInfoManager_c::AddFxInfo (0x4A7B00).
bool LoadInfos(Reader& r, std::int32_t version, InfoManager& manager) {
    std::int32_t count = 0;
    if (!Skip(r) || !IntField(r, count)) {
        return false;
    }
    manager.infos.clear();
    manager.movementOffset = -1;
    manager.renderOffset = -1;
    for (std::int32_t i = 0; i < count; ++i) {
        std::string_view name, rest;
        if (!FieldName(r, name, rest)) {
            return false;
        }
        Info info;
        bool known = false;
        for (const auto& entry : kInfoNames) {
            if (name == entry.name) {
                info.type = entry.type;
                known = true;
                break;
            }
        }
        if (!known || !InfoLayout(info.type, info.interp.kind, info.interp.count)) {
            return r.Fail("unknown FX info");
        }
        if ((info.type & 0xF000) > 0x1000 && version > 0) {
            std::int32_t mode = 0;
            if (!IntField(r, mode)) {
                return false;
            }
            info.timeModeParticle = static_cast<std::uint8_t>(mode) != 0;
        }
        if (info.type == info::Size && version < 105) {
            info.interp.count = 2;
        }
        if (info.type != info::SelfLit && !LoadInterp(r, info.interp)) {  // FxInfoSelfLit_c::Load reads nothing
            return false;
        }
        if (!Skip(r)) {
            return false;
        }
        if ((info.type & 0x1000) == 0) {
            if ((info.type & 0x2000) != 0) {
                if (manager.movementOffset == -1) {
                    manager.movementOffset = static_cast<std::int8_t>(i);
                }
            } else if ((info.type & 0xC000) != 0 && manager.renderOffset == -1) {
                manager.renderOffset = static_cast<std::int8_t>(i);
            }
        }
        manager.infos.push_back(std::move(info));
    }
    if (manager.renderOffset == -1) {
        manager.renderOffset = static_cast<std::int8_t>(count);
    }
    if (manager.movementOffset == -1) {
        manager.movementOffset = manager.renderOffset;
    }
    return true;
}

// FxEmitterBP_c::Load (0x5C25F0) and FxPrimBP_c::Load (0x5C2010).
bool LoadEmitter(Reader& r, std::int32_t version, EmitterBP& e) {
    if (!Skip(r) || !StringField(r, e.name)) {
        return false;
    }
    std::string_view values;
    if (!Field(r, values)) {
        return false;
    }
    std::array<float, 12> m{};
    {
        const std::string text(values);
        const char* cursor = text.c_str();
        for (float& value : m) {
            char* end = nullptr;
            value = static_cast<float>(std::strtod(cursor, &end));
            cursor = end;
        }
    }
    constexpr std::array<float, 12> kIdentity{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    e.hasMatrix = m != kIdentity;
    if (e.hasMatrix) {
        for (std::size_t i = 0; i < 12; ++i) {
            e.matrix[i] = static_cast<std::int16_t>(WordOf(m[i] * 32767.0f));
        }
    }
    if (!StringField(r, e.textures[0])) {
        return false;
    }
    if (version > 101) {
        for (std::size_t i = 1; i < 4; ++i) {
            if (!StringField(r, e.textures[i])) {
                return false;
            }
        }
    } else {
        e.textures[1] = e.textures[2] = e.textures[3] = "NULL";
    }
    std::int32_t alpha = 0, src = 0, dst = 0;
    if (!IntField(r, alpha) || !IntField(r, src) || !IntField(r, dst)) {
        return false;
    }
    e.alphaOn = static_cast<std::uint8_t>(alpha) != 0;
    e.srcBlend = static_cast<std::uint8_t>(src);
    e.dstBlend = static_cast<std::uint8_t>(dst);
    if (!LoadInfos(r, version, e.infos)) {
        return false;
    }
    float lodStart = 0.0f, lodEnd = 0.0f;
    if (!FloatField(r, lodStart) || !FloatField(r, lodEnd)) {
        return false;
    }
    e.lodStart = WordOf(lodStart * 64.0f);
    e.lodEnd = WordOf(lodEnd * 64.0f);
    return true;
}

// CKeyGen::GetUppercaseKey (0x53CF30): the CRC-32 of the upper-cased name.
std::uint32_t UppercaseKey(std::string_view name) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (const char c : name) {
        std::uint8_t byte = static_cast<std::uint8_t>(c);
        if (byte >= 'a' && byte <= 'z') {
            byte = static_cast<std::uint8_t>(byte - 0x20);
        }
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return crc;
}

// FxManager_c::LoadFxSystemBP (0x5C1F50) and FxSystemBP_c::Load (0x5C05F0).
bool LoadSystem(Reader& r, SystemBP& s, std::int32_t& versionOut) {
    std::string_view versionLine;
    if (!r.Line(versionLine)) {
        return r.Fail("end of file");
    }
    const std::int32_t version = static_cast<std::int32_t>(std::strtol(std::string(versionLine).c_str(), nullptr, 10));
    versionOut = version;
    if (!Skip(r)) {
        return false;
    }
    if (version > 100 && !Skip(r)) {
        return false;
    }
    if (!StringField(r, s.name)) {
        return false;
    }
    s.nameKey = UppercaseKey(s.name);
    if (!FloatField(r, s.length)) {
        return false;
    }
    if (version < 106) {
        s.loopIntervalMin = s.loopLength = 0.0f;
    } else if (!FloatField(r, s.loopIntervalMin) || !FloatField(r, s.loopLength)) {
        return false;
    }
    std::int32_t playMode = 0;
    float cull = 0.0f;
    if (!IntField(r, playMode) || !FloatField(r, cull)) {
        return false;
    }
    s.playMode = static_cast<std::uint8_t>(playMode);
    s.cullDist = WordOf(cull * 256.0f);
    if (version > 103) {
        std::string_view values;
        if (!Field(r, values)) {
            return false;
        }
        const std::string text(values);
        const char* cursor = text.c_str();
        float v[4]{};
        for (float& value : v) {
            char* end = nullptr;
            value = static_cast<float>(std::strtod(cursor, &end));
            cursor = end;
        }
        // FxSystemBP_c::SetBoundingSphere (0x4AA200): only a positive radius makes one.
        s.hasSphere = v[3] > 0.0f;
        s.sphereCentre = {v[0], v[1], v[2]};
        s.sphereRadius = v[3];
    }
    std::int32_t prims = 0;
    if (!IntField(r, prims)) {
        return false;
    }
    const auto count = static_cast<std::int8_t>(prims);
    s.prims.assign(count > 0 ? count : 0, {});
    for (std::int32_t i = 0; i < count; ++i) {
        std::string_view name, rest;
        if (!FieldName(r, name, rest)) {
            return false;
        }
        if (name != "FX_PRIM_EMITTER_DATA:") {
            return r.Fail("a primitive that is not an emitter");
        }
        if (!Skip(r) || !LoadEmitter(r, version, s.prims[i])) {
            return false;
        }
        s.prims[i].hasFlat = s.prims[i].infos.Has(info::Flat);
        s.prims[i].hasHeatHaze = s.prims[i].infos.Has(info::HeatHaze);
    }
    if (version > 107 && !Skip(r)) {   // OMITTEXTURES
        return false;
    }
    if (version > 108 && !Skip(r)) {   // TXDNAME
        return false;
    }
    return true;
}

} // namespace

float FastSin(std::uint32_t index) {
    static const SinTable table;
    return table.values[index & 0xFF];
}

// Fx_c::RotateVecIntoVec (0x4A1660): vector in the frame whose up is direction.
Vector3 RotateVecIntoVec(const Vector3& vector, const Vector3& direction) {
    const float k1 = B(0x3ED93DD9u), k2 = B(0x3F10D1B7u), k3 = B(0x3F350481u);  // 0x85A77C..0x85A784
    Vector3 right{direction.y * k3 - direction.z * k2, direction.z * k1 - direction.x * k3,
                  direction.x * k2 - direction.y * k1};
    right = Normalised(right);
    AnimRwMatrix m;
    m.right = right;
    m.up = direction;
    m.at = {right.z * direction.y - right.y * direction.z, right.x * direction.z - right.z * direction.x,
            right.y * direction.x - right.x * direction.y};
    m.pos = {};
    return TransformVector(vector, m);
}

// Fx_c::RotateVecAboutVec (0x4A1780): vector turned by angle (radians) about axis.
Vector3 RotateVecAboutVec(const Vector3& v, const Vector3& a, float angle) {
    const float scaled = angle * kRadToTable;
    const float c = FastSin(static_cast<std::uint32_t>(Ftol(kQuarterTurn + scaled)));
    const float s = FastSin(static_cast<std::uint32_t>(Ftol(scaled)));
    const float t = 1.0f - c;
    const float txy = t * a.x * a.y;
    const float txz = a.z * a.x * t;
    const float tyz = t * a.z * a.y;
    const float sx = s * a.x;
    const float sy = s * a.y;
    const float sz = s * a.z;
    const float yy = a.y * a.y * t + c;
    const float zz = a.z * a.z * t + c;
    const float xx = a.x * a.x * t + c;
    Vector3 out;
    out.x = (xx * v.x + (txy - sz) * v.y) + (sy + txz) * v.z;
    out.y = ((sz + txy) * v.x + (tyz - sx) * v.z) + yy * v.y;
    out.z = ((txz - sy) * v.x + (sx + tyz) * v.y) + zz * v.z;
    return out;
}

bool FxWorld::SphereVisible(const Vector3&, float) { return true; }
bool FxWorld::WaterLevel(float, float, float, float&) { return false; }
void FxWorld::Unported(const char*) {}

bool InfoLayout(std::uint16_t type, InterpKind& kind, std::int8_t& count) {
    using K = InterpKind;
    struct Entry {
        std::uint16_t type;
        K kind;
        std::int8_t count;
    };
    // The constructors' Allocate (0x4A6A00 .. 0x4A67D0) and the members' classes.
    static constexpr Entry kLayouts[] = {
        {info::EmRate, K::Float, 1}, {info::EmSize, K::I1000, 7}, {info::EmSpeed, K::I1000, 2},
        {info::EmDir, K::I1000, 3}, {info::EmAngle, K::Float, 2}, {info::EmLife, K::U255, 2},
        {info::EmPos, K::Float, 3}, {info::EmWeather, K::Float, 4}, {info::EmRotation, K::Float, 2},
        {info::Noise, K::I1000, 1}, {info::Force, K::I1000, 3}, {info::Friction, K::I1000, 1},
        {info::AttractPt, K::I1000, 4}, {info::AttractLine, K::I1000, 7}, {info::GroundCollide, K::I1000, 3},
        {info::Wind, K::I1000, 1}, {info::Jitter, K::I1000, 1}, {info::RotSpeed, K::Float, 4},
        {info::Float, K::Float, 0}, {info::Underwater, K::U255, 0}, {info::Colour, K::U255, 4},
        {info::Size, K::I1000, 4}, {info::SpriteRect, K::I128, 4}, {info::HeatHaze, K::I128, 0},
        {info::Trail, K::U255, 2}, {info::Flat, K::Float, 9}, {info::Dir, K::Float, 3},
        {info::AnimTex, K::I1000, 1}, {info::ColourRange, K::U255, 7}, {info::SelfLit, K::U255, 0},
        {info::ColourBright, K::U255, 5}, {info::Smoke, K::U255, 8},
    };
    for (const Entry& e : kLayouts) {
        if (e.type == type) {
            kind = e.kind;
            count = e.count;
            return true;
        }
    }
    return false;
}

float InterpInfo::Key(std::int32_t curve, std::int32_t key) const {
    switch (kind) {
    case InterpKind::Float: return floats[curve][key];
    case InterpKind::U255: return static_cast<float>(raw[curve][key]) * kOne256;
    case InterpKind::I1000: return static_cast<float>(static_cast<std::int16_t>(raw[curve][key])) * kOne1000;
    case InterpKind::I128: return static_cast<float>(static_cast<std::int16_t>(raw[curve][key])) * kOne128;
    }
    return 0.0f;
}

void InterpInfo::GetVal(float* values, float time) const {
    const std::int32_t n = numKeys;
    if (n == 1) {
        for (std::int32_t i = 0; i < count; ++i) {
            values[i] = Key(i, 0);
        }
        return;
    }
    if (n <= 0) {
        return;  // never in effects.fxp; the executable would read before the keys
    }
    if (looped) {
        const float total = static_cast<float>(times[n - 1]) * kOne256;
        time = time - static_cast<float>(Ftol(time / total)) * total;
    }
    for (std::int32_t k = 1; k < n; ++k) {
        const float t1 = static_cast<float>(times[k]) * kOne256;
        if (time < t1) {
            const float t0 = static_cast<float>(times[k - 1]) * kOne256;
            for (std::int32_t i = 0; i < count; ++i) {
                const float v0 = Key(i, k - 1);
                values[i] = (Key(i, k) - v0) * ((time - t0) / (t1 - t0)) + v0;
            }
            return;
        }
    }
    for (std::int32_t i = 0; i < count; ++i) {
        values[i] = Key(i, n - 1);
    }
}

float InterpInfo::GetIntegral(std::int32_t c, float time, float span) const {
    const std::int32_t n = numKeys;
    const std::vector<float>& key = floats[c];
    if (n == 1) {
        return span * key[0];
    }
    float result = 0.0f;
    float start = time - span;
    std::int32_t i = 0;
    float startValue = 0.0f;
    bool found = false;
    for (; i < n; ++i) {
        const float ti = static_cast<float>(times[i]) * kOne256;
        if (start < ti) {
            if (i < 1) {
                startValue = key[i];
            } else {
                const float t0 = static_cast<float>(times[i - 1]) * kOne256;
                startValue = (key[i] - key[i - 1]) * ((start - t0) / (ti - t0)) + key[i - 1];
            }
            found = true;
            break;
        }
    }
    if (!found) {
        startValue = time;  // the executable leaves the time in the value register here
    }
    if (i == n) {
        return span * key[n - 1];
    }
    for (; i < n; ++i) {
        float ti = static_cast<float>(times[i]) * kOne256;
        if (ti == time) {
            const float half = (key[i] - startValue) * 0.5f;
            result = (ti - start) * (half + startValue) + result;
            break;
        }
        if (time <= ti) {
            if (time < ti) {
                // Before the first key the executable reads the key and the time before the
                // arrays; effects.fxp's curves of more than one key start at 0 and the emission rate asks for times
                // from 0 on, so the port takes the first key there.
                const std::int32_t previous = i > 0 ? i - 1 : 0;
                const float t0 = static_cast<float>(times[previous]) * kOne256;
                const float end = (key[i] - key[previous]) * ((time - t0) / (ti - t0)) + key[previous];
                const float half = (end - startValue) * 0.5f;
                ti = time;
                result = (ti - start) * (half + startValue) + result;
                break;
            }
        } else {
            result = (ti - start) * ((key[i] - startValue) * 0.5f + startValue) + result;
            start = ti;
            startValue = key[i];
        }
    }
    if (i == n) {
        const float last = static_cast<float>(times[n - 1]) * kOne256;
        result = (last - start) * ((key[n - 1] - startValue) * 0.5f + startValue) + result;
    }
    return result;
}

bool InfoManager::Has(std::uint16_t type) const {
    for (const Info& i : infos) {
        if (i.type == type) {
            return true;
        }
    }
    return false;
}

// FxInfoManager_c::ProcessEmissionInfo (0x4A4960) with EmissionInfo_t's defaults and the
// emission infos' GetValue (0x4A4B60 EmRate, 0x4A4CB0 EmSize, 0x4A4D90 EmSpeed, 0x4A4E50 EmDir,
// 0x4A4F20 EmAngle, 0x4A4FE0 EmLife, 0x4A50A0 EmPos, 0x4A5130 EmWeather, 0x4A5240 EmRotation).
void InfoManager::ProcessEmission(float currentTime, float timeStep, float length, bool useConst,
                                  EmissionInfo& e) const {
    e = {};
    e.count = timeStep * 10.0f;
    e.direction = {0.0f, 0.0f, 1.0f};
    e.life = 1.0f;
    e.windMax = 2.0f;
    e.rainMax = 2.0f;
    float v[16]{};
    for (std::int32_t i = 0; i < movementOffset && i < static_cast<std::int32_t>(infos.size()); ++i) {
        const Info& info = infos[i];
        if ((info.type & 0x1000) == 0) {
            continue;
        }
        info.interp.GetVal(v, currentTime);
        switch (info.type) {
        case info::EmRate:
            if (useConst) {
                e.count = v[0] * timeStep;
            } else {
                const float before = currentTime - timeStep;
                if (before < 0.0f) {
                    e.count = info.interp.GetIntegral(0, length, -before);
                    e.count = info.interp.GetIntegral(0, currentTime, before + timeStep) + e.count;
                } else {
                    e.count = info.interp.GetIntegral(0, currentTime, timeStep);
                }
            }
            break;
        case info::EmSize:
            e.radius = v[0];
            e.sizeMin = {v[1], v[3], v[5]};
            e.sizeMax = {v[2], v[4], v[6]};
            break;
        case info::EmSpeed: e.speed = v[0]; e.speedBias = v[1]; break;
        case info::EmDir: e.direction = {v[0], v[1], v[2]}; break;
        case info::EmAngle: e.angleMin = v[0]; e.angleMax = v[1]; break;
        case info::EmLife: e.life = v[0]; e.lifeBias = v[1]; break;
        case info::EmPos: e.position = {v[0], v[1], v[2]}; break;
        case info::EmWeather: e.windMin = v[0]; e.windMax = v[1]; e.rainMin = v[2]; e.rainMax = v[3]; break;
        case info::EmRotation: e.rotationMin = v[0]; e.rotationMax = v[1]; break;
        default: break;
        }
    }
}

// FxInfoManager_c::ProcessMovementInfo (0x4A4A10) and the movement infos' GetValue: Force
// (0x4A54E0), Friction (0x4A55E0), Wind (0x4A5AA0), Jitter (0x4A5BB0), RotSpeed (0x4A5D40),
// Float, Underwater.
void InfoManager::ProcessMovement(float currentTime, float lifeFraction, float timeStep, float length, bool,
                                  MovementInfo& m, const Weather& weather, FxWorld& world) const {
    m.rotation = {};
    m.hasFloat = m.hasUnderwater = false;
    float v[16]{};
    for (std::int32_t i = movementOffset; i < renderOffset && i < static_cast<std::int32_t>(infos.size()); ++i) {
        const Info& info = infos[i];
        if ((info.type & 0x2000) == 0) {
            continue;
        }
        const float t = info.timeModeParticle ? lifeFraction : currentTime / length;
        switch (info.type) {
        case info::Force:
            info.interp.GetVal(v, t);
            m.velocity.x = v[0] * timeStep + m.velocity.x;
            m.velocity.y = v[1] * timeStep + m.velocity.y;
            m.velocity.z = v[2] * timeStep + m.velocity.z;
            break;
        case info::Friction: {
            info.interp.GetVal(v, t);
            const double p = pedphys::PowDouble(v[0], timeStep * 50.0f);
            m.velocity.x = pedphys::MulPow(p, m.velocity.x);
            m.velocity.y = pedphys::MulPow(p, m.velocity.y);
            m.velocity.z = pedphys::MulPow(p, m.velocity.z);
            break;
        }
        case info::Wind: {
            info.interp.GetVal(v, t);
            const float w = v[0] * weather.wind * timeStep;
            m.velocity.x = w * weather.windDir.x + m.velocity.x;
            m.velocity.y = w * weather.windDir.y + m.velocity.y;
            m.velocity.z = w * weather.windDir.z + m.velocity.z;
            break;
        }
        case info::Jitter: {
            info.interp.GetVal(v, t);
            Vector3 n{RandSigned(world), 0.0f, 0.0f};
            n.y = RandSigned(world);
            n.z = RandSigned(world);
            n = Normalised(n);
            const float s = v[0] * timeStep;
            m.position.x = n.x * s + m.position.x;
            m.position.y = s * n.y + m.position.y;
            m.position.z = s * n.z + m.position.z;
            break;
        }
        case info::RotSpeed:
            info.interp.GetVal(v, t);
            m.rotation = {v[0], v[1], v[2], v[3]};
            break;
        case info::Float: m.hasFloat = true; break;
        case info::Underwater: m.hasUnderwater = true; break;
        case info::Noise: world.Unported("FX_INFO_NOISE_DATA"); break;
        case info::AttractPt: world.Unported("FX_INFO_ATTRACTPT_DATA"); break;
        case info::AttractLine: world.Unported("FX_INFO_ATTRACTLINE_DATA"); break;
        case info::GroundCollide: world.Unported("FX_INFO_GROUNDCOLLIDE_DATA"); break;
        default: break;
        }
    }
}

// FxInfoManager_c::ProcessRenderInfo (0x4A4A80) with RenderInfo_t's defaults and the render
// infos' GetValue: Colour (0x4A5F30), Size (0x4A6030), HeatHaze (0x4A6210), SelfLit (0x4A67C0),
// ColourBright (0x4A6860).
void InfoManager::ProcessRender(float currentTime, float lifeFraction, float, float length, bool, RenderInfo& r,
                                FxWorld& world) const {
    r.colour1 = {0xFF, 0xFF, 0xFF, 0xFF};
    r.sizeX = r.sizeY = B(0x3DCCCCCDu);
    r.colourType = 0;
    r.sizeXBias = r.sizeYBias = 0.0f;
    r.spriteTop = 0.5f;
    r.spriteBottom = -0.5f;
    r.spriteLeft = 0.5f;
    r.spriteRight = -0.5f;
    r.heatHaze = r.selfLit = r.flat = r.hasAnimTextures = false;
    r.trailMode = 0;
    r.hasDir = r.useVelocity = false;
    r.smokeType = -1;
    float v[16]{};
    for (std::int32_t i = renderOffset; i < static_cast<std::int32_t>(infos.size()); ++i) {
        const Info& info = infos[i];
        if ((info.type & 0xC000) == 0) {
            continue;
        }
        const float t = info.timeModeParticle ? lifeFraction : currentTime / length;
        switch (info.type) {
        case info::Colour:
            info.interp.GetVal(v, t);
            r.colour1 = {ByteOf(v[0]), ByteOf(v[1]), ByteOf(v[2]), ByteOf(v[3])};
            break;
        case info::ColourBright:
            info.interp.GetVal(v, t);
            r.colour1 = {ByteOf(v[0]), ByteOf(v[1]), ByteOf(v[2]), ByteOf(v[3])};
            r.colour2[3] = ByteOf(v[4]);
            r.colourType = 2;
            break;
        case info::Size:
            info.interp.GetVal(v, t);
            r.sizeX = v[0];
            r.sizeY = v[1];
            if (info.interp.count == 4) {
                r.sizeXBias = v[2];
                r.sizeYBias = v[3];
            } else {
                r.sizeXBias = r.sizeYBias = 0.0f;
            }
            break;
        case info::HeatHaze: r.heatHaze = true; break;
        case info::SelfLit: r.selfLit = true; break;
        case info::SpriteRect:  // FxInfoSpriteRect_c::GetValue (0x4A6140): +0x1C..+0x28
            info.interp.GetVal(v, t);
            r.spriteTop = v[0];
            r.spriteBottom = v[1];
            r.spriteLeft = v[2];
            r.spriteRight = v[3];
            break;
        case info::Trail:  // FxInfoTrail_c::GetValue (0x4A62B0): the time; screen space above 0.1
            info.interp.GetVal(v, t);
            r.trailTime = v[0];
            r.trailMode = 1;
            if (B(0x3DCCCCCDu) < v[1]) {
                r.trailMode = 2;
            }
            break;
        case info::Flat:  // the vtable's GetValue (0x4A63B0): the three axes, then RwMatrixUpdate
            info.interp.GetVal(v, t);
            r.flatRight = {v[0], v[1], v[2]};
            r.flatUp = {v[3], v[4], v[5]};
            r.flatAt = {v[6], v[7], v[8]};
            r.flat = true;
            break;
        case info::Dir:  // FxInfoDir_c::GetValue (0x4A64D0): shorter than 0.001 means the velocity
            info.interp.GetVal(v, t);
            r.direction = {v[0], v[1], v[2]};
            r.hasDir = true;
            if (Length(r.direction) < B(0x3A83126Fu)) {
                r.useVelocity = true;
            }
            break;
        case info::AnimTex: world.Unported("FX_INFO_ANIMTEX_DATA"); break;
        case info::ColourRange: world.Unported("FX_INFO_COLOURRANGE_DATA"); break;
        case info::Smoke: world.Unported("FX_INFO_SMOKE_DATA"); break;
        default: break;
        }
    }
}

AnimRwMatrix EmitterBP::GetRwMatrix() const {
    if (!hasMatrix) {
        return Identity();
    }
    AnimRwMatrix m;
    const auto f = [&](std::size_t i) { return static_cast<float>(matrix[i]) * kOne32767; };
    m.right = {f(0), f(1), f(2)};
    m.up = {f(3), f(4), f(5)};
    m.at = {f(6), f(7), f(8)};
    m.pos = {f(9), f(10), f(11)};
    m.flags = 0;
    return m;
}

std::int32_t Project::Find(std::string_view name) const {
    const std::uint32_t key = UppercaseKey(name);
    // FindFxSystemBP walks m_FxSystemBPs from its head, the system loaded last.
    for (std::int32_t i = static_cast<std::int32_t>(systems.size()) - 1; i >= 0; --i) {
        if (systems[i].nameKey == key) {
            return i;
        }
    }
    return -1;
}

bool LoadProject(std::string_view text, Project& project, std::string& error) {
    Reader r{text};
    project.systems.clear();
    std::string_view line;
    if (!r.Line(line) || !r.Line(line) || !r.Line(line)) {
        error = "effects.fxp is too short";
        return false;
    }
    std::size_t at = 0;
    std::string_view word = Word(line, at);
    while (word == "FX_SYSTEM_DATA:") {
        SystemBP system;
        if (!LoadSystem(r, system, project.version)) {
            error = r.error.empty() ? "FX system" : r.error;
            return false;
        }
        project.systems.push_back(std::move(system));
        if (!r.Line(line)) {
            break;
        }
        if (!r.Line(line)) {
            break;
        }
        at = 0;
        word = Word(line, at);
    }
    return true;
}

// ---- systems ------------------------------------------------------------------------------

AnimRwMatrix System::Composite() const {
    return hasParent ? RwMatrixMultiply(local, parent) : local;
}

void Manager::PushParticle(std::int32_t& head, std::int32_t& count, std::int32_t index) {
    // List_c::AddItem (0x4A8DF0): at the head.
    Particle& p = particles[index];
    p.prev = -1;
    p.next = head;
    if (head != -1) {
        particles[head].prev = index;
    }
    head = index;
    ++count;
}

void Manager::RemoveParticle(std::int32_t& head, std::int32_t& count, std::int32_t index) {
    // List_c::RemoveItem (0x4A8E30).
    Particle& p = particles[index];
    if (p.prev != -1) {
        particles[p.prev].next = p.next;
    } else {
        head = p.next;
    }
    if (p.next != -1) {
        particles[p.next].prev = p.prev;
    }
    p.prev = p.next = -1;
    --count;
}

void Manager::Init(const Project* p) {
    project = p;
    freeHead = -1;
    freeCount = 0;
    for (std::int32_t i = 0; i < kParticles; ++i) {
        particles[i] = {};
        PushParticle(freeHead, freeCount, i);
    }
    primHead.clear();
    primCount.clear();
    if (project) {
        for (const SystemBP& s : project->systems) {
            primHead.emplace_back(s.prims.size(), -1);
            primCount.emplace_back(s.prims.size(), 0);
        }
    }
    systems.clear();
    systemHead = -1;
    systemCount = 0;
}

std::int32_t Manager::GetParticle() {
    // FxManager_c::GetParticle (0x4A93C0): the pool's head.
    if (freeHead == -1) {
        return -1;
    }
    const std::int32_t index = freeHead;
    RemoveParticle(freeHead, freeCount, index);
    return index;
}

bool Manager::FreeUpParticle(FxWorld& world) {
    // FxManager_c::FreeUpParticle (0x4A9400): a random system (not one that must create) gives
    // up one particle. The executable loops until one does; the port stops after a bound.
    for (std::int32_t attempt = 0; attempt < 100000 && systemCount > 0; ++attempt) {
        std::int32_t steps = world.Rand() % systemCount;
        std::int32_t slot = systemHead;
        while (steps-- > 0 && slot != -1) {
            slot = systems[slot].next;
        }
        if (slot == -1 || (systems[slot].flags & 0x20) != 0) {
            continue;
        }
        const SystemBP& bp = project->systems[systems[slot].bp];
        for (std::size_t prim = 0; prim < bp.prims.size(); ++prim) {
            for (std::int32_t i = primHead[systems[slot].bp][prim]; i != -1; i = particles[i].next) {
                if (particles[i].system == slot) {
                    RemoveParticle(primHead[systems[slot].bp][prim], primCount[systems[slot].bp][prim], i);
                    PushParticle(freeHead, freeCount, i);
                    return true;
                }
            }
        }
    }
    world.Unported("FxManager_c::FreeUpParticle found no particle to free");
    return false;
}

std::int32_t Manager::Slot(Handle handle) const {
    if (handle < 0) {
        return -1;
    }
    const std::int32_t slot = handle & 0xFFFF;
    if (slot >= static_cast<std::int32_t>(systems.size()) || !systems[slot].used ||
        systems[slot].generation != static_cast<std::uint16_t>(handle >> 16)) {
        return -1;
    }
    return slot;
}

System* Manager::Get(Handle handle) {
    const std::int32_t slot = Slot(handle);
    return slot >= 0 ? &systems[slot] : nullptr;
}

const System* Manager::Get(Handle handle) const {
    const std::int32_t slot = Slot(handle);
    return slot >= 0 ? &systems[slot] : nullptr;
}

Handle Manager::Create(std::string_view name, const Vector3& point, const AnimRwMatrix* parent, bool ignoreBounds,
                       FxWorld& world) {
    // 0x4A9BE0 / 0x4A96B0: an identity matrix at the point.
    if (!project) {
        return -1;
    }
    const std::int32_t bp = project->Find(name);
    if (bp < 0) {
        return -1;
    }
    AnimRwMatrix m = Identity();
    m.pos = point;
    return Create(bp, m, parent, ignoreBounds, world);
}

Handle Manager::Create(std::int32_t bp, const AnimRwMatrix& transform, const AnimRwMatrix* parent,
                       bool ignoreBounds, FxWorld& world) {
    if (!project || bp < 0 || bp >= static_cast<std::int32_t>(project->systems.size())) {
        return -1;
    }
    const SystemBP& blueprint = project->systems[bp];
    // FxManager_c::ShouldCreate (0x4A9500).
    if (!ignoreBounds && blueprint.hasSphere) {
        const AnimRwMatrix m = parent ? RwMatrixMultiply(transform, *parent) : transform;
        const Vector3 centre = TransformPoint(blueprint.sphereCentre, m);
        if (!world.SphereVisible(centre, blueprint.sphereRadius)) {
            return -1;
        }
    }
    std::int32_t slot = -1;
    for (std::int32_t i = 0; i < static_cast<std::int32_t>(systems.size()); ++i) {
        if (!systems[i].used) {
            slot = i;
            break;
        }
    }
    if (slot == -1) {
        if (systems.size() >= 0xFFFF) {
            return -1;
        }
        slot = static_cast<std::int32_t>(systems.size());
        systems.emplace_back();
    }
    System& s = systems[slot];
    const std::uint16_t generation = static_cast<std::uint16_t>(s.generation + 1);
    s = {};
    s.generation = generation;
    s.used = true;
    // FxSystem_c::FxSystem_c (0x4AAF00) and Init (0x4AA750).
    s.bp = bp;
    s.local = transform;
    s.hasParent = parent != nullptr;
    if (parent) {
        s.parent = *parent;
    }
    s.flags = 0x04;  // z test on
    s.emission.assign(blueprint.prims.size(), 0.0f);
    s.enabled.assign(blueprint.prims.size(), 1);
    s.prev = -1;
    s.next = systemHead;
    if (systemHead != -1) {
        systems[systemHead].prev = slot;
    }
    systemHead = slot;
    ++systemCount;
    ++created;
    // Fx_c::GetFxQuality: the port runs at FX_QUALITY_HIGH or above (SetRateMult(1.0)).
    s.rateMult = WordOf(1.0f * 1000.0f);
    return slot | (static_cast<std::int32_t>(generation) << 16);
}

void Manager::Play(Handle handle, FxWorld& world) {
    System* s = Get(handle);
    if (!s) {
        return;
    }
    if (s->playStatus != 2) {
        s->currentTime = 0.0f;
        for (float& e : s->emission) {
            e = 0.0f;  // FxEmitter_c::Reset (0x4A2570)
        }
    }
    const SystemBP& bp = project->systems[s->bp];
    s->killStatus = 0;
    s->playStatus = 0;
    const float r = RandUnit(world);
    s->flags = static_cast<std::uint8_t>(s->flags & ~0x18);
    s->loopInterval = (bp.loopLength - bp.loopIntervalMin) * r + bp.loopIntervalMin;
}

void Manager::Stop(Handle handle) {
    if (System* s = Get(handle)) {
        s->playStatus = 1;
        s->currentTime = 0.0f;
        for (float& e : s->emission) {
            e = 0.0f;
        }
    }
}

void Manager::PlayAndKill(Handle handle, FxWorld& world) {
    Play(handle, world);
    if (System* s = Get(handle); s && project->systems[s->bp].playMode == 0) {
        s->killStatus = 1;
    }
}

void Manager::Kill(Handle handle) {
    Stop(handle);
    if (System* s = Get(handle)) {
        s->killStatus = 2;
    }
}

void Manager::SetOffsetPos(Handle handle, const Vector3& position) {
    if (System* s = Get(handle)) {
        s->local.pos = position;
    }
}

void Manager::SetConstTime(Handle handle, bool on, float time) {
    if (System* s = Get(handle)) {
        s->useConstTime = on;
        s->constTime = WordOf(time * 256.0f);
    }
}

void Manager::SetRateMult(Handle handle, float mult) {
    if (System* s = Get(handle)) {
        s->rateMult = WordOf(mult * 1000.0f);
    }
}

void Manager::SetTimeMult(Handle handle, float mult) {
    if (System* s = Get(handle)) {
        s->timeMult = WordOf(mult * 1000.0f);
    }
}

void Manager::SetVelAdd(Handle handle, const Vector3& velocity) {
    if (System* s = Get(handle)) {
        s->velAdd = velocity;
    }
}

void Manager::SetLocalParticles(Handle handle, bool on) {
    if (System* s = Get(handle)) {
        s->flags = static_cast<std::uint8_t>(on ? (s->flags | 0x02) : (s->flags & ~0x02));
    }
}

void Manager::SetMustCreatePrts(Handle handle, bool on) {
    if (System* s = Get(handle)) {
        s->flags = static_cast<std::uint8_t>(on ? (s->flags | 0x20) : (s->flags & ~0x20));
    }
}

void Manager::SetParentMatrix(Handle handle, const AnimRwMatrix& matrix) {
    if (System* s = Get(handle); s && s->hasParent) {
        s->parent = matrix;
    }
}

void Manager::DestroySystem(std::int32_t slot) {
    System& s = systems[slot];
    const SystemBP& bp = project->systems[s.bp];
    for (std::size_t prim = 0; prim < bp.prims.size(); ++prim) {
        std::int32_t i = primHead[s.bp][prim];
        while (i != -1) {
            const std::int32_t next = particles[i].next;
            if (particles[i].system == slot) {
                RemoveParticle(primHead[s.bp][prim], primCount[s.bp][prim], i);
                PushParticle(freeHead, freeCount, i);
            }
            i = next;
        }
    }
    if (s.prev != -1) {
        systems[s.prev].next = s.next;
    } else {
        systemHead = s.next;
    }
    if (s.next != -1) {
        systems[s.next].prev = s.prev;
    }
    --systemCount;
    s.used = false;
    s.prev = s.next = -1;
}

bool Manager::UpdateParticle(std::int32_t bpIndex, std::int32_t prim, float timeStep, Particle& p,
                             const Weather& weather, FxWorld& world) const {
    const System& s = systems[p.system];
    const SystemBP& bp = project->systems[bpIndex];
    const float dt = static_cast<float>(s.timeMult) * kOne1000 * timeStep;
    p.currentLife = dt + p.currentLife;
    if (p.totalLife <= p.currentLife) {
        return true;
    }
    p.position.x = dt * p.velocity.x + p.position.x;
    p.position.y = dt * p.velocity.y + p.position.y;
    p.position.z = dt * p.velocity.z + p.position.z;
    MovementInfo m;
    m.position = p.position;
    m.velocity = p.velocity;
    bp.prims[prim].infos.ProcessMovement(s.currentTime, p.currentLife / p.totalLife, dt, bp.length, false, m, weather,
                                         world);
    p.position = m.position;
    p.velocity = m.velocity;
    if (m.hasFloat || m.hasUnderwater) {
        float level = 0.0f;
        const bool found = world.WaterLevel(p.position.x, p.position.y, p.position.z, level);
        if (m.hasFloat && found && p.position.z < level) {
            p.position.z = level;
        }
        if (m.hasUnderwater && (!found || level < p.position.z)) {
            return true;
        }
    }
    const float r0 = m.rotation[0], r1 = m.rotation[1], r2 = m.rotation[2], r3 = m.rotation[3];
    const float randR = static_cast<float>(p.randR);
    const float multRot = static_cast<float>(p.multRotation);
    if ((r0 <= 0.0f && r1 <= 0.0f) || (r2 <= 0.0f && r3 <= 0.0f)) {
        if (0.0f < r0 || 0.0f < r1) {
            p.rotation = ((r1 - r0) * randR * kOne255 + r0) * multRot * dt * kOne255 + p.rotation;
            return false;
        }
        if (r2 <= 0.0f && r3 <= 0.0f) {
            return false;
        }
        const float v = ((r3 - r2) * randR * kOne255 + r2) * multRot;
        p.rotation = p.rotation - v * dt * kOne255;
        return false;
    }
    if (p.randR < 0x80) {
        p.rotation = ((r1 - r0) * randR * kOne128 + r0) * multRot * dt * kOne255 + p.rotation;
        return false;
    }
    const float v = ((r3 - r2) * (randR - 128.0f) * kOne128 + r2) * multRot;
    p.rotation = p.rotation - v * dt * kOne255;
    return false;
}

// FxEmitter_c::CreateParticle (0x4A2580).
std::int32_t Manager::CreateParticle(std::int32_t slot, std::int32_t prim, const EmissionInfo& e, AnimRwMatrix& m,
                                     const Vector3* velocity, float timeSince, const ParticleMult& mult,
                                     float brightness, bool local, const Weather& weather, FxWorld& world) {
    System& s = systems[slot];
    std::int32_t index = GetParticle();
    if (index == -1) {
        if ((s.flags & 0x20) == 0) {
            return -1;
        }
        FreeUpParticle(world);
        index = GetParticle();
        if (index == -1) {
            return -1;
        }
    }
    Particle& p = particles[index];
    const float lifeRand = RandSigned(world);
    p.currentLife = 0.0f;
    p.totalLife = (lifeRand * e.lifeBias + e.life) * mult.life;
    p.system = slot;
    for (std::size_t i = 0; i < 4; ++i) {
        p.multColour[i] = ByteOf(mult.colour[i] * 255.0f);
    }
    p.multSize = ByteOf(mult.size * 255.0f);
    p.multRotation = ByteOf(mult.rotation * 255.0f);
    p.localToSystem = local;
    p.randR = ByteOf(RandUnit(world) * 255.0f);
    p.randG = ByteOf(RandUnit(world) * 255.0f);
    p.randB = ByteOf(RandUnit(world) * 255.0f);
    p.brightness = ByteOf(brightness * 100.0f);
    const float rotationRand = RandUnit(world);
    p.rotZ = 0xFF;
    p.rotation = rotationRand * (e.rotationMax - e.rotationMin) + e.rotationMin;
    const EmitterBP& bp = project->systems[s.bp].prims[prim];
    if (p.localToSystem) {
        m = bp.GetRwMatrix();
    }
    float x, y, z;
    if (std::fabs(e.radius) < B(0x3A83126Fu)) {
        x = RandUnit(world) * (e.sizeMax.x - e.sizeMin.x) + e.sizeMin.x;
        y = RandUnit(world) * (e.sizeMax.y - e.sizeMin.y) + e.sizeMin.y;
        z = RandUnit(world) * (e.sizeMax.z - e.sizeMin.z) + e.sizeMin.z;
    } else {
        x = RandSigned(world);
        y = RandSigned(world);
        z = RandSigned(world);
        float scale = 1.0f / std::sqrt((z * z + y * y) + x * x);
        if (!(e.radius < 0.0f)) {
            scale = RandUnit(world) * scale;
        }
        scale = scale * e.radius;
        x = x * scale;
        y = y * scale;
        z = scale * z;
    }
    x = x + e.position.x;
    y = y + e.position.y;
    z = z + e.position.z;
    p.position.x = ((z * m.at.x + y * m.up.x) + x * m.right.x) + m.pos.x;
    p.position.y = ((z * m.at.y + y * m.up.y) + x * m.right.y) + m.pos.y;
    p.position.z = ((z * m.at.z + y * m.up.z) + x * m.right.z) + m.pos.z;
    if (velocity) {
        p.velocity = *velocity;
    } else {
        const float azimuth = RandUnit(world) * kTwoPi;
        const float low = e.angleMin * kDegToRad;
        const float pick = RandUnit(world);
        const float angle = ((e.angleMax * kDegToRad - low) * pick + low) * kRadToTable;
        const float sinA = FastSin(static_cast<std::uint32_t>(Ftol(angle)));
        const float z0 = azimuth * kRadToTable;
        const float cosZ = FastSin(static_cast<std::uint32_t>(Ftol(z0 + kQuarterTurn)));
        const Vector3 spread{cosZ * sinA, FastSin(static_cast<std::uint32_t>(Ftol(angle + kQuarterTurn))),
                             FastSin(static_cast<std::uint32_t>(Ftol(z0))) * sinA};
        const Vector3 in = e.direction.x <= 10.0f ? Normalised(e.direction) : p.position;
        const Vector3 direction = TransformVector(in, m);
        const Vector3 turned = RotateVecIntoVec(spread, direction);
        const float speed = RandSigned(world) * e.speedBias + e.speed;
        p.velocity = {turned.x * speed, turned.y * speed, turned.z * speed};
    }
    p.velocity.x = s.velAdd.x + p.velocity.x;
    p.velocity.y = s.velAdd.y + p.velocity.y;
    p.velocity.z = s.velAdd.z + p.velocity.z;
    UpdateParticle(s.bp, prim, timeSince, p, weather, world);
    PushParticle(primHead[s.bp][prim], primCount[s.bp][prim], index);
    return index;
}

// FxEmitter_c::CreateParticles (0x4A41E0).
void Manager::CreateParticles(std::int32_t slot, std::int32_t prim, float currentTime, float timeStep,
                              const Weather& weather, FxWorld& world) {
    System& s = systems[slot];
    const SystemBP& bp = project->systems[s.bp];
    const EmitterBP& emitter = bp.prims[prim];
    EmissionInfo e;
    emitter.infos.ProcessEmission(currentTime, timeStep, bp.length, s.useConstTime, e);
    const float rate = static_cast<float>(s.rateMult) * kOne1000;
    const float lodStart = static_cast<float>(emitter.lodStart) * kOne64;
    const float lodEnd = static_cast<float>(emitter.lodEnd) * kOne64;
    float visibility;
    if (s.cameraDistance < lodStart) {
        visibility = 1.0f;
    } else if (s.cameraDistance <= lodEnd) {
        visibility = 1.0f - (s.cameraDistance - lodStart) / (lodEnd - lodStart);
    } else {
        visibility = 0.0f;
    }
    float& intensity = s.emission[prim];
    intensity = e.count * visibility * rate + intensity;
    if (!(e.windMin <= weather.wind && weather.wind <= e.windMax && e.rainMin <= weather.rain &&
          weather.rain <= e.rainMax && 1.0f <= intensity)) {
        return;
    }
    const AnimRwMatrix composite = s.Composite();
    AnimRwMatrix m = RwMatrixMultiply(emitter.GetRwMatrix(), composite);
    const ParticleMult mult;
    for (std::int32_t i = 0; i < Ftol(s.emission[prim]); ++i) {
        const float since = static_cast<float>(i) / systems[slot].emission[prim] * timeStep;
        CreateParticle(slot, prim, e, m, nullptr, since, mult, B(0x3F99999Au), (systems[slot].flags & 0x02) != 0,
                       weather, world);
    }
    float& after = systems[slot].emission[prim];
    after = after - static_cast<float>(Ftol(after));
}

void Manager::AddParticle(Handle handle, const Vector3& position, const Vector3& velocity, float timeSince,
                          const ParticleMult& mult, float rotZ, float brightness, float lightMult, bool local,
                          const Weather& weather, FxWorld& world) {
    // 0x4AA44B: rand() & 0xFFFF as a percentage, against the quality's thinning (low: half of
    // the particles, medium: three in four). The rand is taken whatever the quality.
    const std::int32_t percent =
        Ftol(static_cast<float>(world.Rand() & 0xFFFF) * B(0x38000000u) * B(0x42C80000u));
    if ((fxQuality == 0 && percent < 0x32) || (fxQuality == 1 && percent < 0x19)) {
        return;
    }
    const std::int32_t slot = Slot(handle);
    if (slot < 0) {
        return;
    }
    // 0x4AA49F: brightness < lightMult (the FCOMP/JP pair takes "not below" as 1.0).
    float light = 1.0f;
    if (brightness < lightMult) {
        light = 1.0f - lightMult + brightness;
    }
    const System& s = systems[slot];
    const SystemBP& bp = project->systems[s.bp];
    for (std::size_t prim = 0; prim < bp.prims.size(); ++prim) {
        if (!systems[slot].enabled[prim]) {
            continue;
        }
        // FxEmitter_c::AddParticle (0x4A3EA0): the emission at time 0 and step 0, a matrix at the
        // position (times the system's parent matrix, not its local one), the emitter's matrix
        // on top, CreateParticle with the caller's velocity.
        const EmitterBP& emitter = bp.prims[prim];
        EmissionInfo e;
        emitter.infos.ProcessEmission(0.0f, 0.0f, bp.length, systems[slot].useConstTime, e);
        AnimRwMatrix at;
        at.pos = position;
        const AnimRwMatrix placed = systems[slot].hasParent ? RwMatrixMultiply(at, systems[slot].parent) : at;
        AnimRwMatrix m = RwMatrixMultiply(emitter.GetRwMatrix(), placed);
        const std::int32_t index = CreateParticle(slot, static_cast<std::int32_t>(prim), e, m, &velocity, timeSince,
                                                  mult, light, local, weather, world);
        if (index != -1 && !(rotZ < 0.0f)) {
            particles[index].rotZ = ByteOf(rotZ * 0.5f); // 0x4A3FFE
        }
    }
}

// FxSystem_c::Update (0x4AAF70): 1 when the system is to be destroyed.
std::uint8_t Manager::UpdateSystem(std::int32_t slot, const Vector3& camera, float timeStep, const Weather& weather,
                                   FxWorld& world) {
    System& s = systems[slot];
    if (s.killStatus == 3) {
        return 1;
    }
    if (s.killStatus == 2) {
        s.killStatus = 3;
        return 0;
    }
    const SystemBP& bp = project->systems[s.bp];
    const AnimRwMatrix composite = s.Composite();
    const float previous = s.cameraDistance;
    s.cameraDistance = Length({camera.x - composite.pos.x, camera.y - composite.pos.y, camera.z - composite.pos.z});
    const float cull = static_cast<float>(bp.cullDist) * kOne256;
    bool culled = false;
    if (bp.playMode != 0) {
        if (!(s.cameraDistance < cull)) {
            culled = true;
        } else if (bp.hasSphere) {
            // FxSystem_c::IsVisible (0x4AAF30): the bounding sphere in the world.
            if (!world.SphereVisible(TransformPoint(bp.sphereCentre, composite), bp.sphereRadius)) {
                culled = true;
            }
        }
    }
    if (!culled && s.playStatus == 0) {
        float dt = static_cast<float>(s.timeMult) * kOne1000 * timeStep;
        s.currentTime = s.useConstTime ? static_cast<float>(s.constTime) * kOne256 : dt + s.currentTime;
        if (bp.playMode == 2 && bp.loopIntervalMin > 0.0f) {
            if (s.currentTime > bp.length) {
                s.flags |= 0x08;
            }
            const float end = bp.length + s.loopInterval;
            if (end < s.currentTime) {
                s.currentTime = s.currentTime - end;
                const float r = RandUnit(world);
                s.flags = static_cast<std::uint8_t>(s.flags & ~0x08);
                s.loopInterval = (bp.loopLength - bp.loopIntervalMin) * r + bp.loopIntervalMin;
            }
        } else if (s.currentTime > bp.length) {
            switch (bp.playMode) {
            case 0: {
                const bool killing = s.killStatus == 1;
                Stop(slot | (static_cast<std::int32_t>(s.generation) << 16));
                if (killing) {
                    s.killStatus = 2;
                }
                break;
            }
            case 1: s.currentTime = bp.length; break;
            case 2: s.currentTime = s.currentTime - bp.length; break;
            case 3: Stop(slot | (static_cast<std::int32_t>(s.generation) << 16)); break;
            default: break;
            }
        }
        if ((s.flags & 0x10) != 0) {
            dt = dt + 0.25f;
        }
        for (std::int32_t prim = 0; prim < static_cast<std::int32_t>(bp.prims.size()); ++prim) {
            // FxEmitter_c::Update (0x4A4460).
            if (systems[slot].enabled[prim] && (systems[slot].flags & 0x08) == 0) {
                CreateParticles(slot, prim, systems[slot].currentTime, dt, weather, world);
            }
        }
    } else if (s.playStatus == 1 && s.cameraDistance < cull && cull <= previous && bp.playMode == 3) {
        Play(slot | (static_cast<std::int32_t>(s.generation) << 16), world);
    }
    System& after = systems[slot];
    after.flags = static_cast<std::uint8_t>((after.flags & ~0x10) | (culled ? 0x10 : 0));
    if (after.playStatus == 0) {
        world.Unported("FxSystem_c::DoFxAudio");
    }
    return 0;
}

void Manager::Update(const Vector3& cameraPosition, float timeStep, const Weather& weather, FxWorld& world) {
    if (!project) {
        return;
    }
    // FxSystemBP_c::Update for each blueprint from the list's head (the one loaded last), then
    // FxEmitterBP_c::Update (0x4A2BC0) for its emitters.
    for (std::int32_t bp = static_cast<std::int32_t>(project->systems.size()) - 1; bp >= 0; --bp) {
        for (std::int32_t prim = 0; prim < static_cast<std::int32_t>(project->systems[bp].prims.size()); ++prim) {
            std::int32_t i = primHead[bp][prim];
            while (i != -1) {
                Particle& p = particles[i];
                const std::int32_t next = p.next;
                System& s = systems[p.system];
                if (s.killStatus == 3) {
                    s.killStatus = 2;
                }
                if (s.playStatus != 2 && UpdateParticle(bp, prim, timeStep, p, weather, world)) {
                    RemoveParticle(primHead[bp][prim], primCount[bp][prim], i);
                    PushParticle(freeHead, freeCount, i);
                }
                i = next;
            }
        }
    }
    std::int32_t slot = systemHead;
    while (slot != -1) {
        const std::int32_t next = systems[slot].next;
        if (UpdateSystem(slot, cameraPosition, timeStep, weather, world)) {
            DestroySystem(slot);
        }
        slot = next;
    }
    RenderWrites();
}

void Manager::RenderWrites() {
    // FxEmitterBP_c::Render (0x4A2C40) before it draws a particle of an emitter without heat haze.
    for (std::int32_t bp = 0; bp < static_cast<std::int32_t>(primHead.size()); ++bp) {
        for (std::int32_t prim = 0; prim < static_cast<std::int32_t>(primHead[bp].size()); ++prim) {
            if (project->systems[bp].prims[prim].infos.Has(info::HeatHaze)) {
                continue;
            }
            for (std::int32_t i = primHead[bp][prim]; i != -1; i = particles[i].next) {
                Particle& p = particles[i];
                if (p.rotZ != 0xFF) {
                    const float z = static_cast<float>(p.rotZ);
                    p.rotation = z + z;
                }
                while (p.rotation < 0.0f) {
                    p.rotation = p.rotation + 360.0f;
                }
                while (360.0f <= p.rotation) {
                    p.rotation = p.rotation - 360.0f;
                }
            }
        }
    }
}

// FxManager_c::Render (0x4A92A0) and FxEmitterBP_c::Render (0x4A2C40), the billboard path: the
// camera's axes turned by the particle's rotation, the size with its bias, the colour with the
// range or brightness variation, the particle's multipliers and the day and night brightness.
void Manager::Sprites(const CameraFrame& camera, float brightness, std::vector<Sprite>& out, FxWorld& world,
                      const std::array<Particle, kParticles>* previous, float blend) const {
    if (!project) {
        return;
    }
    for (std::int32_t bpIndex = static_cast<std::int32_t>(project->systems.size()) - 1; bpIndex >= 0; --bpIndex) {
        const SystemBP& bp = project->systems[bpIndex];
        for (std::int32_t prim = 0; prim < static_cast<std::int32_t>(bp.prims.size()); ++prim) {
            const EmitterBP& emitter = bp.prims[prim];
            if (emitter.infos.Has(info::HeatHaze)) {
                if (primCount[bpIndex][prim] > 0) {
                    world.Unported("heat haze (FxEmitterBP_c::RenderHeatHaze)");
                }
                continue;
            }
            for (std::int32_t i = primHead[bpIndex][prim]; i != -1; i = particles[i].next) {
                Particle p = particles[i];
                const System& s = systems[p.system];
                if (previous && blend < 1.0f) {
                    const Particle& before = (*previous)[i];
                    if (before.system == p.system && before.totalLife == p.totalLife &&
                        before.currentLife <= p.currentLife) {
                        const auto mix = [blend](float a, float b) { return a + (b - a) * blend; };
                        p.position = {mix(before.position.x, p.position.x), mix(before.position.y, p.position.y),
                                      mix(before.position.z, p.position.z)};
                        p.currentLife = mix(before.currentLife, p.currentLife);
                        float from = before.rotation;
                        if (p.rotation - from > 180.0f) {
                            from += 360.0f;
                        } else if (from - p.rotation > 180.0f) {
                            from -= 360.0f;
                        }
                        p.rotation = mix(from, p.rotation);
                        if (p.rotation < 0.0f) {
                            p.rotation += 360.0f;
                        } else if (p.rotation >= 360.0f) {
                            p.rotation -= 360.0f;
                        }
                    }
                }
                Vector3 position = p.position;
                if (p.localToSystem) {
                    position = TransformPoint(p.position, s.Composite());
                }
                RenderInfo r;
                emitter.infos.ProcessRender(s.currentTime, p.currentLife / p.totalLife, 0.0f, bp.length, false, r,
                                            world);
                if (r.smokeType > -1) {
                    world.Unported("FX smoke particles");
                }
                // The sprite's axes (0x4A3058..0x4A36B9): the camera's; a flat sprite's own matrix;
                // a direction sprite stands along the direction (or the velocity) and turns its
                // face to the camera; a trail is a direction sprite along its last movement.
                Vector3 right, up, at;
                float top = r.spriteTop, bottom = r.spriteBottom;
                const auto face = [&](const Vector3& along, const Vector3& from) {
                    const Vector3 toCamera = Normalised(
                        {from.x - camera.position.x, from.y - camera.position.y, from.z - camera.position.z});
                    right = {toCamera.z * along.y - toCamera.y * along.z, toCamera.x * along.z - toCamera.z * along.x,
                             toCamera.y * along.x - toCamera.x * along.y};
                    at = {right.z * along.y - right.y * along.z, right.x * along.z - right.z * along.x,
                          right.y * along.x - right.x * along.y};
                    up = along;
                };
                if (r.trailMode < 1) {
                    if (!r.hasDir) {
                        if (!r.flat) {
                            right = camera.right;
                            up = camera.up;
                            at = camera.at;
                        } else {
                            right = r.flatRight;
                            up = r.flatUp;
                            at = r.flatAt;
                        }
                    } else {
                        Vector3 along = r.direction;
                        if (r.useVelocity) {
                            along = p.velocity;
                            if (along.x == 0.0f && along.y == 0.0f && along.z == 0.0f) {
                                along.z = 1.0f;
                            }
                        }
                        face(Normalised(along), position);
                    }
                } else {
                    // The particle's own (not system-transformed) position, as Render reads it here.
                    const Vector3& from = p.position;
                    const Vector3& v = p.velocity;
                    Vector3 delta;
                    if (r.trailMode == 2) {
                        const float k = camera.timeStep * B(0x3CA3D70Au);  // ms_fTimeStep * 0.02
                        const float vy = v.y * k, vz = v.z * k;
                        const float backX = (from.x - v.x * k) - camera.previousPosition.x;
                        const float backZ = (from.z - vz) - camera.previousPosition.z;
                        const float dz = from.z - camera.position.z;
                        const float dx = (from.x - camera.position.x) - backX;
                        delta = {dx * r.trailTime,
                                 ((from.y - camera.position.y) - ((from.y - vy) - camera.previousPosition.y)) * r.trailTime,
                                 (dz - backZ) * r.trailTime};
                    } else {
                        const float backZ = from.z - r.trailTime * v.z;
                        delta = {from.x - (from.x - r.trailTime * v.x), from.y - (from.y - r.trailTime * v.y),
                                 from.z - backZ};
                    }
                    Vector3 along = delta;
                    if (along.x == 0.0f && along.y == 0.0f && along.z == 0.0f) {
                        along.z = 1.0f;
                    } else {
                        along = Normalised(along);
                    }
                    face(along, from);
                    top = Length(delta);
                    bottom = 0.0f;
                }
                const float rotation = p.rotation;  // RenderWrites has wrapped it
                if (rotation > 0.0f) {
                    right = RotateVecAboutVec(right, at, rotation * kDegToRad);
                    up = {at.y * right.z - at.z * right.y, at.z * right.x - at.x * right.z,
                          at.x * right.y - at.y * right.x};
                }
                float sizeX = (static_cast<float>(p.randR) * kOne255 - 0.5f) * r.sizeXBias + r.sizeX;
                float sizeY = (static_cast<float>(p.randG) * kOne255 - 0.5f) * r.sizeYBias + r.sizeY;
                if (p.multSize != 0xFF) {
                    sizeX = static_cast<float>(p.multSize) * kOne255 * sizeX;
                    sizeY = static_cast<float>(p.multSize) * kOne255 * sizeY;
                }
                float red = r.colour1[0], green = r.colour1[1], blue = r.colour1[2];
                float alpha = r.colour1[3];
                if (r.colourType == 1) {
                    red = (static_cast<float>(r.colour2[0]) - red) * (static_cast<float>(p.randR) * kOne255) + red;
                    green = (static_cast<float>(r.colour2[1]) - green) * (static_cast<float>(p.randG) * kOne255) + green;
                    blue = (static_cast<float>(r.colour2[2]) - blue) * (static_cast<float>(p.randB) * kOne255) + blue;
                } else if (r.colourType == 2) {
                    const float shift = (static_cast<float>(p.randR) * kOne128 - 1.0f) * static_cast<float>(r.colour2[3]);
                    red = red + shift;
                    green = green + shift;
                    blue = blue + shift;
                    for (float* c : {&red, &green, &blue}) {
                        if (0.0f > *c) {
                            *c = 0.0f;
                        }
                        if (255.0f < *c) {
                            *c = 255.0f;
                        }
                    }
                }
                if (p.multColour[0] < 0xFF) red = static_cast<float>(p.multColour[0]) * kOne255 * red;
                if (p.multColour[1] < 0xFF) green = static_cast<float>(p.multColour[1]) * kOne255 * green;
                if (p.multColour[2] < 0xFF) blue = static_cast<float>(p.multColour[2]) * kOne255 * blue;
                if (p.multColour[3] < 0xFF) alpha = static_cast<float>(p.multColour[3]) * kOne255 * alpha;
                Sprite sprite;
                if (r.selfLit) {
                    sprite.colour = {ByteOf(red), ByteOf(green), ByteOf(blue), ByteOf(alpha)};
                } else {
                    const float light = p.brightness <= 100 ? static_cast<float>(p.brightness) * B(0x3C23D70Au) : brightness;
                    sprite.colour = {ByteOf(red * light), ByteOf(green * light), ByteOf(blue * light), ByteOf(alpha)};
                }
                top = top * sizeY;
                bottom = bottom * sizeY;
                const float left = r.spriteLeft * sizeX, rightSide = r.spriteRight * sizeX;
                const auto corner = [&](float h, float v) {
                    return Vector3{right.x * h + up.x * v + position.x, right.y * h + up.y * v + position.y,
                                   right.z * h + up.z * v + position.z};
                };
                sprite.corners = {corner(left, top), corner(rightSide, top), corner(rightSide, bottom),
                                  corner(left, bottom)};
                sprite.systemBP = bpIndex;
                sprite.prim = prim;
                out.push_back(sprite);
            }
        }
    }
}

}
