// Behaviour of the ported ped animation playback (AnimBlendHierarchy.h, AnimBlendClump.h).
// With a fixture argument it also compares against the executable (anim_blend_comparison).
#include "AnimBlendClump.h"

#include <cmath>
#include <iostream>
#include <string>

int RunAnimBlendComparison(const char* path);

namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool Near(float a, float b, float tolerance = 1e-5f) {
    return std::fabs(a - b) <= tolerance;
}

// A two-bone clip: the root turns a quarter turn about GTA z and walks 1 m along GTA y in
// one second; bone 1 holds still.
sa::AnimClip WalkClip() {
    const float s = std::sqrt(0.5f);
    sa::AnimClip clip;
    clip.name = "walk";
    sa::AnimTrack root;
    root.bone = "Root";
    root.boneId = 0;
    root.rotationTimes = {0.0f, 0.5f, 1.0f};
    // glTF axes: a turn about GTA z is a turn about glTF y.
    root.rotations = {{0, 0, 0, 1}, {0, s, 0, s}, {0, 0, 0, 1}};
    root.translationTimes = root.rotationTimes;
    // GTA y = glTF -z.
    root.translations = {{0, 0, 0}, {0, 0, -0.5f}, {0, 0, -1.0f}};
    sa::AnimTrack spine;
    spine.bone = "Spine";
    spine.boneId = 1;
    spine.rotationTimes = {0.0f};
    spine.rotations = {{0, 0, 0, 1}};
    clip.tracks = {root, spine};
    return clip;
}

void Hierarchy() {
    sa::AnimBlendHierarchy h;
    Check(sa::BuildAnimBlendHierarchy(WalkClip(), h), "the clip builds");
    Check(h.loadedCompressed, "keys on the 16-bit grid compress");
    Check(Near(h.totalTime, 1.0f), "the clip lasts until its latest key");
    const auto& root = h.sequences[0];
    Check(root.hasTranslation && root.frames.size() == 3, "the root keeps its translations");
    Check(root.frames[0].deltaTime == 0.0f && Near(root.frames[1].deltaTime, 0.5f), "times become deltas");
    Check(Near(root.frames[2].translation.y, 1.0f) && root.frames[2].translation.z == 0.0f,
        "translations are in GTA axes");
    Check(Near(root.frames[1].rotation.z, std::sqrt(0.5f), 1e-3f), "rotations are in GTA axes");

    std::int16_t steps = 0;
    Check(sa::CompressedSteps(0.5f / 4096.0f, 4096.0f, steps) && steps == 1, "halves round away from zero");
    Check(sa::CompressedSteps(-0.5f / 4096.0f, 4096.0f, steps) && steps == -1, "negative halves too");
    Check(!sa::CompressedSteps(9.0f, 4096.0f, steps), "values beyond 16 bits do not compress");

    sa::AnimClip big = WalkClip();
    big.tracks[0].translations[2].y = 40.0f; // beyond 32 m: the clip stays in floats
    Check(sa::BuildAnimBlendHierarchy(big, h) && !h.loadedCompressed, "a clip beyond the steps stays in floats");

    sa::AnimClip started = WalkClip();
    started.tracks[0].rotationStart = started.tracks[0].translationStart = 0.25f;
    Check(sa::BuildAnimBlendHierarchy(started, h) && Near(h.totalTime, 1.25f) &&
              Near(h.sequences[0].frames[0].deltaTime, 0.25f),
        "a sampler's start delays the first key");

    sa::AnimClip flipped = WalkClip();
    flipped.tracks[0].rotations[1] = {0, -std::sqrt(0.5f), 0, -std::sqrt(0.5f)};
    Check(sa::BuildAnimBlendHierarchy(flipped, h) && h.sequences[0].frames[1].rotation.w > 0.0f,
        "the loader puts a key in the hemisphere of the one before");
    Check(sa::UppercaseKey("root") == sa::UppercaseKey("ROOT") && sa::UppercaseKey("") == 0xFFFFFFFFu,
        "keys ignore case");
    Check(sa::BindingName("Pelvis.001") == "Pelvis" && sa::BindingName("Pelvis.01") == "Pelvis.01",
        "Blender's suffix is removed");
}

