// RpAnimBlendClumpUpdateAnimations and the skinned frame callbacks from gta_sa.exe 1.0 US;
// float arithmetic in the order and precision of the x87 code (24-bit precision).
#include "AnimBlendClump.h"

#include "Collision.h"

#include <bit>
#include <cmath>
#include <utility>

namespace sa {
namespace {

// AnimBlendUpdateData: the associations whose nodes the callbacks walk (at most 11), and
// whether any of them is not synchronised.
struct UpdateData {
    bool includePartial{};
    std::vector<AnimBlendAssociation*> associations;
};

Vector3 Add(const Vector3& a, const Vector3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

// The callbacks' rotation sum: q added, or subtracted when it points away from the sum.
void SumRotation(Quaternion& sum, const Quaternion& q) {
    const float dot = q.w * sum.w + q.z * sum.z + q.y * sum.y + q.x * sum.x;
    if (dot < 0.0f) {
        sum = {sum.x - q.x, sum.y - q.y, sum.z - q.z, sum.w - q.w};
    } else {
        sum = {q.x + sum.x, q.y + sum.y, q.z + sum.z, q.w + sum.w};
    }
}

float PartialBlend(const UpdateData& data, std::size_t frame, bool skipDontAdd) {
    float sum = 0.0f;
    if (!data.includePartial) {
        return sum;
    }
    for (const AnimBlendAssociation* association : data.associations) {
        if (!association->nodes[frame].sequence || !association->HasFlag(kAnimPartial)) {
            continue;
        }
        if (skipDontAdd && association->HasFlag(kAnimDontAddToPartialBlend)) {
            continue;
        }
        sum = association->blendAmount + sum;
    }
    return sum;
}

// FrameUpdateCallBackSkinnedWithVelocityExtraction (0x4D1680): the root's x/y movement goes
// to the ped (x only with EXTRACT_X_VELOCITY), the rest stays on the bone.
void UpdateWithVelocityExtraction(const UpdateData& data, std::size_t frameIndex, AnimBlendFrame& frame,
    Vector3& movement) {
    const float partial = PartialBlend(data, frameIndex, true);
    float currentX = 0.0f, currentY = 0.0f;
    for (AnimBlendAssociation* association : data.associations) {
        const AnimBlendNode& node = association->nodes[frameIndex];
        if (!node.sequence || !node.sequence->hasTranslation || association->HasFlag(kAnimIgnoreRootTranslation) ||
            !association->HasFlag(kAnimExtractVelocity)) {
            continue;
        }
        Vector3 t;
        node.GetCurrentTranslation(t, 1.0f - partial);
        currentY = currentY + t.y;
        if (association->HasFlag(kAnimExtractXVelocity)) {
            currentX = currentX + t.x;
        }
    }
    Quaternion rotation{0, 0, 0, 0};
    Vector3 translation;
    float deltaX = 0.0f, deltaY = 0.0f, loopedX = 0.0f, loopedY = 0.0f;
    bool anyLooped = false;
    for (AnimBlendAssociation* association : data.associations) {
        AnimBlendNode& node = association->nodes[frameIndex];
        if (!node.sequence) {
            continue;
        }
        const float weight = 1.0f - partial;
        Vector3 t;
        Quaternion q;
        const bool looped = node.Update(t, q, weight);
        SumRotation(rotation, q);
        if (!node.sequence->hasTranslation || association->HasFlag(kAnimIgnoreRootTranslation)) {
            continue;
        }
        translation = {translation.x + t.x, translation.y + t.y, t.z + translation.z};
        if (!association->HasFlag(kAnimExtractVelocity)) {
            continue;
        }
        deltaY = deltaY + t.y;
        if (association->HasFlag(kAnimExtractXVelocity)) {
            deltaX = deltaX + t.x;
        }
        anyLooped = anyLooped || looped;
        if (looped) { // this node's loop, not the running flag
            node.GetEndTranslation(t, weight);
            loopedY = loopedY + t.y;
            if (association->HasFlag(kAnimExtractXVelocity)) {
                loopedX = loopedX + t.x;
            }
        }
    }
    if (!(frame.flags & kFrameIgnoreRotation)) {
        NormaliseQuaternion(rotation);
        frame.rotation = rotation;
    }
    if (frame.flags & kFrameIgnoreTranslation) {
        return;
    }
    movement.x = deltaX - currentX;
    movement.y = deltaY - currentY;
    if (anyLooped) {
        movement.x = loopedX + movement.x;
        movement.y = loopedY + movement.y;
    }
    Vector3 t{translation.x - deltaX, translation.y - deltaY, translation.z};
    if (!(t.z < -0.8f)) {
        if (t.z < -0.4f) {
            t.z = (t.z * 2.5f + 2.0f) * frame.bonePosition.z + t.z;
        } else {
            t.z = frame.bonePosition.z + t.z;
        }
    }
    t.x = frame.bonePosition.x + t.x;
    t.y = frame.bonePosition.y + t.y;
    frame.translation = t;
}

// FrameUpdateCallBackSkinnedWith3dVelocityExtraction (0x4D1A50).
void UpdateWith3dVelocityExtraction(const UpdateData& data, std::size_t frameIndex, AnimBlendFrame& frame,
    Vector3& movement) {
    const float partial = PartialBlend(data, frameIndex, true);
    Vector3 current;
    for (AnimBlendAssociation* association : data.associations) {
        const AnimBlendNode& node = association->nodes[frameIndex];
        if (!node.sequence || !node.sequence->hasTranslation || !association->HasFlag(kAnimExtractVelocity)) {
            continue;
        }
        Vector3 t;
        node.GetCurrentTranslation(t, 1.0f - partial);
        current = Add(t, current);
    }
    Quaternion rotation{0, 0, 0, 0};
    Vector3 translation, delta, loopedDelta;
    bool anyLooped = false;
    for (AnimBlendAssociation* association : data.associations) {
        AnimBlendNode& node = association->nodes[frameIndex];
        if (!node.sequence) {
            continue;
        }
        const float weight = 1.0f - partial;
        Vector3 t;
        Quaternion q;
        const bool looped = node.Update(t, q, weight);
        rotation = {q.x + rotation.x, q.y + rotation.y, q.z + rotation.z, q.w + rotation.w};
        if (!node.sequence->hasTranslation) {
            continue;
        }
        translation = Add(t, translation);
        if (!association->HasFlag(kAnimExtractVelocity)) {
            continue;
        }
        anyLooped = anyLooped || looped;
        delta = Add(t, delta);
        if (looped) {
            node.GetEndTranslation(t, weight);
            loopedDelta = Add(t, loopedDelta);
        }
    }
    if (!(frame.flags & kFrameIgnoreRotation)) {
        NormaliseQuaternion(rotation);
        frame.rotation = rotation;
    }
    if (frame.flags & kFrameIgnoreTranslation) {
        return;
    }
    movement = {delta.x - current.x, delta.y - current.y, delta.z - current.z};
    if (anyLooped) {
        movement = Add(loopedDelta, movement);
    }
    const Vector3 t{translation.x - delta.x, translation.y - delta.y, translation.z - delta.z};
    frame.translation = Add(frame.bonePosition, t);
}

// FrameUpdateCallBackSkinned (0x4D2B90).
void UpdateFrame(const UpdateData& data, std::size_t frameIndex, AnimBlendFrame& frame, AnimBlendClump& clump) {
    if ((frame.flags & kFrameHasVelocity) && clump.extractMovement) {
        if (frame.flags & kFrameHasZVelocity) {
            UpdateWith3dVelocityExtraction(data, frameIndex, frame, clump.movement);
        } else {
            UpdateWithVelocityExtraction(data, frameIndex, frame, clump.movement);
        }
        return;
    }
    const float partial = PartialBlend(data, frameIndex, false);
    Vector3 translation;
    Quaternion rotation{0, 0, 0, 0};
    float translationBlend = 0.0f;
    for (AnimBlendAssociation* association : data.associations) {
        AnimBlendNode& node = association->nodes[frameIndex];
        if (!node.sequence) {
            continue;
        }
        Vector3 t;
        Quaternion q;
        node.Update(t, q, 1.0f - partial);
        if (node.sequence->hasTranslation) {
            translation = Add(t, translation);
            translationBlend = association->blendAmount + translationBlend;
        }
        SumRotation(rotation, q);
    }
    if (!(frame.flags & kFrameIgnoreRotation)) {
        NormaliseQuaternion(rotation);
        frame.rotation = rotation;
    }
    if (!(frame.flags & kFrameIgnoreTranslation)) {
        const Vector3 scaled{translation.x * translationBlend, translation.y * translationBlend,
            translation.z * translationBlend};
        const float rest = 1.0f - translationBlend;
        frame.translation = {rest * frame.bonePosition.x + scaled.x, rest * frame.bonePosition.y + scaled.y,
            rest * frame.bonePosition.z + scaled.z};
    }
}

// RpAnimBlendNodeUpdateKeyFrames (0x4D1570): after off-screen frames, which advanced only
// the root, the other nodes find their keys from the association time.
void UpdateKeyFrames(const UpdateData& data, AnimBlendClump& clump) {
    for (AnimBlendAssociation* association : data.associations) {
        for (std::size_t i = 0; i < clump.frames.size(); ++i) {
            if ((clump.frames[i].flags & kFrameHasVelocity) && clump.extractMovement) {
                continue;
            }
            AnimBlendNode& node = association->nodes[i];
            if (node.sequence) {
                node.FindKeyFrame(association->currentTime);
            }
        }
    }
}

const PedBone kPedBones[] = {{0, -1}, {1, 0}, {2, 1}, {3, 2}, {4, 3}, {5, 4}, {8, 5}, {6, 5}, {7, 5}, {31, 4},
    {32, 31}, {33, 32}, {34, 33}, {35, 34}, {36, 35}, {21, 4}, {22, 21}, {23, 22}, {24, 23}, {25, 24}, {26, 25},
    {302, 3}, {301, 3}, {201, 2}, {41, 1}, {42, 41}, {43, 42}, {44, 43}, {51, 1}, {52, 51}, {53, 52}, {54, 53}};

// RwV3dTransformPoints through the device's matrix callback; the plain row-vector product.
Vector3 TransformPoint(const Vector3& p, const AnimRwMatrix& m) {
    return {p.x * m.right.x + p.y * m.up.x + p.z * m.at.x + m.pos.x, p.x * m.right.y + p.y * m.up.y + p.z * m.at.y + m.pos.y,
        p.x * m.right.z + p.y * m.up.z + p.z * m.at.z + m.pos.z};
}

}

std::span<const PedBone> PedBones() {
    return kPedBones;
}

const char* BoneTagName(int boneId) {
    switch (boneId) {
    case 301: return "R Breast";
    case 302: return "L Breast";
    case 201: return "Belly";
    case 0: return "Root";
    case 1: return "Pelvis";
    case 2: return "Spine";
    case 3: return "Spine1";
    case 4: return "Neck";
    case 5: return "Head";
    case 6: return "L Brow";
    case 7: return "R Brow";
    case 8: return "Jaw";
    case 21: return "Bip01 R Clavicle";
    case 22: return "R UpperArm";
    case 23: return "R Forearm";
    case 24: return "R Hand";
    case 25: return "R Fingers";
    case 26: return "R Finger01";
    case 31: return "Bip01 L Clavicle";
    case 32: return "L UpperArm";
    case 33: return "L Forearm";
    case 34: return "L Hand";
    case 35: return "L Fingers";
    case 36: return "L Finger01";
    case 41: return "L Thigh";
    case 42: return "L Calf";
    case 43: return "L Foot";
    case 44: return "L Toe";
    case 51: return "R Thigh";
    case 52: return "R Calf";
    case 53: return "R Foot";
    case 54: return "R Toe";
    default: return nullptr;
    }
}

AnimRwMatrix RwMatrixFromGltf(const float m[16], std::uint32_t flags) {
    // RW rows are the images of the axes; GTA (x, y, z) = glTF (x, -z, y), so GTA x, y, z
    // are glTF x, -z, y.
    AnimRwMatrix out;
    out.right = {m[0], -m[2], m[1]};
    out.up = {-m[8], m[10], -m[9]};
    out.at = {m[4], -m[6], m[5]};
    out.pos = {m[12], -m[14], m[13]};
    out.flags = flags;
    return out;
}

AnimRwMatrix RwMatrixInvert(const AnimRwMatrix& s) {
    AnimRwMatrix d;
    if (s.flags & 0x20000) {
        return s; // rwMATRIXINTERNALIDENTITY: copied as it is
    }
    if ((s.flags & 3) == 3) {
        d.right = {s.right.x, s.up.x, s.at.x};
        d.up = {s.right.y, s.up.y, s.at.y};
        d.at = {s.right.z, s.up.z, s.at.z};
        d.pos.x = -(s.pos.y * s.right.y + s.pos.x * s.right.x + s.right.z * s.pos.z);
        d.pos.y = -(s.pos.x * s.up.x + s.pos.y * s.up.y + s.pos.z * s.up.z);
        d.pos.z = -(s.at.x * s.pos.x + s.pos.y * s.at.y + s.at.z * s.pos.z);
        d.flags = 3;
        return d;
    }
    d.right.x = s.at.z * s.up.y - s.at.y * s.up.z;
    d.right.y = -(s.at.z * s.right.y - s.at.y * s.right.z);
    d.right.z = s.up.z * s.right.y - s.up.y * s.right.z;
    const float determinant = s.up.x * d.right.y + s.at.x * d.right.z + d.right.x * s.right.x;
    const float inverse = determinant != 0.0f || std::signbit(determinant) ? 1.0f / determinant : 1.0f;
    d.right = {inverse * d.right.x, inverse * d.right.y, inverse * d.right.z};
    d.up.x = -((s.at.z * s.up.x - s.at.x * s.up.z) * inverse);
    d.up.y = (s.at.z * s.right.x - s.at.x * s.right.z) * inverse;
    d.up.z = -((s.up.z * s.right.x - s.up.x * s.right.z) * inverse);
    d.at.x = (s.at.y * s.up.x - s.at.x * s.up.y) * inverse;
    d.at.y = -((s.at.y * s.right.x - s.at.x * s.right.y) * inverse);
    d.at.z = (s.up.y * s.right.x - s.up.x * s.right.y) * inverse;
    d.pos.x = -(d.at.x * s.pos.z + s.pos.y * d.up.x + s.pos.x * d.right.x);
    d.pos.y = -(d.at.y * s.pos.z + s.pos.y * d.up.y + s.pos.x * d.right.y);
    d.pos.z = -(s.pos.y * d.up.z + s.pos.x * d.right.z + d.at.z * s.pos.z);
    d.flags = 0;
    return d;
}

namespace {

// An RwMatrix as the CMatrix that attaches to it (0x59C050): RwMatrix right, up, at and pos are
// CMatrix right, forward, up and position.
Matrix AsCMatrix(const AnimRwMatrix& m) {
    Matrix out;
    out.right = m.right;
    out.forward = m.up;
    out.up = m.at;
    out.position = m.pos;
    return out;
}

// The x87 runs at PC=24: FPATAN, FSIN and FCOS round their result to single precision.
float Fpatan(float y, float x) {
    return static_cast<float>(std::atan2(static_cast<double>(y), static_cast<double>(x)));
}
float Fsin(float a) {
    return static_cast<float>(std::sin(static_cast<double>(a)));
}
float Fcos(float a) {
    return static_cast<float>(std::cos(static_cast<double>(a)));
}

struct EulerAngles {
    float x, y, z;
};

// CMatrix::ConvertToEulerAngles (0x59A840) with the flags ShoulderBoneRotation passes, 0x15: axis
// order i = 2, j = 1, k = 0 (tables 0x866D94, 0x866D9C), not repeating, odd parity (all three
// angles negated at 0x59AA0E) and the rotating frame (x and z swapped at 0x59AA25). The matrix is
// read by rows right (0), forward (1), up (2).
EulerAngles ToEulerAngles15(const Matrix& m) {
    const float a[3][3] = {{m.right.x, m.right.y, m.right.z},
                           {m.forward.x, m.forward.y, m.forward.z},
                           {m.up.x, m.up.y, m.up.z}};
    // 0x59A970..0x59A990: FLD a[j][i], FLD a[i][i], squares and sum rounded, FSQRT.
    const float ji = a[1][2], ii = a[2][2];
    const float cosY = std::sqrt(ji * ji + ii * ii);
    EulerAngles e{};
    if (cosY > std::bit_cast<float>(0x36000000u)) { // 2^-19 (0x866D90)
        e.x = Fpatan(a[0][1], a[0][0]);
        e.y = Fpatan(-a[0][2], cosY);
        e.z = Fpatan(ji, ii);
    } else {
        e.x = Fpatan(-a[1][0], a[1][1]);
        e.y = Fpatan(-a[0][2], cosY);
        e.z = 0.0f;
    }
    return {-e.z, -e.y, -e.x};
}

// CMatrix::ConvertFromEulerAngles (0x59AA40) with flags 0x15: the frame swaps x and z, the parity
// negates all three; each cosine and sine is stored as a float, then the products cc, cs, sc and
// ss, and the rotation rows are formed in the order and grouping of 0x59ABB2..0x59AC40. The
// position stays.
void FromEulerAngles15(Matrix& m, float x, float y, float z) {
    const float ti = -z, tj = -y, th = -x;
    const float ci = Fcos(ti), cj = Fcos(tj), ch = Fcos(th);
    const float si = Fsin(ti), sj = Fsin(tj);
    // FSIN of th stays on the x87 stack (0x59AAE9): the precision control does not round the
    // transcendental instructions, so the three products with it see the unrounded sine.
    const double sh = std::sin(static_cast<double>(th));
    const auto timesSh = [sh](float v) { return static_cast<float>(static_cast<double>(v) * sh); };
    const float cc = ch * ci, cs = timesSh(ci), sc = si * ch, ss = timesSh(si);
    float a[3][3];
    a[2][2] = ch * cj;
    a[2][1] = sc * sj - cs;
    a[2][0] = cc * sj + ss;
    a[1][2] = timesSh(cj);
    a[1][1] = ss * sj + cc;
    a[1][0] = cs * sj - sc;
    a[0][2] = -sj;
    a[0][1] = si * cj;
    a[0][0] = cj * ci;
    m.right = {a[0][0], a[0][1], a[0][2]};
    m.forward = {a[1][0], a[1][1], a[1][2]};
    m.up = {a[2][0], a[2][1], a[2][2]};
}

}

// CPed::ShoulderBoneRotation (0x5DF560) for one arm: the breast gets the upper arm's matrix
// (MOVSD.REP of the 64 bytes), seen from the clavicle (CMatrix::Invert 0x59BDD0 -> 0x59B920, then
// operator* 0x59BE30), its X angle halved (FMUL 0.5 at 0x858B8C, behind the flag at 0x8D21E0 that
// is always set), and taken back through the clavicle. CMatrix::UpdateRW writes the rows and the
// position and clears the matrix type bits (rwMATRIXTYPEMASK | rwMATRIXINTERNALIDENTITY, 0x20003).
AnimRwMatrix ShoulderBoneMatrix(const AnimRwMatrix& upperArm, const AnimRwMatrix& clavicle) {
    const Matrix clavicleMatrix = AsCMatrix(clavicle);
    Matrix relative = Multiply(Invert(clavicleMatrix), AsCMatrix(upperArm));
    const EulerAngles angles = ToEulerAngles15(relative);
    FromEulerAngles15(relative, angles.x * 0.5f, angles.y, angles.z);
    const Matrix breast = Multiply(clavicleMatrix, relative);
    AnimRwMatrix out;
    out.right = breast.right;
    out.up = breast.forward;
    out.at = breast.up;
    out.pos = breast.position;
    out.flags = upperArm.flags & ~0x20003u;
    return out;
}

std::vector<Vector3> SkinBonePositions(std::span<const AnimSkinBone> bones) {
    std::vector<Vector3> positions(bones.size());
    for (std::size_t i = 1; i < bones.size(); ++i) {
        const int parent = bones[i].parent;
        const AnimRwMatrix inverse = RwMatrixInvert(bones[i].inverseBind);
        const AnimRwMatrix& parentMatrix = bones[parent >= 0 ? static_cast<std::size_t>(parent) : 0].inverseBind;
        positions[i] = TransformPoint(inverse.pos, parentMatrix);
    }
    return positions;
}

void AnimBlendClump::InitSkinned(std::span<const AnimSkinBone> bones) {
    const std::vector<Vector3> positions = SkinBonePositions(bones);
    std::vector<AnimBlendFrame> init(bones.size());
    for (std::size_t i = 0; i < bones.size(); ++i) {
        init[i].boneId = bones[i].boneId;
        init[i].bonePosition = positions[i];
    }
    InitFrames(std::move(init));
}

void AnimBlendClump::InitNonSkinned(std::span<const AnimFrameNode> nodes) {
    std::vector<AnimBlendFrame> init(nodes.size());
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        init[i].bonePosition = nodes[i].position;
        init[i].translation = nodes[i].position;
        init[i].nameKey = UppercaseKey(nodes[i].name);
    }
    InitFrames(std::move(init));
    skinned = false;
}

void AnimBlendClump::InitFrames(std::vector<AnimBlendFrame> init) {
    skinned = true;
    frames = std::move(init);
    for (AnimBlendFrame& frame : frames) {
        frame.flags = 0;
    }
    if (!frames.empty()) {
        frames[0].flags = kFrameHasVelocity;
    }
}

std::vector<int> AnimBlendClump::BoneIds() const {
    std::vector<int> ids;
    for (const AnimBlendFrame& frame : frames) {
        ids.push_back(frame.boneId);
    }
    return ids;
}

AnimBlendAssociation& AnimBlendClump::AddAssociation(const AnimBlendHierarchy& hierarchy, std::uint16_t playFlags,
    float startTime, float blendAmount) {
    std::vector<std::uint32_t> nameKeys;
    for (const AnimBlendFrame& frame : frames) {
        nameKeys.push_back(frame.nameKey);
    }
    const std::vector<int> ids = BoneIds();
    AnimBlendAssociation& association = skinned ? associations.emplace_front(ids, hierarchy)
        : associations.emplace_front(nameKeys, hierarchy, AnimBlendAssociation::NotSkinned{});
    association.Start(startTime);
    association.flags = static_cast<std::uint16_t>(association.flags | playFlags);
    association.blendAmount = blendAmount;
    return association;
}

void AnimBlendClump::RemoveAssociation(AnimBlendAssociation& association) {
    for (auto it = associations.begin(); it != associations.end(); ++it) {
        if (&*it == &association) {
            associations.erase(it);
            return;
        }
    }
}

void AnimBlendClump::Update(float timeStep, bool onScreen) {
    if (associations.empty() || frames.empty()) {
        return;
    }
    UpdateData data;
    float totalTime = 0.0f, totalBlend = 0.0f;
    for (auto it = associations.begin(); it != associations.end();) {
        AnimBlendAssociation& association = *it;
        if (!association.UpdateBlend(timeStep)) {
            it = associations.erase(it);
            continue;
        }
        ++it;
        if (association.hierarchy->sequences.empty()) {
            continue;
        }
        if (data.associations.size() < 11) {
            data.associations.push_back(&association);
        }
        if (association.HasFlag(kAnimSynchronised)) {
            totalTime = association.hierarchy->totalTime / association.speed * association.blendAmount + totalTime;
            totalBlend = totalBlend + association.blendAmount;
        } else {
            data.includePartial = true;
        }
    }
    // CAnimBlendAssociation::UpdateTimeStep, inlined with its own operation order.
    for (AnimBlendAssociation& association : associations) {
        if (!association.HasFlag(kAnimPlaying)) {
            continue;
        }
        float rate;
        if (!association.HasFlag(kAnimSynchronised)) {
            rate = association.speed;
        } else if (totalTime == 0.0f) {
            rate = association.hierarchy->totalTime;
        } else {
            rate = association.hierarchy->totalTime / totalTime * totalBlend;
        }
        association.timeStep = rate * timeStep;
    }
    AnimBlendFrame& root = frames[0];
    root.flags = static_cast<std::uint8_t>(root.flags | kFrameUpdating);
    // A compressed root (kFrameCompressed, cutscene clips kept compressed) would take the
    // compressed callbacks, which are not ported.
    if (onScreen) {
        if (root.flags & kFrameNeedsKeyFrameUpdate) {
            UpdateKeyFrames(data, *this);
        }
        for (std::size_t i = 0; i < frames.size(); ++i) {
            UpdateFrame(data, i, frames[i], *this);
        }
        root.flags = static_cast<std::uint8_t>(root.flags & ~kFrameNeedsKeyFrameUpdate);
    } else {
        // FrameUpdateCallBackOffscreen (0x4D2E10): only the frame that moves the ped.
        for (std::size_t i = 0; i < frames.size(); ++i) {
            if ((frames[i].flags & kFrameHasVelocity) && extractMovement) {
                UpdateWithVelocityExtraction(data, i, frames[i], movement);
            }
        }
        root.flags = static_cast<std::uint8_t>(root.flags | kFrameNeedsKeyFrameUpdate);
    }
    for (AnimBlendAssociation& association : associations) {
        association.UpdateTime();
    }
}

}
