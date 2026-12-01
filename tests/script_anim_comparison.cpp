// The named clip of TASK_PLAY_ANIM (ScriptNamedAnim.h): behaviour on a small clump, and with a
// fixture of tools/prepare_script_anim_oracle.py the flags against the executable's own
// PlayAnimScriptCommand block, bit for bit.
#include "ScriptNamedAnim.h"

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

    if (argc > 1 && Compare(argv[1]) != 0) {
        ++failures;
    }
    if (failures == 0) {
        std::printf("script_anim: all checks passed\n");
    }
    return failures == 0 ? 0 : 1;
}
