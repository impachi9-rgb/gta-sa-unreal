// The named clip of TASK_PLAY_ANIM (ScriptNamedAnim.h) and the script objects' clips and
// placement (ScriptObjects.h): behaviour on a small clump, and with a fixture of
// tools/prepare_script_anim_oracle.py the flags against the executable's own
// PlayAnimScriptCommand and PLAY_OBJECT_ANIM blocks, bit for bit.
#include "ScriptNamedAnim.h"
#include "ScriptObjects.h"

#include "AnimBlendHierarchy.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace {
int failures = 0;
void Check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

int Compare(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("FAIL: cannot open %s\n", path);
        return 1;
    }
    std::string line;
    int cases = 0, mismatches = 0;
    while (std::getline(in, line)) {
        std::istringstream row(line);
        std::string tag;
        if (line.rfind("O ", 0) == 0) {
            int objectLoop, playOnce;
            unsigned objectExpected;
            if (row >> tag >> objectLoop >> playOnce >> objectExpected) {
                const unsigned got = sa::PlayObjectAnimFlags(objectLoop != 0, playOnce != 0);
                ++cases;
                if (got != objectExpected && ++mismatches <= 10) {
                    std::printf("MISMATCH %s: port %u\n", line.c_str(), got);
                }
            }
            continue;
        }
        int command, loop, lockX, lockY, lockFinal, time;
        unsigned expected;
        if (!(row >> tag >> command >> loop >> lockX >> lockY >> lockFinal >> time >> expected) || tag != "F") {
            continue;
        }
        sa::ScriptAnimParams p;
        p.command = command;
        p.loop = loop != 0;
        p.lockX = lockX != 0;
        p.lockY = lockY != 0;
        p.lockFinal = lockFinal != 0;
        p.time = time;
        const unsigned got = sa::PlayAnimScriptFlags(p);
        ++cases;
        if (got != expected) {
            if (++mismatches <= 10) {
                std::printf("MISMATCH %s: port %u\n", line.c_str(), got);
            }
        }
    }
    std::printf("%d flag cases, %d mismatches\n", cases, mismatches);
    return cases > 0 && mismatches == 0 ? 0 : 1;
}
}

