#include "PlayerControl.h"
#include "PlayerGoToPoint.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <numbers>
#include <sstream>
#include <string>
#include <vector>

// Expectations derived from the gta_sa.exe 1.0 US disassembly of PlayerControlZelda (0x6883D0),
// SetRealMoveAnim (0x60A9C0), ControlButtonSprint (0x60A610) and CalculateNewVelocity (0x5E4C50).
// With a fixture from tools/prepare_player_control_oracle.py the test also replays the
// executable's results bit for bit.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

// Test double for the animation clump; the oracle's Python stubs implement the same rules.
// AddAnimation starts at blend 1, BlendAnimation creates at blend 0 and sets the delta.
struct FakeAssociation {
    std::int32_t id{}, group{};
    sa::AnimAssociationState state;
    bool restoreOnDelete{};
};

float TotalTime(std::int32_t id) {
    switch (id) {
    case sa::move_anim::Walk: return 1.0667f;
    case sa::move_anim::Run: return 0.7333f;
    case sa::move_anim::Sprint: return 0.6f;
    case sa::move_anim::WalkStart: return 0.3333f;
    case sa::move_anim::RunStop: return 0.8f;
    case sa::move_anim::RunStopR: return 0.8667f;
    default: return 2.f;
    }
}

bool Looped(std::int32_t id) {
    using namespace sa::move_anim;
    return id == Walk || id == Run || id == Sprint || id == Idle || id == IdleTired || id == TurnL || id == TurnR;
}

class FakeAnims final : public sa::PlayerMoveAnims {
public:
    explicit FakeAnims(sa::PlayerControl& player, float statsRate = 15.f) : player_(player), statsRate_(statsRate) {}

    std::vector<std::unique_ptr<FakeAssociation>> list;
    int deletions{};

    FakeAssociation* Find(std::int32_t id) {
        for (auto& a : list) {
            if (a->id == id) {
                return a.get();
            }
        }
        return nullptr;
    }
    FakeAssociation& Put(std::int32_t id, float amount, float delta, std::uint16_t flags = sa::anim_flag::Playing) {
        auto a = std::make_unique<FakeAssociation>();
        a->id = id;
        a->state.blendAmount = amount;
        a->state.blendDelta = delta;
        a->state.flags = flags;
        a->state.totalTime = TotalTime(id);
        list.push_back(std::move(a));
        return *list.back();
    }

    sa::AnimAssociationState* GetAssociation(std::int32_t id) override {
        auto* a = Find(id);
        return a ? &a->state : nullptr;
    }
    sa::AnimAssociationState* AddAnimation(std::int32_t group, std::int32_t id) override {
        auto& a = Put(id, 1.f, 0.f, static_cast<std::uint16_t>(sa::anim_flag::Playing
            | (Looped(id) ? sa::anim_flag::Looped : 0)));
        a.group = group;
        return &a.state;
    }
    sa::AnimAssociationState* BlendAnimation(std::int32_t group, std::int32_t id, float delta) override {
        auto* a = Find(id);
        if (!a) {
            a = &Put(id, 0.f, 0.f, static_cast<std::uint16_t>(Looped(id) ? sa::anim_flag::Looped : 0));
            a->group = group;
        }
        a->state.blendDelta = delta;
        a->state.flags |= sa::anim_flag::Playing;
        return &a->state;
    }
    void SetCurrentTime(sa::AnimAssociationState& a, float time) override { a.currentTime = time; }
    void SetRestoreHeadingRateOnDelete(sa::AnimAssociationState& a) override { Owner(a)->restoreOnDelete = true; }
    void DeleteAssociation(sa::AnimAssociationState& a) override {
        auto* owner = Owner(a);
        if (owner->restoreOnDelete) {
            player_.RestoreHeadingRate(statsRate_);
        }
        ++deletions;
        std::erase_if(list, [owner](const auto& p) { return p.get() == owner; });
    }

private:
    FakeAssociation* Owner(sa::AnimAssociationState& a) {
        for (auto& p : list) {
            if (&p->state == &a) {
                return p.get();
            }
        }
        return nullptr;
    }
    sa::PlayerControl& player_;
    float statsRate_;
};