void Node() {
    float theta = 0.0f, inv = 0.0f;
    sa::CalcTheta(1.0f, theta, inv);
    Check(theta == 0.0f && inv == 0.0f, "equal keys have no angle");
    sa::CalcTheta(0.0f, theta, inv);
    Check(Near(theta, 1.5707964f) && Near(inv, 1.0f), "perpendicular keys");
    const sa::Quaternion a{0, 0, 0, 1}, b{0, 0, 1, 0};
    const sa::Quaternion half = sa::SlerpKeys(a, b, theta, inv, 0.5f);
    Check(Near(half.z, std::sqrt(0.5f)) && Near(half.w, std::sqrt(0.5f)), "slerp half way");
    // Beyond a quarter turn the game interpolates towards -to.
    sa::CalcTheta(-0.5f, theta, inv);
    const sa::Quaternion c{0, 0, 0.8660254f, -0.5f};
    const sa::Quaternion start = sa::SlerpKeys(a, c, theta, inv, 0.0f);
    Check(Near(start.w, 1.0f) && Near(start.z, 0.0f), "t = 0 gives from");
    const sa::Quaternion end = sa::SlerpKeys(a, c, theta, inv, 1.0f);
    Check(Near(end.z, -0.8660254f) && Near(end.w, 0.5f), "t = 1 gives -to past a quarter turn");
    sa::Quaternion zero{0, 0, 0, 0};
    sa::NormaliseQuaternion(zero);
    Check(zero.w == 1.0f, "a zero sum normalises to identity");
}

void Playback() {
    sa::AnimBlendHierarchy h;
    sa::BuildAnimBlendHierarchy(WalkClip(), h);
    sa::AnimBlendClump clump;
    std::vector<sa::AnimBlendFrame> frames(2);
    frames[0].boneId = 0;
    frames[1].boneId = 1;
    frames[1].bonePosition = {0.1f, 0.2f, 0.3f};
    clump.InitFrames(frames);
    Check(clump.frames[0].flags == sa::kFrameHasVelocity, "the root extracts velocity");
    auto& walk = clump.AddAssociation(h, sa::kAnimLooped | sa::kAnimExtractVelocity, 0.0f, 1.0f);
    float moved = 0.0f;
    for (int i = 0; i < 50; ++i) {
        clump.Update(0.02f);
        moved += clump.movement.y;
    }
    Check(Near(moved, 1.0f, 1e-4f), "a loop moves the ped by the root's forward travel");
    Check(Near(clump.frames[0].translation.y, 0.0f, 1e-5f), "the extracted travel leaves the bone");
    Check(Near(clump.frames[1].translation.x, 0.1f) && Near(clump.frames[1].translation.z, 0.3f),
        "bones without translation keys sit at their bone position");
    Check(walk.HasFlag(sa::kAnimPlaying) && (walk.currentTime < 1e-4f || walk.currentTime > 1.0f - 1e-4f),
        "a looped clip wraps");
    clump.Update(0.25f);
    Check(Near(clump.frames[0].rotation.z, std::sin(3.14159265f / 8), 2e-2f), "the root turns with its keys");

    // A non-looped clip with FINISH_AUTO_REMOVE fades out at 4 per second and goes away.
    sa::AnimBlendClump once;
    once.InitFrames(frames);
    once.AddAssociation(h, sa::kAnimFinishAutoRemove, 0.9f, 1.0f);
    once.Update(0.2f);
    Check(once.associations.size() == 1 && once.associations.front().HasFlag(sa::kAnimBlendAutoRemove),
        "the end of the clip starts the fade");
    for (int i = 0; i < 10; ++i) {
        once.Update(0.02f);
    }
    Check(once.associations.size() == 1, "fading takes a quarter second");
    for (int i = 0; i < 5; ++i) {
        once.Update(0.02f);
    }
    Check(once.associations.empty(), "the faded association is removed");

    // Two synchronised clips share one cycle: the blend-weighted mean of their lengths.
    sa::AnimClip slowClip = WalkClip();
    for (auto& track : slowClip.tracks) {
        for (float& t : track.rotationTimes) {
            t *= 2.0f;
        }
        for (float& t : track.translationTimes) {
            t *= 2.0f;
        }
    }
    sa::AnimBlendHierarchy slow;
    sa::BuildAnimBlendHierarchy(slowClip, slow);
    sa::AnimBlendClump pair;
    pair.InitFrames(frames);
    auto& fast = pair.AddAssociation(h, sa::kAnimLooped | sa::kAnimSynchronised, 0.0f, 0.5f);
    auto& slowAssoc = pair.AddAssociation(slow, sa::kAnimLooped | sa::kAnimSynchronised, 0.0f, 0.5f);
    pair.Update(0.15f);
    Check(Near(fast.currentTime / h.totalTime, slowAssoc.currentTime / slow.totalTime),
        "synchronised clips keep the same phase");
    Check(Near(fast.timeStep, 0.1f), "the shared cycle is 1.5 s");
}