int main(int argc, char** argv) {
    using namespace sa;
    // The shop scripts' own calls: CLO_IN (delta 4, hold the last frame), CLO_POSE_LOOP (loop).
    ScriptAnimParams cloIn{0x0812, false, false, false, true, -1};
    Check(PlayAnimScriptFlags(cloIn) == kAnimPartial, "CLO_IN: partial, held");
    ScriptAnimParams poseLoop{0x0812, true, false, false, false, -1};
    Check(PlayAnimScriptFlags(poseLoop) == (kAnimPartial | kAnimLooped | kAnimFinishAutoRemove), "CLO_POSE_LOOP");
    ScriptAnimParams timed{0x0605, false, true, true, false, 2000};
    Check(PlayAnimScriptFlags(timed) ==
              (kAnimPartial | kAnimLooped | kAnimExtractVelocity | kAnimExtractXVelocity | kAnimFinishAutoRemove),
          "timed without a held frame loops");
    Check(!PlayAnimScriptInterruptable(0x0812) && PlayAnimScriptInterruptable(0x0605), "0x0812 only");

    AnimBlendHierarchy hierarchy;
    hierarchy.name = "CLO_IN";
    hierarchy.totalTime = 2.0f;
    AnimBlendClump clump;
    AnimBlendAssociation& a = clump.AddAssociation(hierarchy, PlayAnimScriptFlags(cloIn), 0.0f, 1.0f);
    Check(FindAssociationByName(clump, "clo_in") == &a, "found without regard to case");
    Check(FindAssociationByName(clump, "CLO_OUT") == nullptr, "another name: none");
    a.currentTime = 2.0f;
    Check(AnimProgress(a) == 1.0f, "held at the end: 1.0");
    a.currentTime = 0.5f;
    Check(AnimProgress(a) == 0.25f, "a quarter");
    Check(AbortNamedAnimImmediately(a), "partial clip aborts itself");
    Check(a.blendDelta == -1000.0f && a.HasFlag(kAnimBlendAutoRemove), "blend out at -1000, auto remove");
    AnimBlendAssociation& full = clump.AddAssociation(hierarchy, kAnimLooped, 0.0f, 1.0f);
    Check(!AbortNamedAnimImmediately(full) && full.HasFlag(kAnimBlendAutoRemove), "full clip left to the caller");

    AnimBlendAssociation& old = clump.AddAssociation(hierarchy, kAnimPartial, 0.0f, 1.0f);
    ReleaseNamedAnim(old, false);
    Check(old.blendDelta == -4.0f && old.HasFlag(kAnimBlendAutoRemove), "replaced: fades at -4");
    AnimBlendAssociation& held = clump.AddAssociation(hierarchy, kAnimPartial, 0.0f, 1.0f);
    ReleaseNamedAnim(held, true);
    Check(held.blendDelta == 0.0f && held.HasFlag(kAnimBlendAutoRemove), "held last frame: stays until removed");
    AnimBlendAssociation& fading = clump.AddAssociation(hierarchy, kAnimPartial, 0.0f, 1.0f);
    fading.blendDelta = -8.0f;
    ReleaseNamedAnim(fading, false);
    Check(fading.blendDelta == -8.0f, "already fading: its delta stays");

    // Script objects (ScriptObjects.h). The wardrobe's and clothes shops' door: PLAY_OBJECT_ANIM
    // CLO_POSE_OUT_O with loop 0, play once 1 -> no flags; loop and hold -> 2 | 8.
    Check(PlayObjectAnimFlags(false, true) == 0, "object clip played once: no flags");
    Check(PlayObjectAnimFlags(true, false) == (kAnimLooped | 8), "object clip looped and held");
    Check(EntityAreaVisible(kScriptObjectAreaCode, 14) && EntityAreaVisible(kScriptObjectAreaCode, 0),
          "a script object (area 13) is drawn in every area");
    Check(EntityAreaVisible(14, 14) && !EntityAreaVisible(0, 14) && !EntityAreaVisible(14, 0), "other areas: only their own");
    Check(ScriptObjectType(false, 0xFF) == kObjectTypeMission && ScriptObjectType(true, 0xFF) == kObjectTypeExternalScript &&
              ScriptObjectType(false, 3) == kObjectTypeExternalScript,
          "object type 2 for a mission, 6 for an external script or a brain");
    int groundCalls = 0;
    const auto ground = [&groundCalls](float, float) { ++groundCalls; return 12.5f; };
    Check(ScriptObjectZ(1.f, 2.f, 1002.2f, true, -0.5f, ground) == 1002.2f && groundCalls == 0, "NO_OFFSET keeps z");
    Check(ScriptObjectZ(1.f, 2.f, 10.0f, false, -0.75f, ground) == 10.75f, "CREATE_OBJECT adds minus the box's min z");
    Check(ScriptObjectZ(1.f, 2.f, -100.0f, true, -0.5f, ground) == 12.5f && groundCalls == 1, "-100 takes the ground");
    Check(ScriptObjectZ(1.f, 2.f, -99.9f, true, -0.5f, ground) == -99.9f && groundCalls == 1, "above -100 does not");
    Check(ScriptObjectZ(1.f, 2.f, -1000.0f, false, -0.5f, ground) == 13.0f && groundCalls == 2, "ground plus offset");

    Check(ScriptObjectHeadingRadians(90.0f) == 90.0f * 0.017453292f, "heading in radians");
    Check(ScriptObjectHeadingRadians(-90.0f) == 270.0f * 0.017453292f, "below 0: +360");
    Check(ScriptObjectHeadingRadians(450.0f) == 90.0f * 0.017453292f, "above 360: -360");
    Check(ScriptObjectHeadingRadians(360.0f) == 360.0f * 0.017453292f, "360 is kept");

    // A door clump: one frame "DOOR" below the clump frame, a two-key clip that turns it.
    ScriptObjectClump door;
    door.nodes.push_back({"DOOR", -1, {0.f, 0.f, 0.f}});
    Check(!IsObjectPlayingAnim(door, "CLO_POSE_OUT_O"), "uninitialised clump plays nothing");
    AnimBlendHierarchy open;
    open.name = "CLO_Pose_Out_O";
    open.totalTime = 1.0f;
    AnimBlendSequence sequence;
    sequence.name = "DOOR";
    sequence.nameKey = UppercaseKey("DOOR");
    sequence.hasTranslation = true;
    sequence.frames.push_back({{0.f, 0.f, 0.f, 1.f}, 0.0f, {0.f, 0.f, 0.f}});
    sequence.frames.push_back({{0.f, 0.f, 0.70710677f, 0.70710677f}, 1.0f, {0.5f, 0.f, 0.f}});
    open.sequences.push_back(sequence);
    AnimManager anims;
    AnimBlendAssociation* played = PlayObjectAnim(anims, door, open, 4.0f, false, true);
    Check(played != nullptr && door.initialised && !door.clump.extractMovement, "first clip initialises the clump");
    Check(IsObjectPlayingAnim(door, "clo_pose_out_o") && !IsObjectPlayingAnim(door, "CLO_POSE_IN_O"), "playing by name");
    for (int step = 0; step < 60; ++step) {
        UpdateObjectAnim(door, 1.0f, true); // 60 steps of 20 ms
    }
    Check(ObjectAnimCurrentTime(door, "CLO_POSE_OUT_O") == 1.0f, "held at its end after 1.2 s");
    Check(door.clump.frames.size() == 1 && door.clump.frames[0].translation.x == 0.5f,
          "the root frame takes the clip's translation (no velocity extraction on an object)");
    Check(ObjectAnimCurrentTime(door, "CLO_POSE_IN_O") == 0.0f, "another clip: 0");

    if (argc > 1 && Compare(argv[1]) != 0) {
        ++failures;
    }
    if (failures == 0) {
        std::printf("script_anim: all checks passed\n");
    }
    return failures == 0 ? 0 : 1;
}
