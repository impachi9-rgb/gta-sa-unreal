#include "IkChain.h"

#include "ClothesBuilder.h"
#include "ExeTablesInternal.h"

#include <array>
#include <bit>
#include <cmath>
#include <utility>
#include <vector>

// Float operations round like x87 with the precision control at 24 bits; fsin, fcos, fpatan
// and the CRT acos return unrounded values that the next operation rounds.
namespace sa {

namespace {

constexpr float B(std::uint32_t bits) { return std::bit_cast<float>(bits); }

constexpr float kPi = B(0x40490FDB);            // 0x858CB8
constexpr float kPerDegree = B(0x3BB60B61);     // 0x85F0AC: 1 / 180
constexpr float kInvPi = B(0x3EA2F983);         // 0x86D2B4
constexpr float kDegrees = B(0x42652EE0);       // 0x859878
constexpr float kAligned = B(0x3F7F3B64);       // 0x86D2C8: 0.997
constexpr float kTiny = B(0x3727C5AC);          // 0x858C14: 1e-5
constexpr float kHeadRange = B(0x3CB60B61);     // 0x86D2B8: 1 / 45
constexpr float kFacing = B(0x3F733333);        // 0x858EF0: 0.95
constexpr float kBlended = B(0x3F7AE148);       // 0x863E18: 0.98
// The sine polynomial of RtQuatSlerp (0x86D2B0 .. 0x85F0A0).
constexpr float kSin11 = B(0x2F2EC9D3), kSin9 = B(0x32D72F34), kSin7 = B(0x3638EF1B), kSin5 = B(0x39500D01),
    kSin3 = B(0x3C088889), kSin1 = B(0x3E2AAAAB);
// The arc cosine of RtQuatSetupSlerpCache (0x874E64 .. 0x874E90).
constexpr float kAcosP5 = B(0x3811EF08), kAcosP4 = B(0x3A4F7F04), kAcosP3 = B(0x3D241146), kAcosP2 = B(0x3E4E0AA8),
    kAcosP1 = B(0x3EA6B090), kAcosP0 = B(0x3E2AAAAB), kAcosQ4 = B(0x3D9DC62E), kAcosQ3 = B(0x3F303361),
    kAcosQ2 = B(0x4001572D), kAcosQ1 = B(0x4019D139), kAcosTail = B(0x33A22168), kAcosHalfPi = B(0x3FC90FDA),
    kAcosPi = B(0x40490FDA), kNearlyOne = B(0x3F7FFF58);

// BoneNodeManager_c::ms_boneInfos (0x8D26D0), read from the player's executable (ExeTables.h);
// empty until then.
std::vector<IkBoneInfo> gBoneInfos; // per-process: read once from the player's executable

float ToFloat(double value) { return static_cast<float>(value); }

// (atan2 in radians) * 180 * (1 / pi), as 0x61711A.
float Degrees(double radians) { return ToFloat(radians * static_cast<double>(180.0f)) * kInvPi; }

// CRT acos (0x822380): the sum, difference, product and root at the caller's precision, fpatan unrounded.
double Acos(float x) {
    if (std::isnan(x) || x < -1.0f || x > 1.0f) {
        return std::nan("");
    }
    if (x == -1.0f) {
        return 3.14159265358979323846;
    }
    if (x == 1.0f) {
        return 0.0;
    }
    const float sum = 1.0f + x;
    const float difference = 1.0f - x;
    const float root = std::sqrt(sum * difference);
    return std::atan2(static_cast<double>(root), static_cast<double>(x));
}

// RwV3dLength (0x7EDAC0) and RwV3dNormalize (0x7ED9B0).
float Length(const Vector3& v) {
    std::array<float, 3> out{};
    return RwV3dNormalize(out, {v.x, v.y, v.z});
}

Vector3 Normalised(const Vector3& v) {
    std::array<float, 3> out{};
    RwV3dNormalize(out, {v.x, v.y, v.z});
    return {out[0], out[1], out[2]};
}

// RwV3dTransformVector (0x7ED880) and RwV3dTransformPoint (0x7ED730).
Vector3 TransformVector(const Vector3& v, const AnimRwMatrix& m) {
    return {m.at.x * v.z + (m.up.x * v.y + v.x * m.right.x), m.at.y * v.z + (m.up.y * v.y + m.right.y * v.x),
            m.at.z * v.z + (m.up.z * v.y + m.right.z * v.x)};
}

Vector3 TransformPoint(const Vector3& v, const AnimRwMatrix& m) {
    return {(m.at.x * v.z + (m.up.x * v.y + v.x * m.right.x)) + m.pos.x, m.pos.y + (m.at.y * v.z + (m.up.y * v.y + m.right.y * v.x)),
            m.pos.z + (m.at.z * v.z + (m.up.z * v.y + m.right.z * v.x))};
}

// RtQuatRotate(q, axis, degrees, rwCOMBINEPOSTCONCAT) (0x7EB7C0).
void RotatePostConcat(Quaternion& q, const Vector3& axis, float degrees) {
    const float half = degrees * B(0x3C0EFA35);
    const float s = ToFloat(std::sin(static_cast<double>(half)));
    const float c = ToFloat(std::cos(static_cast<double>(half)));
    const Vector3 n = Normalised(axis);
    const float ax = s * n.x;
    const float ay = n.y * s;
    const float az = n.z * s;
    const Quaternion p = q;
    q.w = p.w * c - ((p.y * ay + p.x * ax) + p.z * az);
    q.x = ((p.z * ay - az * p.y) + ax * p.w) + p.x * c;
    q.y = ((p.x * az - p.z * ax) + p.y * c) + ay * p.w;
    q.z = ((p.y * ax - ay * p.x) + az * p.w) + p.z * c;
}

float SinPolynomial(float x) {
    const float x2 = x * x;
    const float r = ((((kSin11 * x2 - kSin9) * x2 + kSin7) * x2 - kSin5) * x2 + kSin3) * x2 - kSin1;
    return x + r * (x2 * x);
}

int FrameOfBone(const AnimBlendClump& clump, std::int32_t bone) {
    for (std::size_t i = 0; i < clump.frames.size(); ++i) {
        if (clump.frames[i].boneId == bone) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

const IkBoneInfo* InfoOfBone(std::int32_t bone) {
    for (const IkBoneInfo& info : gBoneInfos) {
        if (info.tag == bone) {
            return &info;
        }
    }
    return nullptr;
}

}

std::span<const IkBoneInfo> IkBoneInfos() { return gBoneInfos; }

namespace exe_tables {

bool LoadIkBones(ExeReader& reader) {
    std::vector<IkBoneInfo> bones(32);
    for (std::uint32_t i = 0; i < bones.size(); ++i) {
        const std::uint32_t row = 0x8D26D0 + 0x28 * i;
        IkBoneInfo& bone = bones[i];
        bone.tag = reader.I16(row);
        bone.parent = reader.I16(row + 2);
        bone.pose.x = reader.F32(row + 4);
        bone.pose.y = reader.F32(row + 8);
        bone.pose.z = reader.F32(row + 12);
        bone.minX = reader.F32(row + 16);
        bone.maxX = reader.F32(row + 20);
        bone.minY = reader.F32(row + 24);
        bone.maxY = reader.F32(row + 28);
        bone.minZ = reader.F32(row + 32);
        bone.maxZ = reader.F32(row + 36);
    }
    // The first row is the root, which has no parent.
    if (!reader.Ok() || bones[0].tag != 0 || bones[0].parent != -1) {
        return false;
    }
    gBoneInfos = std::move(bones);
    return true;
}

}

void IkQuatToEuler(const Quaternion& q, Vector3& angles) {
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    const float t1 = (1.0f - (y * y + y * y)) - (z * z + z * z);
    const float t2 = (z * w + z * w) + (x * y + x * y);
    const float t3 = (z * y + z * y) + (w * x + w * x);
    const float t4 = (1.0f - (x * x + x * x)) - (y * y + y * y);
    const float s = -((z * x + z * x) - (w * y + w * y));
    const float root = std::sqrt(1.0f - s * s);
    angles.y = Degrees(std::atan2(static_cast<double>(s), static_cast<double>(root)));
    if (s == 1.0f || s == -1.0f) {
        const float sine = -((z * y + z * y) - (w * x + w * x));
        const float cosine = (1.0f - (x * x + x * x)) - (z * z + z * z);
        angles.x = Degrees(std::atan2(static_cast<double>(sine), static_cast<double>(cosine)));
        angles.z = 0.0f;
        return;
    }
    const float r = 1.0f / root;
    angles.x = Degrees(std::atan2(static_cast<double>(t3 * r), static_cast<double>(r * t4)));
    angles.z = Degrees(std::atan2(static_cast<double>(t2 * r), static_cast<double>(r * t1)));
}

void IkEulerToQuat(const Vector3& angles, Quaternion& q) {
    const float hx = angles.x * kPi * kPerDegree * 0.5f;
    const float hy = angles.y * kPi * kPerDegree * 0.5f;
    const float hz = angles.z * kPi * kPerDegree * 0.5f;
    const float cx = ToFloat(std::cos(static_cast<double>(hx)));
    const float cy = ToFloat(std::cos(static_cast<double>(hy)));
    const float cz = ToFloat(std::cos(static_cast<double>(hz)));
    const float sx = ToFloat(std::sin(static_cast<double>(hx)));
    // The sines of y and z stay on the x87 stack: unrounded until multiplied.
    const double sy = std::sin(static_cast<double>(hy));
    const double sz = std::sin(static_cast<double>(hz));
    const float czcx = cz * cx;
    const float cxsz = ToFloat(static_cast<double>(cx) * sz);
    const float sxcz = sx * cz;
    const float szsx = ToFloat(sz * static_cast<double>(sx));
    const float qx = cy * sxcz - ToFloat(static_cast<double>(cxsz) * sy);
    const float qy = ToFloat(static_cast<double>(czcx) * sy) + szsx * cy;
    const float qw = ToFloat(static_cast<double>(szsx) * sy) + czcx * cy;
    const float qz = cxsz * cy - ToFloat(static_cast<double>(sxcz) * sy);
    const float scale = 1.0f / (((qw * qw + qz * qz) + qy * qy) + qx * qx);
    q.x = scale * qx;
    q.y = scale * qy;
    q.z = scale * qz;
    q.w = scale * qw;
}

Quaternion RtQuatConvertFromMatrix(const AnimRwMatrix& m) {
    Quaternion q;
    const float trace = (m.at.z + m.right.x) + m.up.y;
    if (trace > 0.0f) {
        const float root = RwSqrt(trace + 1.0f);
        q.w = 0.5f * root;
        const float s = 0.5f / root;
        q.x = (m.up.z - m.at.y) * s;
        q.y = (m.at.x - m.right.z) * s;
        q.z = (m.right.y - m.up.x) * s;
        return q;
    }
    int greatest; // 0 x, 1 y, 2 z
    if (m.right.x > m.up.y) {
        greatest = m.right.x > m.at.z ? 0 : 2;
    } else {
        greatest = m.up.y > m.at.z ? 1 : 2;
    }
    if (greatest == 0) {
        const float root = RwSqrt((m.right.x - (m.at.z + m.up.y)) + 1.0f);
        q.x = 0.5f * root;
        const float s = 0.5f / root;
        q.w = (m.up.z - m.at.y) * s;
        q.y = (m.up.x + m.right.y) * s;
        q.z = (m.at.x + m.right.z) * s;
    } else if (greatest == 1) {
        const float root = RwSqrt((m.up.y - (m.at.z + m.right.x)) + 1.0f);
        q.y = 0.5f * root;
        const float s = 0.5f / root;
        q.w = (m.at.x - m.right.z) * s;
        q.z = (m.at.y + m.up.z) * s;
        q.x = (m.up.x + m.right.y) * s;
    } else {
        const float root = RwSqrt((m.at.z - (m.up.y + m.right.x)) + 1.0f);
        q.z = 0.5f * root;
        const float s = 0.5f / root;
        q.w = (m.right.y - m.up.x) * s;
        q.x = (m.at.x + m.right.z) * s;
        q.y = (m.at.y + m.up.z) * s;
    }
    return q;
}

Vector3 RtQuatTransformVector(const Vector3& v, const Quaternion& q) {
    const float s = q.w * q.w - ((q.x * q.x + q.y * q.y) + q.z * q.z);
    const float x2 = q.x + q.x, y2 = q.y + q.y, z2 = q.z + q.z;
    const float wx = q.w * x2, wy = q.w * y2, wz = q.w * z2;
    const float d = (v.y * y2 + x2 * v.x) + v.z * z2;
    Vector3 out{v.z * wy - v.y * wz, wz * v.x - v.z * wx, v.y * wx - wy * v.x};
    out.x = d * q.x + out.x;
    out.y = q.y * d + out.y;
    out.z = q.z * d + out.z;
    out.x = s * v.x + out.x;
    out.y = v.y * s + out.y;
    out.z = v.z * s + out.z;
    return out;
}

AnimRwMatrix RwMatrixMultiply(const AnimRwMatrix& a, const AnimRwMatrix& b) {
    AnimRwMatrix out;
    out.right.x = (a.right.x * b.right.x + a.right.z * b.at.x) + b.up.x * a.right.y;
    out.right.y = (b.up.y * a.right.y + b.right.y * a.right.x) + b.at.y * a.right.z;
    out.right.z = (b.up.z * a.right.y + b.right.z * a.right.x) + b.at.z * a.right.z;
    out.up.x = (a.up.z * b.at.x + a.up.x * b.right.x) + a.up.y * b.up.x;
    out.up.y = (a.up.x * b.right.y + a.up.z * b.at.y) + a.up.y * b.up.y;
    out.up.z = (a.up.x * b.right.z + a.up.z * b.at.z) + a.up.y * b.up.z;
    out.at.x = (a.at.y * b.up.x + a.at.z * b.at.x) + a.at.x * b.right.x;
    out.at.y = (b.at.y * a.at.z + b.up.y * a.at.y) + a.at.x * b.right.y;
    out.at.z = (b.at.z * a.at.z + b.up.z * a.at.y) + a.at.x * b.right.z;
    out.pos.x = ((a.pos.z * b.at.x + a.pos.x * b.right.x) + a.pos.y * b.up.x) + b.pos.x;
    out.pos.y = ((a.pos.x * b.right.y + a.pos.z * b.at.y) + a.pos.y * b.up.y) + b.pos.y;
    out.pos.z = ((a.pos.x * b.right.z + a.pos.z * b.at.z) + a.pos.y * b.up.z) + b.pos.z;
    out.flags = a.flags & b.flags;
    return out;
}

RtQuatSlerpCache RtQuatSetupSlerpCache(const Quaternion& key, const Quaternion& orientation) {
    // The shorter way round, the angle, both ends over its sine.
    Quaternion from = key;
    Quaternion to = orientation;
    float cosine = ((key.y * orientation.y + key.x * orientation.x) + key.z * orientation.z) + key.w * orientation.w;
    if (cosine < 0.0f) {
        cosine = cosine < -1.0f ? 1.0f : -cosine;
        to = {-orientation.x, -orientation.y, -orientation.z, -orientation.w};
    } else if (cosine > 1.0f) {
        cosine = 1.0f;
    }
    const std::int32_t bits = std::bit_cast<std::int32_t>(cosine);
    const std::int32_t magnitude = bits & 0x7FFFFFFF;
    float omega;
    const auto rational = [](float z) {
        const float p = (((((z * kAcosP5 + kAcosP4) * z - kAcosP3) * z + kAcosP2) * z - kAcosP1) * z + kAcosP0) * z;
        const float q = (((z * kAcosQ4 - kAcosQ3) * z + kAcosQ2) * z - kAcosQ1) * z + 1.0f;
        return p / q;
    };
    if (magnitude >= 0x3F800000) {
        omega = bits > 0 ? 0.0f : B(0x40490FDB);
    } else if (magnitude < 0x3F000000) {
        if (magnitude <= 0x23000000) {
            omega = B(0x3FC90FDB);
        } else {
            const float z = cosine * cosine;
            const float p = (((((kAcosP5 * z + kAcosP4) * z - kAcosP3) * z + kAcosP2) * z - kAcosP1) * z + kAcosP0) * z;
            const float q = (((z * kAcosQ4 - kAcosQ3) * z + kAcosQ2) * z - kAcosQ1) * z + 1.0f;
            omega = kAcosHalfPi - (cosine - (kAcosTail - (p / q) * cosine));
        }
    } else if (bits < 0) {
        const float z = (cosine + 1.0f) * 0.5f;
        const float root = RwSqrt(z);
        const float half = (rational(z) * root - kAcosTail) + root;
        omega = kAcosPi - (half + half);
    } else {
        const float z = (1.0f - cosine) * 0.5f;
        const float root = RwSqrt(z);
        const float head = std::bit_cast<float>(std::bit_cast<std::uint32_t>(root) & 0xFFFFF000u);
        const float series = rational(z) * root;
        const float correction = (z - head * head) / (head + root);
        const float half = (series + correction) + head;
        omega = half + half;
    }
    RtQuatSlerpCache cache;
    cache.nearlyZero = !(cosine < kNearlyOne);
    cache.omega = omega;
    if (!cache.nearlyZero) {
        const float scale = 1.0f / SinPolynomial(omega);
        from = {scale * from.x, from.y * scale, from.z * scale, scale * from.w};
        to = {to.x * scale, to.y * scale, to.z * scale, scale * to.w};
    }
    cache.from = from;
    cache.to = to;
    return cache;
}

Quaternion IkBlendKeyframe(const Quaternion& key, const Quaternion& orientation, float blend) {
    if (!(blend < 1.0f)) {
        return orientation;
    }
    if (!(blend > 0.0f)) {
        return key;
    }
    return RtQuatSlerp(RtQuatSetupSlerpCache(key, orientation), blend);
}

Quaternion RtQuatSlerp(const RtQuatSlerpCache& cache, float blend) {
    const Quaternion& from = cache.from;
    const Quaternion& to = cache.to;
    const float omega = cache.omega;
    float wa = 1.0f - blend;
    float wb = blend;
    if (!cache.nearlyZero) {
        wa = SinPolynomial(wa * omega);
        wb = SinPolynomial(omega * blend);
    }
    Quaternion out;
    out.x = to.x * wb + from.x * wa;
    out.y = to.y * wb + from.y * wa;
    out.z = to.z * wb + from.z * wa;
    out.w = to.w * wb + from.w * wa;
    return out;
}

void IkBoneNode::Limit() {
    Vector3 angles;
    IkQuatToEuler(orientation, angles);
    if (angles.x < limitMin.x) {
        angles.x = limitMin.x;
    }
    if (angles.x > limitMax.x) {
        angles.x = limitMax.x;
    }
    if (angles.y < limitMin.y) {
        angles.y = limitMin.y;
    }
    if (angles.y > limitMax.y) {
        angles.y = limitMax.y;
    }
    float minZ = limitMin.z;
    float maxZ = limitMax.z;
    if (tag == 5) {
        // The head's z range closes on the pose as x nears 45 degrees.
        const IkBoneInfo* info = InfoOfBone(5);
        float factor = 1.0f - std::fabs(angles.x) * kHeadRange;
        if (0.0f > factor) {
            factor = 0.0f;
        }
        minZ = (minZ - info->pose.z) * factor + info->pose.z;
        maxZ = (maxZ - info->pose.z) * factor + info->pose.z;
    }
    if (angles.z < minZ) {
        angles.z = minZ;
    }
    if (angles.z > maxZ) {
        angles.z = maxZ;
    }
    IkEulerToQuat(angles, orientation);
}

void IkBoneNode::CalcWorldMatrix(const AnimRwMatrix& parentMatrix) {
    // CMatrix::SetRotate(CQuaternion), the node's position, then RwMatrixMultiply.
    const float x = orientation.x, y = orientation.y, z = orientation.z, w = orientation.w;
    const float s = 2.0f / (((x * x + y * y) + z * z) + w * w);
    const float xs = s * x, ys = s * y, zs = s * z;
    const float wx = xs * w, wy = ys * w, wz = zs * w;
    const float xx = xs * x, yy = ys * y, zz = zs * z;
    const float yz = zs * y, xy = ys * x, xz = xs * z;
    AnimRwMatrix rotation;
    rotation.right = {1.0f - (zz + yy), wz + xy, xz - wy};
    rotation.up = {xy - wz, 1.0f - (zz + xx), yz + wx};
    rotation.at = {xz + wy, yz - wx, 1.0f - (yy + xx)};
    rotation.pos = position;
    rotation.flags = 3;
    world = RwMatrixMultiply(rotation, parentMatrix);
}

bool IkChain::Init(const AnimBlendClump& clump, bool pedRendered, std::int32_t effector, const Vector3& effectorOffset,
                   std::int32_t pivot, std::int32_t offset, const Vector3& offsetPos, float chainSpeed) {
    bones.clear();
    if (clump.frames.empty() || (clump.frames[0].flags & kFrameNeedsKeyFrameUpdate) != 0 ||
        (clump.frames[0].flags & kFrameUpdating) == 0 || !pedRendered) {
        return false;
    }
    const int effectorFrame = FrameOfBone(clump, effector);
    if (effectorFrame < 0) {
        return false;
    }
    const Vector3& t = clump.frames[static_cast<std::size_t>(effectorFrame)].translation;
    if (t.x == 0.0f && t.y == 0.0f && t.z == 0.0f) {
        return false;
    }
    // SetupBones: from the effector up to the bone under the pivot.
    for (std::int32_t bone = effector; bone != pivot;) {
        const IkBoneInfo* info = InfoOfBone(bone);
        const int frame = FrameOfBone(clump, bone);
        if (!info || frame < 0) {
            bones.clear();
            return false; // the exe would index outside its tables
        }
        IkBoneNode node;
        node.tag = bone;
        node.frame = frame;
        node.orientation = clump.frames[static_cast<std::size_t>(frame)].rotation;
        node.position = clump.frames[static_cast<std::size_t>(frame)].translation;
        // InitLimits (0x617490).
        node.limitMin = {info->pose.x - info->minX, info->pose.y - info->minY, info->pose.z - info->minZ};
        node.limitMax = {info->maxX + info->pose.x, info->maxY + info->pose.y, info->maxZ + info->pose.z};
        node.speed = 1.0f;
        bones.push_back(node);
        bone = info->parent;
    }
    for (std::size_t i = 0; i < bones.size(); ++i) {
        const IkBoneInfo* info = InfoOfBone(bones[i].tag);
        for (std::size_t k = 0; k < bones.size(); ++k) {
            if (bones[k].tag == info->parent) {
                bones[i].parent = static_cast<std::int32_t>(k);
            }
        }
    }
    blend = 0.0f;
    effectorBone = effector;
    effectorPosition = effectorOffset;
    pivotBone = pivot;
    offsetBone = offset;
    offsetPosition = offsetPos;
    speed = chainSpeed;
    updateTarget = true;
    return true;
}

void IkChain::Update(AnimBlendClump& clump, const AnimRwMatrix& pivotMatrix, const IkChainTarget& target) {
    if (bones.empty()) {
        return;
    }
    // CalcWldMat from the bone under the pivot down to the effector.
    for (std::size_t i = bones.size(); i-- > 0;) {
        bones[i].CalcWorldMatrix(bones[i].parent >= 0 ? bones[static_cast<std::size_t>(bones[i].parent)].world : pivotMatrix);
    }
    MoveBonesToTarget(pivotMatrix, target);
    for (const IkBoneNode& bone : bones) {
        Quaternion& key = clump.frames[static_cast<std::size_t>(bone.frame)].rotation;
        key = IkBlendKeyframe(key, bone.orientation, blend);
    }
}

void IkChain::MoveBonesToTarget(const AnimRwMatrix& pivotMatrix, const IkChainTarget& target) {
    if (updateTarget) {
        if (target.entity) {
            if (offsetBone != -1) {
                offsetWorld = target.bonePosition;
                if (target.hasMatrix) {
                    const Vector3 turned = TransformVector(offsetPosition, target.matrix);
                    offsetWorld = {turned.x + offsetWorld.x, turned.y + offsetWorld.y, turned.z + offsetWorld.z};
                }
            } else if (target.hasMatrix) {
                offsetWorld = TransformPoint(offsetPosition, target.matrix);
            }
        } else {
            offsetWorld = offsetPosition;
        }
    }
    for (std::size_t i = 0; i < bones.size(); ++i) {
        IkBoneNode& bone = bones[i];
        const IkBoneNode& root = bones[0];
        const Vector3 bonePosition = bone.world.pos;
        const Vector3 rootPosition = root.world.pos;
        const Vector3 tip = TransformVector(effectorPosition, root.world);
        Vector3 toTip{(tip.x + rootPosition.x) - bonePosition.x, (tip.y + rootPosition.y) - bonePosition.y,
                      (tip.z + rootPosition.z) - bonePosition.z};
        if (!(Length(toTip) > kTiny)) {
            continue;
        }
        toTip = Normalised(toTip);
        Vector3 toTarget{offsetWorld.x - bonePosition.x, offsetWorld.y - bonePosition.y, offsetWorld.z - bonePosition.z};
        if (!(Length(toTarget) > kTiny)) {
            continue;
        }
        toTarget = Normalised(toTarget);
        const float dot = (toTarget.y * toTip.y + toTarget.x * toTip.x) + toTarget.z * toTip.z;
        if (!(dot < kAligned)) {
            continue;
        }
        const float angle = ToFloat(static_cast<double>(bone.speed) * Acos(dot)) * speed * kDegrees;
        const Vector3 cross{toTarget.z * toTip.y - toTarget.y * toTip.z, toTarget.x * toTip.z - toTarget.z * toTip.x,
                            toTarget.y * toTip.x - toTarget.x * toTip.y};
        const AnimRwMatrix& parentMatrix = bone.parent >= 0 ? bones[static_cast<std::size_t>(bone.parent)].world : pivotMatrix;
        const Quaternion q = RtQuatConvertFromMatrix(parentMatrix);
        Quaternion inverse{};
        const float magnitude = ((q.y * q.y + q.x * q.x) + q.z * q.z) + q.w * q.w;
        if (magnitude > 0.0f) {
            const float scale = 1.0f / magnitude;
            inverse.w = q.w * scale;
            inverse.x = q.x * -scale;
            inverse.y = q.y * -scale;
            inverse.z = q.z * -scale;
        }
        const Vector3 axis = RtQuatTransformVector(cross, inverse);
        RotatePostConcat(bone.orientation, axis, angle);
        bone.Limit();
        // CalcWldMat: the bone, then its children down to the effector.
        bone.CalcWorldMatrix(parentMatrix);
        for (std::size_t k = i; k-- > 0;) {
            bones[k].CalcWorldMatrix(bones[static_cast<std::size_t>(bones[k].parent)].world);
        }
    }
}

bool IkChain::IsFacingTarget() const {
    if (bones.empty()) {
        return false;
    }
    const IkBoneNode& root = bones[0];
    const Vector3 forward = Normalised(TransformVector(effectorPosition, root.world));
    const Vector3 toTarget = Normalised({offsetWorld.x - root.world.pos.x, offsetWorld.y - root.world.pos.y,
                                         offsetWorld.z - root.world.pos.z});
    const float dot = (forward.y * toTarget.y + forward.x * toTarget.x) + forward.z * toTarget.z;
    return !(dot < kFacing) && blend > kBlended;
}

IkPointArmTask::IkPointArmTask(std::int32_t whichArm, bool entity, std::int32_t bone, const Vector3& position,
                               float chainSpeed, std::int32_t blendTime)
    : arm(whichArm), blendDuration(blendTime), effectorBone(whichArm != 0 ? 0x22 : 0x18),
      effectorOffset{B(0x3D4CCCCD), 0.0f, 0.0f}, targetEntity(entity), offsetBone(bone), offsetPosition(position),
      speed(chainSpeed), targetEntityExisted(entity) {}

void IkPointArmTask::BlendOut(std::int32_t blendOutTime, std::uint32_t now) {
    if (blendingOut) {
        return;
    }
    if (duration == -1) {
        duration = 0;
    }
    endTime = static_cast<std::int32_t>(now) + blendOutTime;
    blendingOut = true;
}

void IkPointArmTask::UpdatePointArmInfo(bool entity, std::int32_t bone, const Vector3& position, float chainSpeed,
                                        std::int32_t blendTime, std::uint32_t now) {
    targetEntity = entity;
    targetEntityExisted = entity;
    offsetBone = bone;
    offsetPosition = position;
    speed = chainSpeed;
    blendDuration = blendTime;
    endTime = static_cast<std::int32_t>(now) + 999999;
    targetBlend = 1.0f;
    targetTime = static_cast<std::int32_t>(now) + blendTime;
    blendingOut = false;
    if (chain) {
        chain->offsetBone = bone;
        chain->offsetPosition = position;
        chain->updateTarget = true;
    }
}

bool IkPointArmTask::ProcessPed(const AnimBlendClump& clump, bool pedRendered, bool targetEntityAlive,
                                std::uint32_t timeInMilliseconds, float timeStep, const StepRate& rate) {
    // CTimer::GetTimeStepInMS, truncated (sim-rate: this step's share of the 30 FPS frame's).
    const std::int32_t stepMs = static_cast<std::int32_t>(
        rate.FrameMs(static_cast<std::uint32_t>(static_cast<std::int32_t>(timeStep * 0.02f * 1000.0f))));
    const std::int32_t now = static_cast<std::int32_t>(timeInMilliseconds);
    if (!targetEntityAlive) {
        targetEntity = false;
    }
    if (!chain) {
        if (targetEntityExisted && !targetEntity) {
            return true;
        }
        // CTaskSimpleIKPointArm::CreateIKChain (0x6342F0): the neck is the pivot.
        IkChain created;
        if (!created.Init(clump, pedRendered, effectorBone, effectorOffset, 4, offsetBone, offsetPosition, speed)) {
            return true;
        }
        chain = std::move(created);
        endTime = duration == -1 ? -1 : duration + now;
        targetBlend = 1.0f;
        targetTime = blendDuration + now;
        chain->blend = blend;
        return false;
    }
    if (duration != -1 && now > endTime) {
        chain.reset();
        return true;
    }
    if (targetEntityExisted && !targetEntity) {
        targetEntityExisted = false;
        chain->updateTarget = false;
        BlendOut(250, timeInMilliseconds);
    }
    if (duration != -1 && now >= endTime - blendDuration) {
        targetBlend = 0.0f;
        targetTime = endTime;
    }
    if (now > targetTime) {
        blend = targetBlend;
    } else {
        float ratio = static_cast<float>(stepMs) / static_cast<float>(targetTime - stepMs - now);
        if (ratio > 1.0f) {
            ratio = 1.0f;
        }
        blend = (targetBlend - blend) * ratio + blend;
    }
    chain->blend = blend;
    return false;
}

}