sa::ControllerState Stick(std::int16_t x, std::int16_t y) {
    sa::ControllerState c;
    c.leftStickX = x;
    c.leftStickY = y;
    return c;
}

void PadChecks() {
    sa::PadInput pad;
    pad.Update(Stick(-128, 64));
    Check(pad.GetPedWalkLeftRight() == -128 && pad.GetPedWalkUpDown() == 64, "walk axes read the left stick");
    pad.mode = 4;
    Check(pad.GetPedWalkLeftRight() == 0 && !pad.GetSprint(), "unknown pad modes read nothing");
    pad.mode = 0;
    auto c = Stick(0, 0);
    c.buttonCross = 255;
    pad.Update(c);
    Check(pad.GetSprint() && pad.SprintJustDown(), "cross sprints and was just pressed");
    pad.Update(c);
    Check(pad.GetSprint() && !pad.SprintJustDown(), "held cross is not just pressed");
    pad.mode = 2;
    Check(!pad.GetSprint(), "mode 2 sprints with circle");
    pad.mode = 0;
    c.buttonSquare = 255;
    c.shockButtonL = 255;
    pad.Update(c);
    Check(pad.JumpJustDown() && pad.DuckJustDown(), "square jumps, left shock ducks");
    pad.disablePlayerJump = true;
    Check(!pad.JumpJustDown() && pad.DuckJustDown(), "jump has its own disable flag (+0x11E)");
    pad.disablePlayerControls = 1;
    Check(!pad.DuckJustDown() && pad.GetPedWalkUpDown() == 0 && pad.AimWeaponLeftRight() == 0,
        "disabled controls read nothing");
}

void AngleChecks() {
    constexpr float pi = 3.14159274f;
    Check(sa::LimitRadianAngle(1.f) == 1.f, "angles inside [-pi, pi) stay");
    Check(sa::LimitRadianAngle(pi) == pi - 6.28318548f, "pi wraps to -pi");
    Check(sa::LimitRadianAngle(-4.f) == -4.f + 6.28318548f, "below -pi adds a turn");
    float big = 25.f;
    while (big >= pi) {
        big -= 6.28318548f;
    }
    Check(sa::LimitRadianAngle(1000.f) == big, "inputs clamp to 25 before wrapping");
    Check(std::isnan(sa::LimitRadianAngle(std::nanf(""))), "NaN passes through");
    Check(sa::GetRadianAngleBetweenPoints(0.f, 0.f, -0.f, -128.f) == 0.f, "stick forward is heading 0");
    const float right = sa::GetRadianAngleBetweenPoints(0.f, 0.f, -128.f, 0.f);
    Check(std::fabs(right + 1.5707964f) < 1e-5f, "stick right is heading -pi/2 (facing +X)");
    const float back = sa::GetRadianAngleBetweenPoints(0.f, 0.f, 0.f, 128.f);
    Check(std::fabs(std::fabs(back) - pi) < 1e-6f, "stick back faces -Y");
    Check(sa::TimeCanRunModifier(0.f) == 150.f && sa::TimeCanRunModifier(1000.f) == 3150.f,
        "TIME_CAN_RUN is stamina * 3 + 150");
}

sa::PlayerControlInputs Inputs() {
    sa::PlayerControlInputs in;
    in.timeStep = 1.f;
    in.timeCanRunMax = 150.f;
    in.activeTaskType = 0x3E8; // some primary task that is not a jump
    return in;
}

