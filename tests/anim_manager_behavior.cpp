#include "AnimManager.h"
#include "AnimManagerMoveAnims.h"
#include "ExeTablesForTests.h"

#include <cmath>
#include <iostream>
#include <set>
#include <string>
#include <vector>

// Expectations from the gta_sa.exe 1.0 US disassembly of CAnimManager (0x5BC910, 0x4D3BA0,
// 0x4D3CC0, 0x4D3AA0, 0x4D3B30, 0x4D4610) on synthetic clips and an invented animgrp.dat. With
// a fixture from tools/prepare_anim_manager_oracle.py the test also replays the executable.
int RunAnimManagerComparison(const char* path);

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

// A clip with a root key at 0 and 1 s that moves forward 1 m.
sa::AnimBlendHierarchy Clip(const std::string& name) {
    sa::AnimBlendHierarchy h;
    h.name = name;
    sa::AnimBlendSequence root;
    root.name = "Root";
    root.boneId = 0;
    root.hasTranslation = true;
    root.frames.push_back({{0, 0, 0, 1}, 0.0f, {0, 0, 0}});
    root.frames.push_back({{0, 0, 0, 1}, 1.0f, {0, 1, 0}});
    h.sequences.push_back(root);
    h.totalTime = 1.0f;
    return h;
}

const char* kAnimgrp =
    "# invented groups\r\n"
    "man, ped, walkcycle, 6\r\n"
    "\twalk_civi \r\n"
    "  run_civi\r\n"
    "sprint_panic\n"
    "idle_stance\n"
    "roadcross\n"
    "walk_start\n"
    "end\n"
    "\n"
    "short ped walkcycle 3\n"
    " walk_civi\n"
    "end\n";

// Block "ped" with a synthetic clip for every name of the stock default group.
void LoadPed(sa::AnimManager& manager) {
    std::vector<sa::AnimBlendHierarchy> clips;
    std::set<std::string> seen;
    for (const char* name : sa::StockAnimAssocDefinitions()[0].animNames) {
        std::string upper(name);
        for (char& c : upper) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        if (*name && seen.insert(upper).second) {
            clips.push_back(Clip(name));
        }
    }
    Check(manager.LoadAnimBlock("PED", std::move(clips)) == 0, "ped is block 0");
}

sa::AnimBlendClump PedClump() {
    sa::AnimBlendClump clump;
    std::vector<sa::AnimBlendFrame> frames;
    for (const sa::PedBone& bone : sa::PedBones()) {
        sa::AnimBlendFrame frame;
        frame.boneId = bone.boneId;
        frames.push_back(frame);
    }
    clump.InitFrames(std::move(frames));
    return clump;
}

void StockTable() {
    const auto stock = sa::StockAnimAssocDefinitions();
    Check(stock.size() == 118, "118 stock definitions");
    Check(std::string(stock[0].groupName) == "default" && std::string(stock[0].blockName) == "ped"
        && stock[0].animNames.size() == 191, "default group");
    Check(std::string(stock[54].groupName) == "player" && stock[54].animNames.size() == 6, "player group 54");
    Check(std::string(stock[76].groupName) == "fat_tired" && stock[76].descriptors[0].animId == 10, "fat_tired 0x4C");
    Check(std::string(stock[1].groupName) == "door" && stock[1].modelIndex == -1, "door has no model");
    for (const auto& d : stock) {
        Check(d.descriptors.size() >= d.animNames.size(), std::string(d.groupName) + " descriptors cover names");
    }
    Check(stock[7].descriptors.size() == 15, "bmx reads 15 bike descriptors");
    Check(sa::StdAnimDescriptors()[0].flags == 0x162 && sa::StdAnimDescriptors()[6].flags == 0x44, "aStdAnimDescs");
}

void Definitions() {
    sa::AnimManager manager;
    std::string error;
    Check(manager.ReadAnimAssociationDefinitions(kAnimgrp, &error), "animgrp reads: " + error);
    const auto& d = manager.Definitions();
    Check(d.size() == 120, "two groups added");
    Check(d[118].groupName == "man" && d[118].blockName == "ped" && d[118].modelIndex == 7, "man header");
    Check(d[118].animNames.size() == 6 && d[118].animNames[0] == "walk_civi" && d[118].animNames[5] == "walk_start",
        "man names, commas and controls as spaces");
    Check(d[119].animNames.size() == 3 && d[119].animNames[0] == "walk_civi" && d[119].animNames[1].empty(),
        "short group keeps empty names");
    Check(manager.FindPedAnimGroup("man") == 118 && manager.FindPedAnimGroup("MAN") == 120, "case-sensitive lookup");

    sa::AnimManager overflow;
    Check(!overflow.ReadAnimAssociationDefinitions("g ped walkcycle 1\na\nb\nend\n", &error), "too many names");
    sa::AnimManager longName;
    Check(!longName.ReadAnimAssociationDefinitions("g ped walkcycle 1\nabcdefghijklmnopqrstuvwxyz\nend\n", &error),
        "a 26-character name overflows the 24-byte buffer");
    sa::AnimManager full;
    std::string many;
    for (int i = 0; i < 28; ++i) {
        many += "g" + std::to_string(i) + " ped walkcycle 0\nend\n";
    }
    Check(!full.ReadAnimAssociationDefinitions(many, &error) && full.Definitions().size() == 145, "0x91 definitions");
}

