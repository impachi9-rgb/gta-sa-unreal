// The player's motion group: CPlayerPed::ProcessAnimGroups (0x6098F0) and ReApplyMoveAnims
// (0x609650). Behaviour checks from the disassembly; with a fixture from
// tools/prepare_player_anim_groups_oracle.py the test replays the executable's choices.
#include "AnimBlendClump.h"
#include "AnimManager.h"
#include "PlayerAnimGroups.h"
#include "ExeTablesForTests.h"

#include <bit>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {
int failures = 0;

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::printf("FAIL %s\n", what.c_str());
        ++failures;
    }
}

sa::PlayerAnimGroupInputs Holding(std::int32_t weapon, std::int32_t motion = 0x36) {
    sa::PlayerAnimGroupInputs in;
    in.weaponObjectType = weapon;
    in.defaultPlayerMotionGroup = motion;
    return in;
}

void Behaviour() {
    using namespace sa::player_anim_group;
    Check(sa::ProcessPlayerAnimGroup(Player, Holding(0)) == Player, "unarmed walks as the player");
    Check(sa::ProcessPlayerAnimGroup(Player, Holding(22)) == Player, "a pistol keeps the player group");
    Check(sa::ProcessPlayerAnimGroup(Player, Holding(28)) == Player, "a micro uzi keeps the player group");
    Check(sa::ProcessPlayerAnimGroup(Player, Holding(31)) == TwoArmed, "the M4 is two-handed");
    Check(sa::ProcessPlayerAnimGroup(Player, Holding(25, 0x37)) == TwoArmed + 1, "a fat player's shotgun");
    Check(sa::ProcessPlayerAnimGroup(Player, Holding(35)) == Rocket, "the rocket launcher");
    Check(sa::ProcessPlayerAnimGroup(Player, Holding(5, 0x38)) == BaseballBat + 2, "a muscular player's bat");
    Check(sa::ProcessPlayerAnimGroup(Player, Holding(37)) == Chainsaw, "the flame thrower");
    sa::PlayerAnimGroupInputs jet = Holding(35);
    jet.jetPack = true;
    Check(sa::ProcessPlayerAnimGroup(Player, jet) == Rocket, "the rocket launcher is checked before the jetpack");
    jet.weaponObjectType = 31;
    Check(sa::ProcessPlayerAnimGroup(Player, jet) == JetPack, "the jetpack before two-handed guns");
    sa::PlayerAnimGroupInputs mask = Holding(22);
    mask.wearingBalaclava = true;
    Check(sa::ProcessPlayerAnimGroup(Player, mask) == Sneak, "a balaclava sneaks");
    // Strafing with the mouse camera keeps the group, shifted by the default motion group.
    sa::PlayerAnimGroupInputs strafe = Holding(0, 0x37);
    strafe.fpsMoveHeading = 1.5f;
    strafe.using3rdPersonMouseCam = true;
    strafe.canStrafeOrMouseControl = true;
    Check(sa::ProcessPlayerAnimGroup(TwoArmed, strafe) == TwoArmed + 1, "strafing shifts a kept group");
    strafe.fpsMoveHeading = 0.5f;
    Check(sa::ProcessPlayerAnimGroup(TwoArmed, strafe) == Player + 1, "inside 50 degrees the weapon decides");
    sa::PlayerAnimGroupInputs second = Holding(0);
    second.pedType = 1;
    second.modelAnimType = 0x37;
    Check(sa::ProcessPlayerAnimGroup(Player, second) == 0x37, "the second player keeps its model's group");
}

sa::AnimBlendHierarchy Clip(const std::string& name) {
    sa::AnimBlendHierarchy h;
    h.name = name;
    sa::AnimBlendSequence root;
    root.name = "Root";
    root.boneId = 0;
    root.frames.push_back({{0, 0, 0, 1}, 0.0f, {0, 0, 0}});
    root.frames.push_back({{0, 0, 0, 1}, 1.0f, {0, 0, 0}});
    h.sequences.push_back(root);
    h.totalTime = 1.0f;
    return h;
}