void WalkAndRunChecks() {
    sa::PlayerControl player;
    FakeAnims anims(player);
    anims.Put(sa::move_anim::Idle, 1.f, 0.f);
    sa::PadInput pad;
    auto in = Inputs();
    pad.Update(Stick(0, -128));
    player.ProcessFrame(pad, in, anims);
    const auto& s = player.State();
    Check(std::fabs(s.moveBlendRatio - 0.07f) < 1e-7f, "move blend ratio rises 0.07 per step");
    Check(s.aimingRotation == 0.f && s.currentRotation == 0.f, "forward keeps heading 0");
    Check(s.moveState == sa::PedMoveState::Walk, "leaving idle walks");
    Check(!anims.Find(sa::move_anim::Idle) && anims.Find(sa::move_anim::WalkStart), "idle replaced by walk start");
    Check(anims.Find(sa::move_anim::Walk)->state.blendAmount == 0.f
        && !(anims.Find(sa::move_anim::Walk)->state.flags & sa::anim_flag::Playing), "walk waits for walk start");

    anims.Find(sa::move_anim::WalkStart)->state.currentTime = 1.f; // finished
    for (int i = 0; i < 40; ++i) {
        player.ProcessFrame(pad, in, anims);
    }
    Check(!anims.Find(sa::move_anim::WalkStart), "finished walk start is deleted");
    const float target = 128.f / 60.f;
    Check(s.moveBlendRatio == std::sqrt(128.f * 128.f) * (1.f / 60.f) && s.moveBlendRatio == target - 0.f,
        "full stick settles at 128/60");
    Check(s.moveState == sa::PedMoveState::Run, "ratio above 2 runs");
    Check(anims.Find(sa::move_anim::Run)->state.blendAmount == 1.f
        && anims.Find(sa::move_anim::Walk)->state.blendAmount == 0.f, "ratio above 2 is all run");

    pad.newState.pedWalk = 1;
    for (int i = 0; i < 40; ++i) {
        player.ProcessFrame(pad, in, anims);
    }
    Check(s.moveBlendRatio == 1.f && s.moveState == sa::PedMoveState::Run, "walk key caps the ratio at 1");
    Check(anims.Find(sa::move_anim::Walk)->state.blendAmount == 1.f, "ratio 1 is all walk");

    pad.newState.pedWalk = 0;
    pad.Update(Stick(0, -90));
    const float ninety = 90.f * (1.f / 60.f);
    player.State().moveBlendRatio = ninety - 0.05f;
    player.ProcessFrame(pad, in, anims);
    Check(s.moveBlendRatio == ninety, "ratio inside the step reaches the target (90/60)");
    Check(anims.Find(sa::move_anim::Walk)->state.blendAmount == 2.f - ninety
        && anims.Find(sa::move_anim::Run)->state.blendAmount == ninety - 1.f, "ratio 1.5 blends walk and run");

    pad.Update(Stick(0, 0));
    player.State().moveBlendRatio = 0.03f;
    player.ProcessFrame(pad, in, anims);
    Check(s.moveBlendRatio == 0.f && s.moveState == sa::PedMoveState::Still, "released stick stops at once");
    Check(anims.Find(sa::move_anim::Idle) && anims.Find(sa::move_anim::Idle)->state.blendDelta == 4.f,
        "standing blends idle in at 4");
}

void HeadingChecks() {
    sa::PlayerControl player;
    FakeAnims anims(player);
    sa::PadInput pad;
    auto in = Inputs();
    pad.Update(Stick(-128, 0)); // left
    player.ProcessFrame(pad, in, anims);
    const auto& s = player.State();
    Check(std::fabs(s.aimingRotation - 1.5707964f) < 1e-5f, "stick left asks for heading +pi/2");
    Check(s.currentRotation == 15.f * 0.0174532924f * 1.f, "the ped turns 15 degrees per step");
    in.cameraOrientation = 1.f;
    player.ProcessFrame(pad, in, anims);
    Check(std::fabs(s.aimingRotation - (1.5707964f - 1.f)) < 1e-5f, "camera orientation is subtracted");
    player.State().currentRotation = 3.f;
    player.State().aimingRotation = 0.f;
    pad.Update(Stick(0, 0));
    player.State().moveBlendRatio = 0.f;
    in.cameraOrientation = 0.f;
    player.State().aimingRotation = -3.f;
    player.CalculateNewHeading(in);
    Check(std::fabs(s.currentRotation - (3.f + 15.f * 0.0174532924f)) < 1e-6f, "turns the short way across pi");
    in.inTheAir = true;
    const float before = s.currentRotation;
    player.CalculateNewHeading(in);
    Check(s.currentRotation == before, "no turn in the air");
}