void Matrices() {
    sa::AnimRwMatrix m;
    m.right = {0, 1, 0};
    m.up = {-1, 0, 0};
    m.at = {0, 0, 1};
    m.pos = {1, 2, 3};
    m.flags = 3;
    const sa::AnimRwMatrix i = sa::RwMatrixInvert(m);
    Check(Near(i.pos.x, -2) && Near(i.pos.y, 1) && Near(i.pos.z, -3) && i.flags == 3, "orthonormal inverse");
    m.flags = 0;
    const sa::AnimRwMatrix g = sa::RwMatrixInvert(m);
    Check(Near(g.pos.x, -2) && Near(g.pos.y, 1) && Near(g.pos.z, -3) && g.flags == 0, "general inverse");
    const float gltf[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 2, 3, 1};
    const sa::AnimRwMatrix t = sa::RwMatrixFromGltf(gltf, 0);
    Check(t.pos.x == 1 && t.pos.y == -3 && t.pos.z == 2 && t.up.y == 1 && t.at.z == 1, "glTF to GTA axes");
    Check(sa::PedBones().size() == 32 && sa::PedBones()[6].boneId == 8, "the stock HAnim order");
    // CPed::ShoulderBoneRotation: an upper arm turned by 0.8 rad about the clavicle's right
    // axis (the X angle) leaves the breast turned by half that, at the upper arm's position.
    sa::AnimRwMatrix clavicle;
    clavicle.pos = {1, 2, 3};
    sa::AnimRwMatrix arm;
    arm.up = {0, std::cos(0.8f), -std::sin(0.8f)};
    arm.at = {0, std::sin(0.8f), std::cos(0.8f)};
    arm.pos = {1, 2, 4};
    const sa::AnimRwMatrix breast = sa::ShoulderBoneMatrix(arm, clavicle);
    Check(Near(breast.up.y, std::cos(0.4f)) && Near(breast.up.z, -std::sin(0.4f)) &&
              Near(breast.at.y, std::sin(0.4f)) && Near(breast.right.x, 1) && Near(breast.pos.x, 1) &&
              Near(breast.pos.z, 4),
        "the breast takes half the upper arm's X turn");
    // A turn about the clavicle's at axis is kept whole.
    sa::AnimRwMatrix turned;
    turned.right = {std::cos(0.5f), std::sin(0.5f), 0};
    turned.up = {-std::sin(0.5f), std::cos(0.5f), 0};
    const sa::AnimRwMatrix whole = sa::ShoulderBoneMatrix(turned, sa::AnimRwMatrix{});
    Check(Near(whole.right.x, std::cos(0.5f)) && Near(whole.right.y, std::sin(0.5f)) &&
              Near(whole.up.x, -std::sin(0.5f)),
        "the breast keeps the upper arm's turn about the at axis");
    Check(std::string(sa::BoneTagName(41)) == "L Thigh" && !sa::BoneTagName(9), "bone names");
}

}

int main(int argc, char** argv) {
    Hierarchy();
    Node();
    Playback();
    Matrices();
    int result = failures == 0 ? 0 : 1;
    if (argc > 1 && RunAnimBlendComparison(argv[1]) != 0) {
        result = 1;
    }
    return result;
}