void ReApply() {
    sa::AnimManager anims;
    // The stock player (0x36) and two-handed (0x3C) groups with synthetic clips in their blocks.
    std::vector<std::string> blocks;
    std::vector<std::vector<sa::AnimBlendHierarchy>> clips;
    std::set<std::string> seen;
    for (const std::int32_t group : {0x36, 0x3C}) {
        const sa::StockAnimAssocDefinition& def = sa::StockAnimAssocDefinitions()[group];
        std::size_t block = 0;
        while (block < blocks.size() && blocks[block] != def.blockName) {
            ++block;
        }
        if (block == blocks.size()) {
            blocks.push_back(def.blockName);
            clips.emplace_back();
        }
        for (const char* name : def.animNames) {
            std::string upper(name);
            for (char& c : upper) {
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
            if (*name && seen.insert(upper).second) {
                clips[block].push_back(Clip(name));
            }
        }
    }
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        anims.LoadAnimBlock(blocks[i], std::move(clips[i]));
    }
    anims.CreateAnimAssocGroups();
    sa::AnimBlendClump clump;
    std::vector<sa::AnimBlendFrame> frames(1);
    frames[0].boneId = 0;
    clump.InitFrames(std::move(frames));
    sa::AnimBlendAssociation* walk = anims.AddAnimation(clump, 0x36, 0);
    sa::AnimBlendAssociation* idle = anims.AddAnimation(clump, 0x36, 3);
    Check(walk && idle, "the player group has walk and idle");
    if (!walk || !idle) {
        return;
    }
    walk->blendAmount = 0.25f;
    walk->blendDelta = 2.0f;
    int missing = 0;
    Check(sa::ReApplyMoveAnims(anims, clump, 0x36, &missing) == 0 && missing == 0, "the same group changes nothing");
    Check(sa::ReApplyMoveAnims(anims, clump, 0x3C, &missing) == 2 && missing == 0, "walk and idle are replaced");
    Check(walk->HasFlag(sa::kAnimBlendAutoRemove) && walk->blendDelta == -1000.0f, "the old walk fades out");
    sa::AnimBlendAssociation* armed = sa::RpAnimBlendClumpGetAssociation(clump, 0);
    Check(armed && armed != walk && armed->groupId == 0x3C, "walk_armed is first in the list");
    Check(armed && armed->blendAmount == 0.25f && armed->blendDelta == 2.0f, "the blend is copied");
}

int Compare(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::printf("FAIL: cannot open %s\n", path);
        return 1;
    }
    int cases = 0, mismatches = 0;
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream s(line);
        std::int32_t current, mouse, strafe, object, modelType, weapon, jetPack, balaclava, pedType, modelAnim,
            motion, wantGroup, wantReapply;
        std::uint32_t heading;
        s >> current >> heading >> mouse >> strafe >> object >> modelType >> weapon >> jetPack >> balaclava >> pedType >>
            modelAnim >> motion >> wantGroup >> wantReapply;
        if (!s) {
            std::printf("FAIL: bad line %d\n", cases + 1);
            return 1;
        }
        sa::PlayerAnimGroupInputs in;
        in.fpsMoveHeading = std::bit_cast<float>(heading);
        in.using3rdPersonMouseCam = mouse != 0;
        in.canStrafeOrMouseControl = strafe != 0;
        // CVisibilityPlugins::GetClumpModelInfo of m_pWeaponObject: its m_weaponInfo when the
        // model is a weapon model (MODEL_INFO_WEAPON, 4), otherwise 0.
        in.weaponObjectType = object && modelType == 4 ? weapon : 0;
        in.jetPack = jetPack != 0;
        in.wearingBalaclava = balaclava != 0;
        in.pedType = pedType;
        in.modelAnimType = modelAnim;
        in.defaultPlayerMotionGroup = motion;
        const std::int32_t group = sa::ProcessPlayerAnimGroup(current, in);
        const int reapply = group != current ? 1 : 0;
        if (group != wantGroup || reapply != wantReapply) {
            if (++mismatches <= 10) {
                std::printf("MISMATCH line %d: group %d reapply %d, executable %d %d\n", cases + 1, group, reapply,
                            wantGroup, wantReapply);
            }
        }
        ++cases;
    }
    std::printf("player anim groups: %d cases, %d mismatches\n", cases, mismatches);
    return mismatches == 0 && cases > 0 ? 0 : 1;
}
} // namespace

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    Behaviour();
    ReApply();
    int result = failures ? 1 : 0;
    if (argc > 1) {
        result |= Compare(argv[1]);
    }
    if (!failures) {
        std::printf("player anim groups behaviour: ok\n");
    }
    return result;
}