void SprintChecks() {
    sa::PlayerControl player;
    FakeAnims anims(player);
    sa::PadInput pad;
    auto in = Inputs();
    player.State().timeCanRun = 150.f;
    player.State().moveBlendRatio = 128.f / 60.f;
    anims.Put(sa::move_anim::Walk, 0.f, 0.f);
    anims.Put(sa::move_anim::Run, 1.f, 0.f);
    auto c = Stick(0, -128);
    c.buttonCross = 255;
    pad.Update(c); // tap
    auto out = player.ProcessFrame(pad, in, anims);
    const auto& s = player.State();
    Check(s.moveSpeed == 4.f, "a tap adds 4 to the sprint counter");
    Check(s.moveState == sa::PedMoveState::Sprint && out.statsSprinting, "sprinting state with full run");
    auto* sprint = anims.Find(sa::move_anim::Sprint);
    Check(sprint && sprint->state.blendDelta == 2.f && sprint->state.speed == 1.f, "sprint blends in at 2");
    Check(s.timeCanRun == 149.f, "sprint energy drains timestep * 1 below the threshold");
    for (int i = 0; i < 3; ++i) {
        pad.Update(Stick(0, -128));
        player.ProcessFrame(pad, in, anims);
        pad.Update(c);
        player.ProcessFrame(pad, in, anims);
    }
    Check(s.moveSpeed > 5.f && s.moveSpeed <= 10.f, "taps climb above the threshold, capped at 10");
    Check(sprint->state.speed == std::max(1.f, (s.moveSpeed / 5.f - 1.f) * 0.3f + 1.f), "tapping speeds up the sprint");

    // Holding keeps the counter at 1 at least.
    pad.Update(c);
    for (int i = 0; i < 30; ++i) {
        player.ProcessFrame(pad, in, anims);
    }
    Check(s.moveSpeed == 1.f && s.moveState == sa::PedMoveState::Sprint, "held sprint decays to 1 and keeps sprinting");

    // Exhausted: below -150 the sprint fails and the counter resets.
    player.State().timeCanRun = -150.f;
    player.ProcessFrame(pad, in, anims);
    Check(s.moveSpeed == 0.f && s.moveState == sa::PedMoveState::Run, "no energy: counter reset, sprint winds down");

    // Release the stick: a run-stop plays and freezes the heading.
    sa::PlayerControl stopper;
    FakeAnims stopAnims(stopper, 12.f);
    stopper.State().moveBlendRatio = 0.3f;
    stopper.State().headingChangeRate = 12.f;
    stopAnims.Put(sa::move_anim::Walk, 0.f, 0.f);
    stopAnims.Put(sa::move_anim::Run, 0.f, 0.f);
    stopAnims.Put(sa::move_anim::Sprint, 1.f, 0.f).state.currentTime = 0.1f;
    sa::PadInput still;
    in.statsHeadingChangeRate = 12.f;
    stopper.ProcessFrame(still, in, stopAnims);
    Check(stopAnims.Find(sa::move_anim::RunStop) && stopper.State().headingChangeRate == 0.f,
        "sprint released early in the cycle plays RUN_STOP and stops turning");
    Check(stopAnims.Find(sa::move_anim::Sprint)->state.blendDelta == -1000.f, "sprint cut at -1000");
    Check(stopper.State().moveState == sa::PedMoveState::Walk, "the stopping frame walks (ratio 0)");
    stopper.ProcessFrame(still, in, stopAnims);
    Check(stopper.State().moveState == sa::PedMoveState::Run, "a playing run-stop counts as running");
    stopAnims.DeleteAssociation(stopAnims.Find(sa::move_anim::RunStop)->state);
    Check(stopper.State().headingChangeRate == 12.f, "deleting the run-stop restores the heading rate");
}