void Groups() {
    sa::AnimManager manager;
    manager.ReadAnimAssociationDefinitions(kAnimgrp);
    LoadPed(manager);
    std::vector<std::string> problems;
    manager.CreateAnimAssocGroups(&problems);
    const sa::AnimAssocGroup& man = manager.Group(118);
    Check(man.created && man.idOffset == 0 && man.groupId == 118 && man.associations.size() == 6, "man group");
    Check(man.associations[0].flags == 0x162 && man.associations[3].flags == 0x2 && man.associations[4].flags == 0x1C,
        "aStdAnimDescs flags by position");
    Check(man.associations[1].hierarchy && man.associations[1].hierarchy->name == "run_civi", "clip by name");
    const sa::AnimAssocGroup& shortGroup = manager.Group(119);
    Check(shortGroup.associations[1].animId == -1 && !shortGroup.associations[1].hierarchy
        && shortGroup.associations[1].flags == 0x162, "empty name: no clip, flags still set");
    Check(manager.Group(0).created && manager.Group(0).associations[137].animId == 137, "default group TURN_L");
    Check(!manager.Group(2).created, "bikes block not loaded");
    Check(manager.GetAnimGroupName(54) == std::string("player"), "group name");
    // Other groups of block ped name clips the synthetic block lacks; man and default have all.
    bool onlyOthers = !problems.empty();
    for (const std::string& p : problems) {
        onlyOthers = onlyOthers && p.find(": no clip ") != std::string::npos && !p.starts_with("man:")
            && !p.starts_with("default:") && !p.starts_with("short:");
    }
    Check(onlyOthers, "missing clips reported for the other groups only");
}

void ClumpOperations() {
    sa::AnimManager manager;
    manager.ReadAnimAssociationDefinitions(kAnimgrp);
    LoadPed(manager);
    manager.CreateAnimAssocGroups();
    sa::AnimBlendClump clump = PedClump();

    sa::AnimBlendAssociation* walk = manager.AddAnimation(clump, 118, 0);
    Check(walk && walk->flags == (0x162 | sa::kAnimBlockReferenced | sa::kAnimPlaying), "AddAnimation flags");
    Check(walk->blendAmount == 1.f && walk->groupId == 118 && walk->animId == 0, "AddAnimation blend and ids");
    clump.Update(0.25f);
    sa::AnimBlendAssociation* run = manager.AddAnimation(clump, 118, 1);
    Check(run->currentTime == walk->currentTime && run->HasFlag(sa::kAnimPlaying), "synchronised to the walk");
    Check(sa::RpAnimBlendClumpGetAssociation(clump, 1) == run, "GetAssociation finds the newest");

    // Blending in the idle fades the moving clips.
    run->blendAmount = 0.5f;
    sa::AnimBlendAssociation* idle = manager.BlendAnimation(clump, 118, 3, 4.f);
    Check(idle->blendAmount == 0.f && idle->blendDelta == 4.f, "new blend starts at 0 with the delta");
    Check(walk->blendDelta == -4.f && run->blendDelta == -2.f && walk->HasFlag(sa::kAnimBlendAutoRemove),
        "others fade by blend * delta");
    walk->blendAmount = 0.01f;
    walk->blendDelta = 0.f;
    manager.BlendAnimation(clump, 118, 3, 4.f);
    Check(walk->blendDelta == -0.05f, "fade at least 0.05");
    Check(idle->blendDelta == 4.f, "running: (1 - blend) * delta");
    idle->currentTime = idle->hierarchy->totalTime;
    idle->flags = static_cast<std::uint16_t>(idle->flags & ~sa::kAnimPlaying);
    manager.BlendAnimation(clump, 118, 3, 8.f);
    Check(idle->currentTime == 0.f && idle->HasFlag(sa::kAnimPlaying), "finished clip restarts");

    // A partial clip fades only partial ones, and only to a faster fade.
    sa::AnimBlendAssociation* cross = manager.BlendAnimation(clump, 118, 4, 2.f);
    Check(cross->blendAmount == 0.f && cross->blendDelta == 2.f, "partial starts at 0");
    Check(!idle->HasFlag(sa::kAnimPartial) && idle->blendDelta == 8.f, "non-partial untouched by a partial");
    cross->blendAmount = 1.f;
    cross->blendDelta = -10.f;
    Check(manager.BlendAnimation(clump, 0, 10, 2.f) != nullptr, "IDLE_TIRED (partial) blends");
    Check(cross->blendDelta == -10.f, "partial keeps a faster fade");

    const std::size_t before = clump.associations.size();
    sa::DeleteAnimAssociation(clump, *cross);
    Check(clump.associations.size() + 1 == before, "delete unlinks");
    Check(manager.AddAnimation(clump, 118, 9) == nullptr && manager.BlendAnimation(clump, 119, 1, 1.f) == nullptr,
        "ids outside the group or without a clip");
}

