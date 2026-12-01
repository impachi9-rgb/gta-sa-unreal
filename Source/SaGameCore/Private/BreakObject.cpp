#include "BreakObject.h"

#include "ClothesBuilder.h"  // RwV3dNormalize, RwSqrt, RwInvSqrt: RenderWare's table roots
#include "IkChain.h"         // RwMatrixMultiply (0x7F12F0)

#include <bit>
#include <cmath>
#include <limits>

// BreakManager_c and BreakObject_c from the gta_sa.exe 1.0 US disassembly (addresses next to each
// function); gta-reversed is the map of names. The executable runs these with the x87 precision
// control at 24 bits (RenderWare sets it), so its sums and products round like float.
namespace sa {
namespace {

constexpr float kRandScale = std::bit_cast<float>(0x38000100u);   // 0x858C7C, 1 / 32767
constexpr float kTimerRandScale = 3.0517578125e-05f;              // 0x858B14, 1 / 32768
constexpr float kTimerSpread = -32.0f;                            // 0x866E64
constexpr float kGravity = std::bit_cast<float>(0x3C03126Fu);     // 0x863984, 0.008
constexpr float kAngleEpsilon = std::bit_cast<float>(0x3C23D70Au);  // 0x858C58, 0.01
constexpr float kDegreesPerRadian = std::bit_cast<float>(0x42652EE0u);  // 0x859878
constexpr float kRadiansPerDegree = std::bit_cast<float>(0x3C8EFA35u);  // 0x8595EC
constexpr float kRestTurn = std::bit_cast<float>(0x3D4CCCCDu);    // 0x858C28, 0.05
constexpr float kRestSpeed = std::bit_cast<float>(0x3D4CCCCDu);   // 0x858C28, 0.05
constexpr float kBounce = std::bit_cast<float>(0x3F4CCCCDu);      // 0x8D0A10, 0.8
constexpr float kScatter = std::bit_cast<float>(0x3D4CCCCDu);     // 0x8D0A14, 0.05
constexpr float kReflect = std::bit_cast<float>(0x3F59999Au);     // 0x8D0A18, 0.85
constexpr float kSpin = 3.0f;                                     // 0x858B3C
constexpr float kGroundLift = 0.25f;                              // 0x858C84
constexpr float kBoxStart = 9999999.0f;                           // CalcGroupCenter's literals
constexpr float kBoxStartZ = -9999999.0f;                         // 0x866E60
constexpr float kParticleSpread = std::bit_cast<float>(0x3E99999Au);  // 0x858C24, 0.3
constexpr float kParticleShift = std::bit_cast<float>(0x3E19999Au);   // 0x858FCC, 0.15
constexpr float kSparksPerSpeed = 100.0f;                         // 0x858628
constexpr float kChannel = 255.0f;                                // 0x859AAC

// _ftol: truncation towards zero.
std::int32_t Ftol(float value) { return static_cast<std::int32_t>(value); }

Vector3 Normalised(const Vector3& v) {  // RwV3dNormalize (0x7ED9B0)
    std::array<float, 3> out{};
    RwV3dNormalize(out, {v.x, v.y, v.z});
    return {out[0], out[1], out[2]};
}

float Length(const Vector3& v) {  // RwV3dLength (0x7EDAC0): (x x + y y) + z z, the sqrt table
    return RwSqrt((v.x * v.x + v.y * v.y) + v.z * v.z);
}

// _rwV3dTransformVectors (0x7ED7D0) for one vector.
Vector3 TransformVector(const Vector3& v, const AnimRwMatrix& m) {
    return {m.at.x * v.z + (m.up.x * v.y + v.x * m.right.x), m.at.y * v.z + (m.up.y * v.y + m.right.y * v.x),
            m.at.z * v.z + (m.up.z * v.y + m.right.z * v.x)};
}

// The CRT acos (0x822394): fpatan(sqrt((1 + x)(1 - x)), x) for |x| < 1, 0 and pi at the ends,
// NaN outside. The control word stays as the game set it (0x828F05 does not change the
// precision): the sum, the difference, the product and the root round to 24 bits; fpatan does not.
// Checked against the executable on 3000 values (docs/notes/break-objects.ru.md).
double CrtAcos(double x) {
    if (std::fabs(x) < 1.0) {
        const float sum = static_cast<float>(1.0 + x);
        const float difference = static_cast<float>(1.0 - x);
        const float root = static_cast<float>(std::sqrt(static_cast<double>(sum * difference)));
        return std::atan2(static_cast<double>(root), x);
    }
    if (x == 1.0) {
        return 0.0;
    }
    if (x == -1.0) {
        return 3.14159265358979323846;
    }
    return std::numeric_limits<double>::quiet_NaN();
}

// rand() * (1 / 32767) as the executable computes it: fild, fmul float.
float RandUnit(BreakManager& m) { return static_cast<float>(m.rand()) * kRandScale; }

// (rand() & 0xFFFF) / 32768 * -32 through _ftol: 0 .. -31.
std::int32_t TimerSpread(BreakManager& m) {
    const auto r = static_cast<float>(m.rand() & 0xFFFF);
    return Ftol(r * kTimerRandScale * kTimerSpread);
}

// BreakObject_c::SetBreakInfo (0x59D7F0).
void SetBreakInfo(BreakManager& m, BreakObject& o, const BreakableGeometry& info, bool smashed, const Vector3& ambient,
                  bool visionFx) {
    const std::size_t triangles = info.triangles.size();
    o.groups.assign(smashed ? triangles : info.materialCount, BreakGroup{});
    for (std::size_t g = 0; g < o.groups.size(); ++g) {
        BreakGroup& group = o.groups[g];
        std::size_t capacity = 1;
        if (!smashed) {
            capacity = 0;
            for (std::size_t t = 0; t < triangles; ++t) {
                capacity += info.triangleMaterials[t] == g ? 1 : 0;
            }
        }
        group.triangles.reserve(capacity);
        group.timer = 0x100 - TimerSpread(m);
    }
    for (std::size_t t = 0; t < triangles; ++t) {
        const std::size_t g = smashed ? t : info.triangleMaterials[t];
        const std::uint32_t material = smashed ? info.triangleMaterials[t] : static_cast<std::uint32_t>(g);
        BreakGroup& group = o.groups[g];
        BreakTriangle tri;
        const auto& indices = info.triangles[t];
        for (int v = 0; v < 3; ++v) {
            tri.vertices[static_cast<std::size_t>(v)] = info.vertices[indices[static_cast<std::size_t>(v)]];
        }
        group.material = material;
        const std::array<float, 3>& props = info.surfaceProperties[material];
        if (!visionFx) {
            m.ambientScaled = {ambient.x * kChannel, ambient.y * kChannel, ambient.z * kChannel};
        }
        // Red by the ambient term, green by the specular, blue by the diffuse (0x59DA87..):
        // min(255, colour * term + ambient * 255) through _ftol.
        const float add[3] = {m.ambientScaled.x, m.ambientScaled.y, m.ambientScaled.z};
        for (int v = 0; v < 3; ++v) {
            const auto& c = info.colours[indices[static_cast<std::size_t>(v)]];
            for (int k = 0; k < 3; ++k) {
                float value = static_cast<float>(c[static_cast<std::size_t>(k)]) * props[static_cast<std::size_t>(k)] + add[k];
                if (kChannel < value) {
                    value = kChannel;
                }
                tri.colours[static_cast<std::size_t>(v)][static_cast<std::size_t>(k)] =
                    static_cast<std::uint8_t>(Ftol(value) & 0xFF);
            }
        }
        for (int v = 0; v < 3; ++v) {
            tri.texCoords[static_cast<std::size_t>(v)] = info.texCoords[indices[static_cast<std::size_t>(v)]];
        }
        group.triangles.push_back(tri);
    }
}

// BreakObject_c::SetGroupData (0x59D570).
void SetGroupData(BreakManager& m, BreakObject& o, const AnimRwMatrix& ltm, const Vector3* velocity, float rand) {
    for (BreakGroup& group : o.groups) {
        group.matrix = ltm;
        BreakCalcGroupCenter(group);
        const float low = -rand;
        const auto spread = [&](float base, bool withBase) {
            const float t = RandUnit(m);
            const float wide = rand - low;
            return withBase ? (wide * t + base) + low : wide * t + low;
        };
        if (!velocity) {
            group.velocity.x = spread(0.0f, false);
            group.velocity.y = spread(0.0f, false);
            group.velocity.z = spread(0.0f, false);
        } else {
            group.velocity = *velocity;
            // fcomp 0, test ah,0x44, jnp: no spread only when the range is exactly zero.
            if (!(rand == 0.0f)) {
                group.velocity.x = spread(group.velocity.x, true);
                group.velocity.y = spread(group.velocity.y, true);
                group.velocity.z = spread(group.velocity.z, true);
            }
        }
        group.spinSpeed = RandUnit(m) * kSpin + kSpin;
        const auto axis = [&] {
            const float t = RandUnit(m);
            return (t + t) - 1.0f;
        };
        group.spinAxis.x = axis();
        group.spinAxis.y = axis();
        group.spinAxis.z = axis();
        group.spinAxis = Normalised(group.spinAxis);
        group.atRest = false;
    }
}

// BreakObject_c::DoCollisionResponse (0x59DE40): the piece bounces off the ground plane.
void DoCollisionResponse(BreakManager& m, BreakObject& o, BreakGroup& g, float timeStep) {
    const Vector3& n = o.groundNormal;
    const Vector3 v = g.velocity;
    float d = ((v.x * n.x + v.y * n.y) + v.z * n.z) * kReflect;
    d = d + d;
    Vector3 r{v.x - d * n.x, v.y - d * n.y, v.z - d * n.z};
    Vector3 q;
    const auto axis = [&] {
        const float t = RandUnit(m);
        return (t + t) - 1.0f;
    };
    q.x = axis();
    q.y = axis();
    q.z = axis();
    q = Normalised(q);
    const float scale = kScatter * timeStep;
    q = {q.x * scale, q.y * scale, q.z * scale};
    const float length = Length(r);
    r = Normalised({q.x + r.x, q.y + r.y, q.z + r.z});
    r = {length * r.x, length * r.y, length * r.z};
    g.spinSpeed = 0.0f;
    g.velocity = {kBounce * r.x, kBounce * r.y, kBounce * r.z};
    g.matrix.pos.z = o.groundZ + g.restOffset;
    if (length < kRestSpeed) {
        g.atRest = true;
        if (o.smashed) {
            g.timer = 0x20 - TimerSpread(m);
        }
    }
    if (o.smashed) {
        return;
    }
    // FxPrtMult_c(1, 1, 1, 0.1, 0.3, 0, 0.15) and four particles around the piece.
    BreakImpact impact;
    for (BreakImpact::Particle& p : impact.particles) {
        p.position = g.matrix.pos;
        p.position.x = (RandUnit(m) + p.position.x) - 0.5f;
        p.position.y = (RandUnit(m) + p.position.y) - 0.5f;
        p.velocity.x = RandUnit(m) * kParticleSpread - kParticleShift;
        p.velocity.y = RandUnit(m) * kParticleSpread - kParticleShift;
        p.velocity.z = 0.0f;
    }
    if (o.produceSparks) {
        impact.sparks = true;
        impact.sparksPosition = g.matrix.pos;
        impact.sparksCount = Ftol(Length(g.velocity) * kSparksPerSpeed);
    }
    m.impacts.push_back(impact);
}

// BreakObject_c::Update (0x59E220).
void UpdateObject(BreakManager& m, BreakObject& o, float timeStep, const StepRate& rate) {
    bool expired = true;
    for (BreakGroup& g : o.groups) {
        if (!g.atRest) {
            g.velocity.z = g.velocity.z - timeStep * kGravity;
            g.matrix.pos.x = timeStep * g.velocity.x + g.matrix.pos.x;
            g.matrix.pos.y = timeStep * g.velocity.y + g.matrix.pos.y;
            g.matrix.pos.z = timeStep * g.velocity.z + g.matrix.pos.z;
            if (o.age < 5) {
                BreakRwMatrixRotate(g.matrix, g.spinAxis, timeStep * g.spinSpeed, 1);
            } else {
                // The side the piece rests on turns towards the ground's normal.
                const Vector3& a = g.restAxis == 0 ? g.matrix.right : g.restAxis == 1 ? g.matrix.up : g.matrix.at;
                const Vector3& n = o.groundNormal;
                const float dot = (n.x * a.x + n.y * a.y) + n.z * a.z;
                const double angle = CrtAcos(static_cast<double>(dot));
                if (std::fabs(angle) > static_cast<double>(kAngleEpsilon)) {
                    Vector3 c{n.z * a.y - n.y * a.z, n.x * a.z - n.z * a.x, n.y * a.x - n.x * a.y};
                    c = Normalised(c);
                    const float degrees = static_cast<float>(angle) * kDegreesPerRadian * timeStep * kRestTurn;
                    const Vector3 pos = g.matrix.pos;
                    BreakRwMatrixRotate(g.matrix, c, degrees, 2);
                    g.matrix.pos = pos;
                }
            }
            if (g.matrix.pos.z - g.restOffset < o.groundZ) {
                DoCollisionResponse(m, o, g, timeStep);
            }
        }
        // A lifetime in frames (sim-rate: counted once per 30 FPS frame; HighFpsFixes
        // breakableObjectLifetime).
        if (rate.Tick()) {
            g.timer = g.timer - 1;
        }
        if (g.timer < 1) {
            g.timer = 0;
        } else {
            expired = false;
        }
    }
    if (expired) {
        // BreakObject_c::Exit (0x59DDD0): the textures released, the groups freed.
        o.groups.clear();
        o.active = false;
    }
    if (rate.Tick()) {
        o.age = o.age + 1;
    }
}

}  // namespace

void BreakCalcGroupCenter(BreakGroup& group) {
    float minX = kBoxStart, minY = kBoxStart, minZ = kBoxStart;
    float maxX = -kBoxStart, maxY = -kBoxStart, maxZ = kBoxStartZ;
    for (const BreakTriangle& t : group.triangles) {
        for (const Vector3& v : t.vertices) {
            if (v.x < minX) minX = v.x;
            if (maxX < v.x) maxX = v.x;
            if (v.y < minY) minY = v.y;
            if (maxY < v.y) maxY = v.y;
            if (v.z < minZ) minZ = v.z;
            if (maxZ < v.z) maxZ = v.z;
        }
    }
    const Vector3 centre{(maxX + minX) * 0.5f, (maxY + minY) * 0.5f, (minZ + maxZ) * 0.5f};
    for (BreakTriangle& t : group.triangles) {
        for (Vector3& v : t.vertices) {
            v = {v.x - centre.x, v.y - centre.y, v.z - centre.z};
        }
    }
    minX -= centre.x;
    minY -= centre.y;
    minZ -= centre.z;
    maxX -= centre.x;
    maxY -= centre.y;
    maxZ -= centre.z;
    const Vector3 shift = TransformVector(centre, group.matrix);
    group.matrix.pos = {shift.x + group.matrix.pos.x, shift.y + group.matrix.pos.y, shift.z + group.matrix.pos.z};
    const float dx = maxX - minX;
    const float dy = maxY - minY;
    const float dz = maxZ - minZ;
    // The thinnest side (fcom, test ah,0x41: at most each of the others; a tie goes to the
    // first). With NaN sizes none matches and the fields keep what operator new left (zeros here).
    if (dx <= dy && dx <= dz) {
        group.restAxis = 0;
        group.restOffset = dx * 0.5f;
    } else if (dy <= dx && dy <= dz) {
        group.restAxis = 1;
        group.restOffset = dy * 0.5f;
    } else if (dz <= dy && dz <= dx) {
        group.restAxis = 2;
        group.restOffset = dz * 0.5f;
    }
}

void BreakRwMatrixRotate(AnimRwMatrix& m, const Vector3& axis, float degrees, int combine) {
    const float radians = degrees * kRadiansPerDegree;
    const float scale = RwInvSqrt((axis.x * axis.x + axis.y * axis.y) + axis.z * axis.z);
    const Vector3 n{scale * axis.x, axis.y * scale, axis.z * scale};
    const double angle = static_cast<double>(radians);
    const float s = static_cast<float>(std::sin(angle));
    const float c1 = static_cast<float>(1.0 - std::cos(angle));
    // _rwMatrixRotate (0x7F1D00).
    const float local84 = 1.0f - n.z * n.z;
    const float local8c = (1.0f - n.x * n.x) * c1;
    const float local90 = n.y * n.x;
    const float local98 = n.y * n.z * c1;
    const float zx = n.z * n.x * c1;
    const float localA4 = s * n.x;
    const float localA0 = n.y * s;
    AnimRwMatrix r;
    r.right = {1.0f - local8c, n.z * s + local90 * c1, zx - localA0};
    r.up = {local90 * c1 - n.z * s, 1.0f - (1.0f - n.y * n.y) * c1, localA4 + local98};
    r.at = {localA0 + zx, local98 - localA4, 1.0f - local84 * c1};
    r.pos = {};
    r.flags = 3;
    const std::uint32_t flags = m.flags;
    if (combine == 0) {
        m = r;
        return;
    }
    // The rwMATRIXINTERNALIDENTITY shortcut (flags & 0x20000 with the matrix module's
    // optimisation flag) is left out: a piece's matrix comes from a placed object's LTM.
    m = combine == 1 ? RwMatrixMultiply(r, m) : RwMatrixMultiply(m, r);
    m.flags = flags & 3;
}

bool BreakManager::Add(const BreakObjectSource& source, const BreakableGeometry* geometry, const Vector3* velocity,
                       float velocityRand, bool smashed) {
    BreakObject* slot = nullptr;
    for (BreakObject& o : objects) {
        if (!o.active) {
            slot = &o;
            break;
        }
    }
    if (!slot || !geometry) {
        return false;
    }
    // BreakObject_c::Init (0x59E750).
    BreakObject& o = *slot;
    o = BreakObject{};
    SetBreakInfo(*this, o, *geometry, smashed, source.ambient, source.visionFx);
    SetGroupData(*this, o, source.ltm, velocity, velocityRand);
    o.smashed = smashed;
    o.active = true;
    o.age = 0;
    o.produceSparks = source.produceSparks;
    o.drawLast = source.drawLast;
    o.modelId = source.modelId;
    Vector3 point;
    if (geometry->positionRule == 0) {
        point = {source.ltm.pos.x, source.ltm.pos.y, (source.ltm.pos.z + source.boundingMin.z) + kGroundLift};
    } else {
        const Vector3& lo = source.boundingMin;
        const Vector3& hi = source.boundingMax;
        const Vector3 centre{(hi.x - lo.x) * 0.5f + lo.x, (hi.y - lo.y) * 0.5f + lo.y,
                             ((hi.z - lo.z) * 0.5f + lo.z) + kGroundLift};
        point = TransformPoint(source.matrix, centre);
    }
    float z = 0.0f;
    Vector3 normal;
    if (groundBelow && groundBelow(point, z, normal)) {
        o.groundZ = z;
        o.groundNormal = normal;
        if (std::fabs(normal.x) < kAngleEpsilon && std::fabs(normal.y) < kAngleEpsilon &&
            std::fabs(normal.z) < kAngleEpsilon) {
            o.groundNormal = {0.0f, 0.0f, 1.0f};
        }
    } else {
        o.groundZ = -1000.0f;
        o.groundNormal = {0.0f, 0.0f, 1.0f};
    }
    return true;
}

void BreakManager::Update(float timeStep, const StepRate& rate) {
    for (BreakObject& o : objects) {
        if (o.active) {
            UpdateObject(*this, o, timeStep, rate);
        }
    }
}

void BreakManager::ResetAll() {
    for (BreakObject& o : objects) {
        if (o.active) {
            o.groups.clear();
            o.active = false;
        }
    }
}

}