void EnergyAndJumpChecks() {
    sa::PlayerControl player;
    FakeAnims anims(player);
    sa::PadInput pad;
    auto in = Inputs();
    player.State().timeCanRun = 100.f;
    player.ProcessFrame(pad, in, anims);
    Check(player.State().timeCanRun == 100.5f, "standing restores half the step");
    player.State().timeCanRun = -10.f;
    anims.list.clear();
    player.ProcessFrame(pad, in, anims);
    Check(anims.Find(sa::move_anim::IdleTired) && (anims.Find(sa::move_anim::IdleTired)->state.flags & 1),
        "out of breath plays IDLE_TIRED");
    in.defaultPlayerMotionGroup = sa::move_anim::MotionGroupFat;
    anims.list.clear();
    player.State().timeCanRun = -10.f;
    player.ProcessFrame(pad, in, anims);
    Check(anims.Find(sa::move_anim::IdleTired)->group == sa::move_anim::GroupFatTired, "fat CJ uses group 0x4C");

    auto c = Stick(0, 0);
    c.buttonSquare = 255;
    pad.Update(c);
    auto out = player.ProcessFrame(pad, in, anims);
    Check(out.jumpRequested && out.clearWeaponTarget, "square starts a jump");
    pad.Update(c);
    out = player.ProcessFrame(pad, in, anims);
    Check(!out.jumpRequested, "holding square does not jump again");
    sa::PadInput again;
    again.Update(c);
    in.cameraMode = 7;
    Check(!player.ProcessFrame(again, in, anims).jumpRequested, "no jump in sniper mode");
    in.cameraMode = 4;
    in.activeTaskType = 0xD3;
    Check(!player.ProcessFrame(again, in, anims).jumpRequested
        && player.ProcessFrame(again, in, anims).clearWeaponTarget == true, "no second jump task");
    in.activeTaskType = 0x3E8;
    in.inTheAir = true;
    Check(!player.ProcessFrame(again, in, anims).clearWeaponTarget, "no jump in the air");
}

// --- executable fixture --------------------------------------------------------------

float Bits(const std::string& token) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(token, nullptr, 16)));
}

std::string Hex(float value) {
    std::ostringstream text;
    text << std::hex << std::bit_cast<std::uint32_t>(value);
    return text.str();
}

struct Reader {
    std::istringstream in;
    std::string Next() {
        std::string token;
        if (!(in >> token)) {
            throw std::runtime_error("short fixture line");
        }
        return token;
    }
    long Int() { return std::stol(Next()); }
    float F() { return Bits(Next()); }
};

void ReadState(Reader& r, sa::PlayerPedState& s) {
    s.moveState = static_cast<sa::PedMoveState>(r.Int());
    s.currentRotation = r.F();
    s.aimingRotation = r.F();
    s.headingChangeRate = r.F();
    s.resetWalkAnims = r.Int() != 0;
    s.moveBlendRatio = r.F();
    s.timeCanRun = r.F();
    s.moveSpeed = r.F();
    s.adrenaline = r.Int() != 0;
    s.adrenalineEndTime = static_cast<std::uint32_t>(r.Int());
    s.sprintDisabled = r.Int() != 0;
}

void ReadAssociations(Reader& r, std::vector<FakeAssociation>& list) {
    const long count = r.Int();
    for (long i = 0; i < count; ++i) {
        FakeAssociation a;
        a.id = static_cast<std::int32_t>(r.Int());
        a.group = static_cast<std::int32_t>(r.Int());
        a.state.blendAmount = r.F();
        a.state.blendDelta = r.F();
        a.state.currentTime = r.F();
        a.state.speed = r.F();
        a.state.timeStep = r.F();
        a.state.flags = static_cast<std::uint16_t>(r.Int());
        a.state.totalTime = r.F();
        a.restoreOnDelete = r.Int() != 0;
        list.push_back(a);
    }
}

bool Same(float a, float b) {
    return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b);
}