void MoveAnims() {
    sa::AnimManager manager;
    manager.ReadAnimAssociationDefinitions(kAnimgrp);
    LoadPed(manager);
    manager.CreateAnimAssocGroups();
    sa::AnimBlendClump clump = PedClump();
    sa::PlayerControl player;
    sa::PadInput pad;
    sa::PlayerControlInputs in;
    in.animGroup = 118;
    sa::ControllerState forward;
    forward.leftStickY = -128;
    for (int frame = 0; frame < 60; ++frame) {
        clump.Update(0.05f);
        pad.Update(frame < 40 ? forward : sa::ControllerState{});
        sa::AnimManagerMoveAnims anims(manager, clump, player, in.statsHeadingChangeRate);
        player.ProcessFrame(pad, in, anims);
        anims.Commit();
        for (sa::AnimBlendAssociation& a : clump.associations) {
            sa::AnimAssociationState* view = anims.GetAssociation(a.animId);
            if (view && anims.AssociationOf(*view) == &a) {
                Check(view->blendAmount == a.blendAmount && view->flags == a.flags, "view written back");
            }
        }
        if (frame == 30) {
            const sa::AnimBlendAssociation* walk = sa::RpAnimBlendClumpGetAssociation(clump, sa::move_anim::Walk);
            const sa::AnimBlendAssociation* run = sa::RpAnimBlendClumpGetAssociation(clump, sa::move_anim::Run);
            Check(walk && run && walk->groupId == 118, "walk and run from the ped's group");
            Check(player.State().moveState == sa::PedMoveState::Run, "running with the stick held");
            Check(!sa::RpAnimBlendClumpGetAssociation(clump, sa::move_anim::Idle), "idle deleted on start");
        }
    }
    Check(sa::RpAnimBlendClumpGetAssociation(clump, sa::move_anim::Idle) != nullptr, "idle after release");

    // The run-stop callback runs when BLEND_AUTO_REMOVE removes the association.
    sa::AnimBlendAssociation* stop = nullptr;
    {
        sa::AnimManagerMoveAnims anims(manager, clump, player, 15.f);
        sa::AnimAssociationState* view = anims.AddAnimation(0, sa::move_anim::RunStop);
        anims.SetRestoreHeadingRateOnDelete(*view);
        view->blendDelta = -4.f;
        stop = anims.AssociationOf(*view);
    }
    Check(stop->HasFlag(sa::kAnimBlendAutoRemove) && stop->blendDelta == -4.f, "view committed");
    player.State().headingChangeRate = 0.f;
    for (int i = 0; i < 20 && sa::RpAnimBlendClumpGetAssociation(clump, sa::move_anim::RunStop); ++i) {
        clump.Update(0.1f);
    }
    Check(!sa::RpAnimBlendClumpGetAssociation(clump, sa::move_anim::RunStop), "run stop faded out");
    Check(player.State().headingChangeRate == 15.f, "RestoreHeadingRate on auto-remove");
}

void Shift() {
    const sa::Vector3 up{0, 0, 1};
    sa::PedAnimShift s = sa::PedAnimShiftToWorld(0.25f, 0.5f, {1, 0, 0}, {0, 1, 0}, up);
    Check(s.x == 0.25f && s.y == 0.5f, "flat ground, heading 0");
    s = sa::PedAnimShiftToWorld(0.f, 0.5f, {0, 1, 0}, {-1, 0, 0}, up);
    Check(s.x == -0.5f && s.y == 0.f, "heading 90 degrees");
    // A slope along the forward axis shortens the forward step by its cosine.
    const float c = std::sqrt(0.5f);
    s = sa::PedAnimShiftToWorld(0.f, 1.f, {1, 0, 0}, {0, c, c}, {0, -c, c});
    Check(std::fabs(s.y - 1.f * c) < 1e-6f, "uphill forward shift is the slope cosine (dot 0: full)");
    s = sa::PedAnimShiftToWorld(0.f, 1.f, {1, 0, 0}, {0, 1, 0}, {0, -c, c});
    Check(std::fabs(s.y - c) < 1e-6f, "forward against a 45 degree normal");
    s = sa::PedAnimShiftToWorld(1.f, 1.f, {1, 0, 0}, {0, 1, 0}, {0, 2, 0});
    Check(s.x == 1.f && s.y == 0.f, "a dot beyond 1 clamps the cosine to 0");
}

}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    if (argc > 1) {
        return RunAnimManagerComparison(argv[1]);
    }
    StockTable();
    Definitions();
    Groups();
    ClumpOperations();
    MoveAnims();
    Shift();
    if (failures == 0) {
        std::cout << "anim manager behavior: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
