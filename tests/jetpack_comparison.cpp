// CTaskSimpleJetPack (JetPack.h): ProcessPed with ProcessControlInput, ProcessThrust,
// DropJetPack and MakeAbortable, and CAEPedAudioEntity::UpdateJetPack, compared bit for bit
// with tools/prepare_jetpack_oracle.py. Without a fixture only the headless behaviour checks run.
#include "JetPack.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <deque>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>

namespace {
unsigned failures{}, checks{};
std::string where;
std::map<std::string, unsigned> byText;
void Check(bool condition, const char* text) {
    ++checks;
    if (!condition) ++byText[text];
    if (!condition && failures++ < 40) std::cerr << where << ": " << text << '\n';
}
float F(std::istream& in) {
    std::uint32_t bits{};
    in >> bits;
    return std::bit_cast<float>(bits);
}
std::uint32_t U(std::istream& in) { std::uint32_t u{}; in >> u; return u; }
long long I(std::istream& in) { long long i{}; in >> i; return i; }
std::uint32_t B(float f) { return std::bit_cast<std::uint32_t>(f); }
sa::Vector3 V(std::istream& in) { const float x = F(in), y = F(in), z = F(in); return {x, y, z}; }
void Same(std::istream& in, float value, const char* text) { Check(U(in) == B(value), text); }
void Same(std::istream& in, long long value, const char* text) { Check(I(in) == value, text); }

struct Sequence {
    sa::JetPackTask task;
    sa::JetPackPed ped;
    sa::JetPackAudio audio;
};

void ReadStart(std::istream& in, Sequence& s) {
    sa::JetPackTask& t = s.task;
    t = sa::JetPackTask::Make();
    t.hasClump = true; // the oracle's ProcessAnims always has the clump
    t.isFinished = I(in) != 0;
    t.switchedWeapons = I(in) != 0;
    t.thrustStop = I(in) != 0;
    t.thrustFwd = static_cast<std::int8_t>(I(in));
    t.thrustStrafe = F(in);
    t.thrustAngle = F(in);
    t.legSwingFwd = F(in);
    t.legSwingSide = F(in);
    t.legTwist = F(in);
    t.legSwingFwdSpeed = F(in);
    t.legSwingSideSpeed = F(in);
    t.prevVelocity = V(in);
    t.hasFx[0] = I(in) != 0;
    t.hasFx[1] = I(in) != 0;
    sa::JetPackPed& p = s.ped;
    p.matrix.right = V(in);
    p.matrix.forward = V(in);
    p.matrix.up = V(in);
    p.matrix.position = V(in);
    p.moveSpeed = V(in);
    p.mass = F(in);
    p.physicalFlags = static_cast<std::uint8_t>(I(in));
    p.isStanding = I(in) != 0;
    p.wasStanding = I(in) != 0;
    p.moveState = static_cast<std::int32_t>(I(in));
    p.isPlayer = I(in) != 0;
    p.health = F(in);
    p.currentRotation = F(in);
    p.aimingRotation = F(in);
    p.moveBlendRatio = F(in);
    p.hasTargetedObject = I(in) != 0;
    p.targetedObjectPosition = V(in);
    p.checkColAboveHead = false;
    s.audio = {};
    s.audio.playing = I(in) != 0;
    s.audio.sounds[0] = s.audio.sounds[1] = s.audio.sounds[2] = s.audio.playing;
    s.audio.volume1 = F(in);
    s.audio.volume2 = F(in);
    s.audio.volume3 = F(in);
    s.audio.speedMult = F(in);
}

sa::JetPackFrame ReadFrame(std::istream& in) {
    sa::JetPackFrame f;
    f.timeStep = F(in);
    f.timeInMilliseconds = U(in);
    f.useMouse3rdPerson = I(in) != 0;
    f.cameraFront = V(in);
    f.lookDirection = static_cast<std::int32_t>(I(in));
    f.cameraOrientation = F(in);
    f.groundHeightBbTop = F(in);
    f.armWeaponWithPlayerOnFoot = I(in) != 0;
    f.pad.walkUpDown = static_cast<std::int16_t>(I(in));
    f.pad.walkLeftRight = static_cast<std::int16_t>(I(in));
    f.pad.brake = static_cast<std::int16_t>(I(in));
    f.pad.accelerate = static_cast<std::int16_t>(I(in));
    f.pad.exitVehicle = I(in) != 0;
    f.pad.target = I(in) != 0;
    f.pad.lookBehind = I(in) != 0;
    f.pad.lookLeft = I(in) != 0;
    f.pad.lookRight = I(in) != 0;
    return f;
}

void CompareFrame(std::istream& in, Sequence& s, bool ended, const sa::JetPackRequests& r) {
    const sa::JetPackTask& t = s.task;
    Same(in, ended ? 1LL : 0LL, "ProcessPed result");
    Same(in, t.isFinished ? 1LL : 0LL, "m_bIsFinished");
    Same(in, t.switchedWeapons ? 1LL : 0LL, "m_bSwitchedWeapons");
    Same(in, t.thrustStop ? 1LL : 0LL, "m_nThrustStop");
    Same(in, static_cast<long long>(t.thrustFwd), "m_nThrustFwd");
    Same(in, t.thrustStrafe, "m_fThrustStrafe");
    Same(in, t.thrustAngle, "m_fThrustAngle");
    Same(in, t.legSwingFwd, "m_fLegSwingFwd");
    Same(in, t.legSwingSide, "m_fLegSwingSide");
    Same(in, t.legTwist, "m_fLegTwist");
    Same(in, t.legSwingFwdSpeed, "m_fLegSwingFwdSpeed");
    Same(in, t.legSwingSideSpeed, "m_fLegSwingSideSpeed");
    Same(in, t.legSwingFwdSpeed, "m_fLegSwingFwdSpeed (+0x24)");
    Same(in, t.legSwingSideSpeed, "m_fLegSwingSideSpeed (+0x28)");
    Same(in, t.prevVelocity.x, "m_vecOldSpeed.x");
    Same(in, t.prevVelocity.y, "m_vecOldSpeed.y");
    Same(in, t.prevVelocity.z, "m_vecOldSpeed.z");
    Same(in, t.hasFx[0] ? 1LL : 0LL, "FX left");
    Same(in, t.hasFx[1] ? 1LL : 0LL, "FX right");
    const sa::JetPackPed& p = s.ped;
    Same(in, p.moveSpeed.x, "move speed x");
    Same(in, p.moveSpeed.y, "move speed y");
    Same(in, p.moveSpeed.z, "move speed z");
    Same(in, p.aimingRotation, "m_fAimingRotation");
    Same(in, p.moveBlendRatio, "m_fMoveBlendRatio");
    Same(in, p.isStanding ? 1LL : 0LL, "bIsStanding");
    Same(in, p.checkColAboveHead ? 1LL : 0LL, "bCheckColAboveHead");
    Same(in, r.removeWeapon ? 1LL : 0LL, "RemoveWeaponWhenEnteringVehicle");
    Same(in, r.replaceWeapon ? 1LL : 0LL, "ReplaceWeaponWhenExitingVehicle");
    Same(in, r.processPlayerWeapon ? 1LL : 0LL, "ProcessPlayerWeapon");
    Same(in, r.audioTurnOn ? 1LL : 0LL, "TurnOnJetPack");
    Same(in, r.audioTurnOff ? 1LL : 0LL, "TurnOffJetPack");
    // Kill runs once per FX system that exists; the port reports both together.
    const long long kills = I(in);
    Check((kills != 0) == r.killFx, "FxSystem_c::Kill");
    const long long pickups = I(in);
    Check(pickups == (r.createPickup ? 1 : 0), "GenerateNewOne");
    if (pickups) {
        Same(in, r.pickupNear.x, "pickup x");
        Same(in, r.pickupNear.y, "pickup y");
        Same(in, r.pickupNear.z, "pickup z");
        Same(in, 0x172LL, "pickup model");
        Same(in, 5LL, "pickup type");
    }
    const sa::JetPackAudio& a = s.audio;
    Same(in, a.volume1, "audio +0x84");
    Same(in, a.volume2, "audio +0x88");
    Same(in, a.volume3, "audio +0x8C");
    Same(in, a.speedMult, "audio +0x90");
    for (int i = 0; i < 3; ++i) {
        static const char* const volumes[3] = {"sound 0 volume", "sound 1 volume", "sound 2 volume"};
        static const char* const speeds[3] = {"sound 0 speed", "sound 1 speed", "sound 2 speed"};
        Same(in, a.soundVolume[i], volumes[i]);
        Same(in, a.soundSpeed[i], speeds[i]);
    }
}

int Fixture(const char* path) {
    std::ifstream file(path);
    if (!file) {
        std::cerr << "cannot open " << path << '\n';
        return 1;
    }
    Sequence s;
    std::string line;
    unsigned sequences = 0, frames = 0;
    sa::JetPackFrame frame;
    bool ended = false;
    sa::JetPackRequests requests;
    while (std::getline(file, line)) {
        std::istringstream in(line);
        std::string tag;
        in >> tag;
        if (tag == "S") {
            ReadStart(in, s);
            ++sequences;
        } else if (tag == "F") {
            frame = ReadFrame(in);
        } else if (tag == "R") {
            const long long count = I(in);
            auto values = std::make_shared<std::deque<std::int32_t>>();
            for (long long i = 0; i < count; ++i) values->push_back(static_cast<std::int32_t>(I(in)));
            frame.rand = [values] {
                if (values->empty()) return 0;
                const std::int32_t v = values->front();
                values->pop_front();
                return v;
            };
            ++frames;
            where = "sequence " + std::to_string(sequences) + " frame " + std::to_string(frames);
            requests = {};
            ended = s.task.ProcessPed(s.ped, frame, true, requests);
            if (requests.audioUpdate) {
                s.audio.Update(requests.audioThrustFwd, requests.audioThrustAngle);
            }
            Check(values->empty(), "rand draws");
        } else if (tag == "O") {
            CompareFrame(in, s, ended, requests);
        }
    }
    std::cout << "jetpack fixture: " << sequences << " sequences, " << frames << " frames, " << checks
              << " checks, " << failures << " failures\n";
    for (const auto& [text, count] : byText) std::cout << "  " << count << "  " << text << '\n';
    return failures == 0 && frames > 0 ? 0 : 1;
}

// Headless checks of the behaviour the fixture's random cases rarely isolate.
int Behaviour() {
    where = "behaviour";
    // Hovering with no input: the nominal thrust (0.8 g) against no gravity here climbs; the
    // speed settles under the drag.
    {
        sa::JetPackTask t = sa::JetPackTask::Make();
        sa::JetPackPed p;
        sa::JetPackFrame f;
        sa::JetPackRequests r;
        const bool ended = t.ProcessPed(p, f, false, r);
        Check(!ended && !t.hasClump && !r.animsNeeded, "no clump before the model is loaded");
        Check(r.removeWeapon && t.switchedWeapons, "the weapon goes away on the first step");
        r = {};
        t.ProcessPed(p, f, true, r);
        Check(t.hasClump && r.animsNeeded && r.audioTurnOn && r.audioUpdate, "flying once the model is loaded");
        Check(p.moveSpeed.z > 0.f && p.moveSpeed.z < 0.008f * 0.8f + 1e-6f, "nominal thrust lifts");
    }
    // Forward thrust tilts with the stick and full thrust fades above ground + 100.
    {
        sa::JetPackPed low, high;
        high.matrix.position.z = 130.f;
        for (sa::JetPackPed* p : {&low, &high}) {
            sa::JetPackTask t = sa::JetPackTask::Make();
            t.hasClump = true;
            t.switchedWeapons = true;
            sa::JetPackFrame f;
            f.pad.accelerate = 255;
            sa::JetPackRequests r;
            t.ProcessPed(*p, f, true, r);
            Check(t.thrustFwd == 1, "accelerate thrusts forward");
        }
        Check(low.moveSpeed.z > high.moveSpeed.z, "no full thrust 30 units above the 100-unit ceiling");
    }
    // Exit while standing drops the jetpack: a pickup, the weapon back, the sound off.
    {
        sa::JetPackTask t = sa::JetPackTask::Make();
        t.hasClump = true;
        t.switchedWeapons = true;
        sa::JetPackPed p;
        p.isStanding = true;
        p.matrix.position = {1.f, 2.f, 3.f};
        sa::JetPackFrame f;
        f.pad.exitVehicle = true;
        sa::JetPackRequests r;
        t.ProcessPed(p, f, true, r);
        Check(r.createPickup && r.pickupNear.x == 1.f && r.replaceWeapon && r.audioTurnOff && t.isFinished,
              "DropJetPack");
        Check(!r.audioTurnOn, "no sound after the drop");
        r = {};
        Check(t.ProcessPed(p, f, true, r), "a finished task ends");
        r = {};
        t.DropJetPack(p, r);
        Check(!r.createPickup, "a finished task drops no second pickup");
    }
    // Look behind brakes to a stop and the jetballs circle.
    {
        sa::JetPackTask t = sa::JetPackTask::Make();
        t.hasClump = true;
        t.switchedWeapons = true;
        sa::JetPackPed p;
        p.moveSpeed = {0.0001f, 0.f, 0.f};
        sa::JetPackFrame f;
        f.pad.lookBehind = true;
        sa::JetPackRequests r;
        t.ProcessPed(p, f, true, r);
        Check(t.thrustStop && t.thrustFwd == 0, "look behind stops");
        sa::JetBallRotation balls[2];
        Check(t.RenderJetBalls(p, 1000u, balls, r), "jetballs drawn");
        Check(balls[0].x == -balls[1].x && balls[0].y == balls[1].y, "the balls circle in mirror");
    }
    // The FX key time ramps by 0.1 towards the thrust state.
    {
        sa::JetPackTask t = sa::JetPackTask::Make();
        t.thrustFwd = 1;
        float k = t.UpdateFxKeyTime(true);
        for (int i = 0; i < 20; ++i) k = t.UpdateFxKeyTime(false);
        Check(k == 1.f, "FX key time saturates at 1");
        t.thrustFwd = 0;
        for (int i = 0; i < 20; ++i) k = t.UpdateFxKeyTime(false);
        Check(k == 0.f, "FX key time falls to 0");
    }
    // The audio: idle and thrust volumes stay within their ranges.
    {
        sa::JetPackAudio a;
        a.TurnOn(true);
        Check(a.playing && a.volume1 == -100.f && a.volume3 == 2.f, "TurnOnJetPack");
        for (int i = 0; i < 50; ++i) a.Update(1.f, 0.5f);
        Check(a.volume1 == -15.f && a.volume2 == -100.f && a.volume3 == 11.f && a.speedMult == 0.71f,
              "thrust volumes saturate");
        a.TurnOff();
        Check(!a.playing && !a.sounds[0], "TurnOffJetPack");
    }
    // The dying ped spins on the coin flips.
    {
        sa::JetPackTask t = sa::JetPackTask::Make();
        t.hasClump = true;
        t.switchedWeapons = true;
        sa::JetPackPed p;
        p.health = 0.f;
        sa::JetPackFrame f;
        f.timeInMilliseconds = 1000;
        int calls = 0;
        f.rand = [&calls] { return ++calls == 1 ? 1 : 32767; };
        sa::JetPackRequests r;
        t.ProcessPed(p, f, true, r);
        Check(t.thrustStrafe == 1.f && p.aimingRotation != 0.f && calls == 2, "dying spin");
    }
    std::cout << "jetpack behaviour: " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
} // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        return Fixture(argv[1]);
    }
    return Behaviour();
}