int CompareFixture(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot open " << path << '\n';
        return 1;
    }
    std::string line;
    int cases{}, mismatches{};
    while (std::getline(file, line)) {
        const bool isGoTo = line.rfind("goto ", 0) == 0;
        if (line.rfind("case ", 0) != 0 && !isGoTo) {
            continue;
        }
        Reader r{std::istringstream(line.substr(5))};
        // A "goto" line: CTaskSimpleGoToPoint's fields and what it reads of the ped come first.
        sa::GoToPointTask task;
        sa::GoToPointPed goPed;
        if (isGoTo) {
            task.moveState = static_cast<sa::PedMoveState>(r.Int());
            task.target = {r.F(), r.F(), r.F()};
            task.radius = r.F();
            task.ikFlags = static_cast<std::uint8_t>(r.Int());
            task.flags = static_cast<std::uint8_t>(r.Int());
            task.lastPosition = {r.F(), r.F(), r.F()};
            goPed.position = {r.F(), r.F(), r.F()};
            goPed.moveSpeedX = r.F();
            goPed.moveSpeedY = r.F();
            goPed.ignoreHeightCheck = r.Int() != 0;
        }
        sa::PlayerControlInputs in;
        in.timeStep = r.F();
        in.timeInMilliseconds = static_cast<std::uint32_t>(r.Int());
        in.cameraOrientation = r.F();
        in.cameraMode = static_cast<std::int16_t>(r.Int());
        in.statsHeadingChangeRate = r.F();
        in.timeCanRunMax = sa::TimeCanRunModifier(r.F());
        in.animGroup = static_cast<std::int32_t>(r.Int());
        in.defaultPlayerMotionGroup = static_cast<std::int32_t>(r.Int());
        in.pedState = static_cast<std::int32_t>(r.Int());
        in.activeTaskType = static_cast<std::int32_t>(r.Int());
        const unsigned long flags = std::stoul(r.Next(), nullptr, 16);
        bool* bools[] = {&in.attached, &in.heavyWeapon, &in.standingOnUntouchedStatic, &in.holdingEntityWithAnim,
            &in.surfaceCantSprint, &in.runAnimIsSprintAnim, &in.inTheAir, &in.landing, &in.canDuck,
            &in.taskFighting, &in.taskUseGun, &in.taskDuck, &in.taskThrow, &in.taskJetPack,
            &in.buildingWithinHalfMetre, &in.doesNotGetTired, &in.adrenalineCheat, &in.avoidJumpingAndDucking};
        for (std::size_t i = 0; i < std::size(bools); ++i) {
            *bools[i] = (flags >> i) & 1;
        }
        sa::PadInput pad;
        pad.mode = static_cast<std::int16_t>(r.Int());
        pad.disablePlayerControls = static_cast<std::int16_t>(r.Int());
        pad.disablePlayerDuck = r.Int() != 0;
        pad.disablePlayerJump = r.Int() != 0;
        for (auto* state : {&pad.newState, &pad.oldState}) {
            auto* fields = reinterpret_cast<std::int16_t*>(state);
            for (int i = 0; i < 24; ++i) {
                fields[i] = static_cast<std::int16_t>(r.Int());
            }
        }
        sa::PlayerControl player;
        ReadState(r, player.State());
        FakeAnims anims(player, in.statsHeadingChangeRate);
        std::vector<FakeAssociation> before;
        ReadAssociations(r, before);
        for (const auto& a : before) {
            anims.list.push_back(std::make_unique<FakeAssociation>(a));
        }
        if (r.Next() != "=") {
            throw std::runtime_error("fixture separator");
        }
        sa::PlayerPedState expected;
        ReadState(r, expected);
        std::vector<FakeAssociation> after;
        ReadAssociations(r, after);
        sa::PlayerControlOutputs expectedOut;
        expectedOut.duckRequested = r.Int() != 0;
        expectedOut.clearWeaponTarget = r.Int() != 0;
        expectedOut.jumpRequested = r.Int() != 0;
        expectedOut.statsSprinting = r.Int() != 0;
        expectedOut.statsRunning = r.Int() != 0;
        expectedOut.timeScaleSet = r.Int() != 0;
        expectedOut.timeScale = r.F();

        sa::PlayerControlOutputs out;
        std::ostringstream diff;
        if (isGoTo) {
            // CTaskSimpleGoToPoint::ProcessPed, then the heading turn and the energy step.
            const bool done = sa::ProcessPlayerGoToPoint(player, task, goPed, pad, in, anims, out);
            if (in.pedState != 0x37) {
                player.CalculateNewHeading(in);
            }
            player.UpdateSprintEnergy(in);
            const bool expectedDone = r.Int() != 0;
            const auto expectedIk = static_cast<std::uint8_t>(r.Int());
            const auto expectedFlags = static_cast<std::uint8_t>(r.Int());
            const sa::Vector3 expectedLast{r.F(), r.F(), r.F()};
            if (done != expectedDone) diff << " done " << done << "!=" << expectedDone;
            if (task.ikFlags != expectedIk) diff << " ik " << int(task.ikFlags) << "!=" << int(expectedIk);
            if (task.flags != expectedFlags) diff << " flags " << int(task.flags) << "!=" << int(expectedFlags);
            if (!Same(task.lastPosition.x, expectedLast.x) || !Same(task.lastPosition.y, expectedLast.y)
                || !Same(task.lastPosition.z, expectedLast.z)) diff << " last";
        } else {
            out = player.ProcessFrame(pad, in, anims);
        }
        const auto& s = player.State();
        if (s.moveState != expected.moveState) diff << " moveState " << int(s.moveState) << "!=" << int(expected.moveState);
        if (!Same(s.currentRotation, expected.currentRotation)) diff << " cur " << Hex(s.currentRotation) << "!=" << Hex(expected.currentRotation);
        if (!Same(s.aimingRotation, expected.aimingRotation)) diff << " aim " << Hex(s.aimingRotation) << "!=" << Hex(expected.aimingRotation);
        if (!Same(s.headingChangeRate, expected.headingChangeRate)) diff << " rate";
        if (s.resetWalkAnims != expected.resetWalkAnims) diff << " reset";
        if (!Same(s.moveBlendRatio, expected.moveBlendRatio)) diff << " mbr " << Hex(s.moveBlendRatio) << "!=" << Hex(expected.moveBlendRatio);
        if (!Same(s.timeCanRun, expected.timeCanRun)) diff << " timeCanRun " << Hex(s.timeCanRun) << "!=" << Hex(expected.timeCanRun);
        if (!Same(s.moveSpeed, expected.moveSpeed)) diff << " moveSpeed " << Hex(s.moveSpeed) << "!=" << Hex(expected.moveSpeed);
        if (s.adrenaline != expected.adrenaline) diff << " adrenaline";
        if (out.duckRequested != expectedOut.duckRequested) diff << " duck";
        if (out.clearWeaponTarget != expectedOut.clearWeaponTarget) diff << " clearTarget";
        if (out.jumpRequested != expectedOut.jumpRequested) diff << " jump";
        if (out.statsSprinting != expectedOut.statsSprinting) diff << " statsSprint";
        if (out.statsRunning != expectedOut.statsRunning) diff << " statsRun";
        if (out.timeScaleSet != expectedOut.timeScaleSet || (out.timeScaleSet && !Same(out.timeScale, expectedOut.timeScale))) diff << " timeScale";
        std::vector<const FakeAssociation*> live;
        for (const auto& a : anims.list) {
            live.push_back(a.get());
        }
        std::ranges::sort(live, {}, &FakeAssociation::id);
        std::ranges::sort(after, {}, &FakeAssociation::id);
        if (live.size() != after.size()) {
            diff << " associations " << live.size() << "!=" << after.size();
        } else {
            for (std::size_t i = 0; i < live.size(); ++i) {
                const auto& a = *live[i];
                const auto& e = after[i];
                if (a.id != e.id || a.group != e.group || !Same(a.state.blendAmount, e.state.blendAmount)
                    || !Same(a.state.blendDelta, e.state.blendDelta) || !Same(a.state.currentTime, e.state.currentTime)
                    || !Same(a.state.speed, e.state.speed) || a.state.flags != e.state.flags
                    || a.restoreOnDelete != e.restoreOnDelete) {
                    diff << " assoc id " << e.id << " (" << a.id << ")";
                }
            }
        }
        ++cases;
        if (!diff.str().empty()) {
            if (++mismatches <= 20) {
                std::cerr << "case " << cases << ':' << diff.str() << '\n';
            }
        }
    }
    std::cout << cases << " executable cases, " << mismatches << " mismatches\n";
    return cases > 0 && mismatches == 0 ? 0 : 1;
}

}

int main(int argc, char** argv) {
    PadChecks();
    AngleChecks();
    WalkAndRunChecks();
    HeadingChecks();
    SprintChecks();
    EnergyAndJumpChecks();
    if (failures) {
        return 1;
    }
    std::cout << "Player control behaviour checks passed.\n";
    if (argc > 1) {
        return CompareFixture(argv[1]);
    }
}
