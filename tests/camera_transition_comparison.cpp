#include "CameraTransition.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// The camera transition (CameraTransition.h). Without arguments: headless behaviour checks.
// With a fixture from tools/prepare_camera_transition_oracle.py: every line is one call of
// the executable's own code run in Unicorn (CCamera::StartTransition, the transition range
// of CCamera::Process, the end of CCam::Process, CCam::Init); the port runs from the same
// state and inputs and every field is compared bit for bit.
namespace {

using sa::Vector3;
using Fields = std::vector<std::pair<std::string, std::string>>;

int failures = 0;

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

std::string Hex(float value) {
    std::ostringstream text;
    text << std::hex;
    text.width(8);
    text.fill('0');
    text << std::bit_cast<std::uint32_t>(value);
    return text.str();
}

// Reads fixture tokens into fields.
struct Reader {
    std::istringstream& in;
    void operator()(const char*, bool& value) {
        int number = 0;
        in >> number;
        value = number != 0;
    }
    void operator()(const char*, std::uint32_t& value) { in >> value; }
    void operator()(const char*, std::int32_t& value) { in >> value; }
    void operator()(const char*, std::int16_t& value) {
        int number = 0;
        in >> number;
        value = static_cast<std::int16_t>(number);
    }
    void operator()(const char*, float& value) {
        std::string hex;
        in >> hex;
        value = std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
    }
    void operator()(const char* name, Vector3& value) {
        (*this)(name, value.x);
        (*this)(name, value.y);
        (*this)(name, value.z);
    }
};

// Writes fields as the fixture spells them.
struct Dumper {
    Fields& out;
    void operator()(const char* name, bool& value) { out.emplace_back(name, value ? "1" : "0"); }
    void operator()(const char* name, std::uint32_t& value) { out.emplace_back(name, std::to_string(value)); }
    void operator()(const char* name, std::int32_t& value) { out.emplace_back(name, std::to_string(value)); }
    void operator()(const char* name, std::int16_t& value) { out.emplace_back(name, std::to_string(value)); }
    void operator()(const char* name, float& value) { out.emplace_back(name, Hex(value)); }
    void operator()(const char* name, Vector3& value) {
        out.emplace_back(std::string(name) + ".x", Hex(value.x));
        out.emplace_back(std::string(name) + ".y", Hex(value.y));
        out.emplace_back(std::string(name) + ".z", Hex(value.z));
    }
};

// The order of STATE in the oracle script.
template <typename Visitor>
void VisitState(Visitor&& v, sa::CameraTransitionState& s) {
    v("transitionState", s.transitionState);
    v("transitionJustStarted", s.transitionJustStarted);
    v("doingSpecialInterPolation", s.doingSpecialInterPolation);
    v("waitForInterpolToFinish", s.waitForInterpolToFinish);
    v("itsOkToLookJustAtThePlayer", s.itsOkToLookJustAtThePlayer);
    v("useTransitionBeta", s.useTransitionBeta);
    v("timeTransitionStart", s.timeTransitionStart);
    v("transitionDuration", s.transitionDuration);
    v("transitionDurationTargetCoors", s.transitionDurationTargetCoors);
    v("fractionInterToStopMoving", s.fractionInterToStopMoving);
    v("fractionInterToStopCatchUp", s.fractionInterToStopCatchUp);
    v("fractionInterToStopMovingTarget", s.fractionInterToStopMovingTarget);
    v("fractionInterToStopCatchUpTarget", s.fractionInterToStopCatchUpTarget);
    v("startingSourceForInterPol", s.startingSourceForInterPol);
    v("startingTargetForInterPol", s.startingTargetForInterPol);
    v("startingUpForInterPol", s.startingUpForInterPol);
    v("startingAlphaForInterPol", s.startingAlphaForInterPol);
    v("startingBetaForInterPol", s.startingBetaForInterPol);
    v("startingFovForInterPol", s.startingFovForInterPol);
    v("sourceSpeedAtStartInter", s.sourceSpeedAtStartInter);
    v("targetSpeedAtStartInter", s.targetSpeedAtStartInter);
    v("upSpeedAtStartInter", s.upSpeedAtStartInter);
    v("alphaSpeedAtStartInter", s.alphaSpeedAtStartInter);
    v("betaSpeedAtStartInter", s.betaSpeedAtStartInter);
    v("fovSpeedAtStartInter", s.fovSpeedAtStartInter);
    v("sourceWhenInterPol", s.sourceWhenInterPol);
    v("targetWhenInterPol", s.targetWhenInterPol);
    v("upWhenInterPol", s.upWhenInterPol);
    v("fovWhenInterPol", s.fovWhenInterPol);
    v("sourceDuringInter", s.sourceDuringInter);
    v("targetDuringInter", s.targetDuringInter);
    v("upDuringInter", s.upDuringInter);
    v("alphaDuringInterPol", s.alphaDuringInterPol);
    v("betaDuringInterPol", s.betaDuringInterPol);
    v("fovDuringInter", s.fovDuringInter);
    v("trueBeta", s.trueBeta);
    v("trueAlpha", s.trueAlpha);
    v("sourceSpeedOverOneFrame", s.sourceSpeedOverOneFrame);
    v("targetSpeedOverOneFrame", s.targetSpeedOverOneFrame);
    v("upOverOneFrame", s.upOverOneFrame);
    v("alphaSpeedOverOneFrame", s.alphaSpeedOverOneFrame);
    v("betaSpeedOverOneFrame", s.betaSpeedOverOneFrame);
    v("fovSpeedOverOneFrame", s.fovSpeedOverOneFrame);
    v("speedGuard", s.speedGuard);
    v("previousSource", s.previousSource);
    v("previousTarget", s.previousTarget);
    v("previousUp", s.previousUp);
    v("previousBeta", s.previousBeta);
    v("previousAlpha", s.previousAlpha);
    v("previousFov", s.previousFov);
}

template <typename Visitor>
void VisitCam(Visitor&& v, sa::CameraTransitionCam& cam) {
    v("cam.source", cam.source);
    v("cam.fudge", cam.targetCoorsForFudgeInter);
    v("cam.up", cam.up);
    v("cam.front", cam.front);
    v("cam.fov", cam.fov);
}

template <typename Visitor>
void VisitStartResult(Visitor&& v, sa::CameraTransitionStartResult& r) {
    v("camInit", r.camInit);
    v("horizontalAngle", r.horizontalAngle);
    v("verticalAngleSet", r.verticalAngleSet);
    v("verticalAngle", r.verticalAngle);
    v("betaSpeedCleared", r.betaSpeedCleared);
    v("transitionBetaSet", r.transitionBetaSet);
    v("transitionBeta", r.transitionBeta);
    v("camDirectlyInFront", r.camDirectlyInFront);
    v("pedRotationSet", r.pedRotationSet);
    v("pedRotation", r.pedRotation);
}

// The CCam fields of INIT in the oracle script.
template <typename Visitor>
void VisitInit(Visitor&& v, sa::FollowCameraState& s) {
    v("resetStatics", s.resetStatics);
    v("rotating", s.rotating);
    v("collisionChecksOn", s.collisionChecksOn);
    v("doCollisionChecksOnFrameNum", s.doCollisionChecksOnFrameNum);
    v("doCollisionCheckEveryNumOfFrames", s.doCollisionCheckEveryNumOfFrames);
    v("frameNumWereAt", s.frameNumWereAt);
    v("directionWasLooking", s.directionWasLooking);
    v("alpha", s.alpha);
    v("alphaSpeed", s.alphaSpeed);
    v("fov", s.fov);
    v("beta", s.beta);
    v("betaSpeed", s.betaSpeed);
    v("distance", s.distance);
    v("targetCoorsForFudgeInter", s.targetCoorsForFudgeInter);
    v("front", s.front);
    v("source", s.source);
    v("up", s.up);
    v("targetHistory0", s.targetHistory[0]);
    v("targetHistory1", s.targetHistory[1]);
    v("targetHistory2", s.targetHistory2);
    v("targetHistoryTime0", s.targetHistoryTime0);
    v("historyPoints", s.historyPoints);
    v("cameraDirection", s.cameraDirection);
}

// The world of one fixture line: answers the line of sight as the oracle's stub did.
struct FixtureWorld : sa::CameraTransitionWorld {
    bool hit{};
    Vector3 point{};
    bool called{};
    Vector3 origin{}, target{};
    bool ProcessLineOfSight(const Vector3& from, const Vector3& to, Vector3& out) override {
        called = true;
        origin = from;
        target = to;
        if (hit) {
            out = point;
        }
        return hit;
    }
};

class Comparison {
public:
    int Run(const std::string& path) {
        std::ifstream fixture(path);
        if (!fixture) {
            std::cerr << "cannot open " << path << '\n';
            return 1;
        }
        std::string line;
        while (std::getline(fixture, line)) {
            if (line.empty() || line[0] == '#') {
                continue;
            }
            std::istringstream in(line);
            std::string kind;
            in >> kind;
            ++lines_;
            if (kind == "start") Start(in);
            else if (kind == "process") Process(in);
            else if (kind == "track") Track(in);
            else if (kind == "init") Init(in);
            else Fail(kind, "unknown line", "", "");
            if (!in) {
                Fail(kind, "short line", "", "");
            }
        }
        std::cout << "camera transition comparison: " << lines_ << " lines (" << starts_ << " starts, " << frames_
                  << " blend frames, " << tracks_ << " speed frames, " << inits_ << " inits), " << mismatches_
                  << " mismatches\n";
        return mismatches_ == 0 && lines_ > 0 ? 0 : 1;
    }

private:
    void Fail(const std::string& kind, const std::string& field, const std::string& expected,
              const std::string& actual) {
        ++mismatches_;
        if (reported_ < 40) {
            ++reported_;
            std::cerr << "line " << lines_ << " (" << kind << "): " << field << " expected " << expected << " got "
                      << actual << '\n';
        }
    }

    void Compare(const std::string& kind, Fields& expected, Fields& actual) {
        for (std::size_t i = 0; i < expected.size(); ++i) {
            if (expected[i].second != actual[i].second) {
                Fail(kind, expected[i].first, expected[i].second, actual[i].second);
            }
        }
    }

    static void Separator(std::istringstream& in) {
        std::string token;
        in >> token;
        if (token != "=") {
            in.setstate(std::ios::failbit);
        }
    }

    void Start(std::istringstream& in) {
        ++starts_;
        Reader read{in};
        sa::CameraTransitionStart start;
        read("newMode", start.newMode);
        read("oldMode", start.oldMode);
        read("time", start.timeInMilliseconds);
        read("horizontalAngle", start.horizontalAngle);
        read("targetIsPed", start.targetIsPed);
        read("lookingAtPlayer", start.lookingAtPlayer);
        read("garage", start.justCameOutOfGarage);
        read("offTrain", start.targetJustCameOffTrain);
        read("onBike", start.playerWasOnBike);
        read("playerForward", start.playerForward);
        read("scriptSet", start.scriptParametersSet);
        read("scriptStop", start.scriptStopMoving);
        read("scriptCatch", start.scriptCatchUp);
        read("scriptTime", start.scriptTime);
        VisitCam(read, start.cam);
        sa::CameraTransition transition;
        VisitState(read, transition.State());
        Separator(in);
        sa::CameraTransitionState expectedState;
        VisitState(read, expectedState);
        sa::CameraTransitionStartResult expectedResult;
        VisitStartResult(read, expectedResult);
        sa::CameraTransitionStartResult result = transition.StartTransition(start);
        Fields expected, actual;
        VisitState(Dumper{expected}, expectedState);
        VisitStartResult(Dumper{expected}, expectedResult);
        VisitState(Dumper{actual}, transition.State());
        VisitStartResult(Dumper{actual}, result);
        Compare("start " + std::to_string(start.oldMode) + "->" + std::to_string(start.newMode), expected, actual);
    }

    void Process(std::istringstream& in) {
        ++frames_;
        Reader read{in};
        sa::CameraTransitionFrame frame;
        FixtureWorld world;
        read("time", frame.timeInMilliseconds);
        read("mode", frame.mode);
        read("frontBefore", frame.frontBefore);
        read("justSwitched", frame.justSwitched);
        read("direction", frame.directionWasLooking);
        read("targetIsVehicle", frame.targetIsVehicle);
        read("targetPosition", frame.targetPosition);
        read("lookingAtPlayer", frame.lookingAtPlayer);
        read("lookingAtVector", frame.lookingAtVector);
        read("camStairs", frame.camStairsForPlayer);
        read("garage", frame.playerIsInGarage);
        read("losHit", world.hit);
        read("losPoint", world.point);
        VisitCam(read, frame.cam);
        sa::CameraTransition transition;
        VisitState(read, transition.State());
        Separator(in);
        sa::CameraTransitionState expectedState;
        VisitState(read, expectedState);
        Vector3 source, front, up, losOrigin, losTarget;
        float fov = 0.f, nearClip = 0.f;
        bool justSwitched = false, losCalled = false, nearClipSet = false;
        read("source", source);
        read("front", front);
        read("up", up);
        read("fov", fov);
        read("justSwitched", justSwitched);
        read("losCalled", losCalled);
        read("losOrigin", losOrigin);
        read("losTarget", losTarget);
        read("nearClipSet", nearClipSet);
        read("nearClip", nearClip);
        sa::CameraTransitionOutputs out = transition.Process(frame, &world);
        Fields expected, actual;
        VisitState(Dumper{expected}, expectedState);
        Dumper e{expected};
        e("source", source);
        e("front", front);
        e("up", up);
        e("fov", fov);
        e("justSwitched", justSwitched);
        e("losCalled", losCalled);
        e("losOrigin", losOrigin);
        e("losTarget", losTarget);
        e("nearClipSet", nearClipSet);
        e("nearClip", nearClip);
        VisitState(Dumper{actual}, transition.State());
        Dumper a{actual};
        a("source", out.source);
        a("front", out.front);
        a("up", out.up);
        a("fov", out.fov);
        a("justSwitched", out.justSwitched);
        a("losCalled", world.called);
        a("losOrigin", world.origin);
        a("losTarget", world.target);
        a("nearClipSet", out.nearClipSet);
        a("nearClip", out.nearClip);
        Compare("process", expected, actual);
    }

    void Track(std::istringstream& in) {
        ++tracks_;
        Reader read{in};
        bool justSwitched = false;
        read("justSwitched", justSwitched);
        sa::CameraTransitionCam cam;
        VisitCam(read, cam);
        sa::CameraTransition transition;
        VisitState(read, transition.State());
        Separator(in);
        sa::CameraTransitionState expectedState;
        VisitState(read, expectedState);
        transition.TrackCamera(cam, justSwitched);
        Fields expected, actual;
        VisitState(Dumper{expected}, expectedState);
        VisitState(Dumper{actual}, transition.State());
        Compare("track", expected, actual);
    }

    void Init(std::istringstream& in) {
        ++inits_;
        Reader read{in};
        sa::FollowCameraState state, expectedState;
        VisitInit(read, state);
        Separator(in);
        VisitInit(read, expectedState);
        sa::InitFollowCameraCam(state);
        Fields expected, actual;
        VisitInit(Dumper{expected}, expectedState);
        VisitInit(Dumper{actual}, state);
        Compare("init", expected, actual);
    }

    int lines_{}, starts_{}, frames_{}, tracks_{}, inits_{}, mismatches_{}, reported_{};
};

float Distance(const Vector3& a, const Vector3& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

sa::CameraTransitionCam View(const Vector3& source, const Vector3& target) {
    sa::CameraTransitionCam cam;
    cam.source = source;
    cam.targetCoorsForFudgeInter = target;
    cam.front = {target.x - source.x, target.y - source.y, target.z - source.z};
    return cam;
}

void Behaviour() {
    using namespace sa::cam_mode;
    const Vector3 target{10.f, 20.f, 5.f};
    const sa::CameraTransitionCam follow = View({10.f, 16.5f, 5.6f}, target);
    const sa::CameraTransitionCam aim = View({10.8f, 18.4f, 5.5f}, {10.5f, 20.f, 5.4f});

    // The shape of the flight by the pair of modes.
    {
        sa::CameraTransition transition;
        sa::CameraTransitionStart start;
        start.oldMode = FollowPed;
        start.newMode = AimWeapon;
        start.timeInMilliseconds = 1000;
        start.cam = follow;
        const sa::CameraTransitionStartResult result = transition.StartTransition(start);
        const sa::CameraTransitionState& s = transition.State();
        Check(s.transitionState && s.transitionDuration == 400 && s.transitionDurationTargetCoors == 350,
              "to the aim view: 400 ms, the look-at point in 350 ms");
        Check(s.fractionInterToStopMoving == 0.f && s.fractionInterToStopCatchUp == 1.f, "to the aim view: 0 and 1");
        Check(result.camInit, "the camera restarts on the way to the aim view");
        start.oldMode = AimWeapon;
        start.newMode = FollowPed;
        transition.StartTransition(start);
        Check(s.transitionDuration == 350 && s.fractionInterToStopMoving == 0.1f &&
                  s.fractionInterToStopCatchUp == 0.9f,
              "back to the follow view: 350 ms, 0.1 and 0.9");
        start.oldMode = FollowPed;
        start.newMode = CamOnAString;
        const sa::CameraTransitionStartResult car = transition.StartTransition(start);
        Check(s.transitionDuration == 750 && !car.camInit && s.useTransitionBeta && car.transitionBetaSet,
              "into the car: 750 ms, no restart, the transition beta");
        start.oldMode = CamOnAString;
        start.newMode = FollowPed;
        transition.StartTransition(start);
        Check(s.transitionDuration == 1350 && s.fractionInterToStopMoving == 0.25f &&
                  s.fractionInterToStopCatchUp == 0.75f,
              "out of the car: the default 1350 ms");
        start.lookingAtPlayer = false;
        transition.StartTransition(start);
        Check(s.transitionDurationTargetCoors == 1350 && s.fractionInterToStopMovingTarget == 0.25f,
              "not looking at the player: the look-at point follows the source's shape");
    }

    // The flight from the follow view to the aim view: starts at the old view, never jumps,
    // arrives at the new one and ends after its time.
    {
        sa::CameraTransition transition;
        transition.TrackCamera(follow, false);
        transition.TrackCamera(follow, false);
        sa::CameraTransitionStart start;
        start.oldMode = FollowPed;
        start.newMode = AimWeapon;
        start.timeInMilliseconds = 5000;
        start.cam = follow;
        transition.StartTransition(start);
        sa::CameraTransitionFrame frame;
        frame.mode = AimWeapon;
        frame.cam = aim;
        frame.frontBefore = aim.front;
        frame.targetPosition = target;
        frame.timeInMilliseconds = 5000;
        sa::CameraTransitionOutputs out = transition.Process(frame, nullptr);
        Check(out.blended && Distance(out.source, follow.source) < 1e-5f, "the flight starts at the old source");
        Check(out.cameraWeight == 0.f, "the new view has no weight on the first frame");
        Vector3 previous = out.source;
        float largest = 0.f;
        for (std::uint32_t time = 5033; time <= 5400; time += 33) {
            frame.timeInMilliseconds = time;
            out = transition.Process(frame, nullptr);
            largest = std::fmax(largest, Distance(out.source, previous));
            previous = out.source;
            Check(out.blended && out.up.z > 0.9f, "the flight keeps the camera upright");
        }
        Check(largest < 0.5f, "no step of the flight jumps");
        frame.timeInMilliseconds = 5400;
        out = transition.Process(frame, nullptr);
        Check(Distance(out.source, aim.source) < 1e-4f && out.cameraWeight == 1.f, "the flight arrives at the new view");
        Check(transition.State().transitionState, "the transition still runs at its last millisecond");
        frame.timeInMilliseconds = 5401;
        out = transition.Process(frame, nullptr);
        Check(!transition.State().transitionState && !out.blended, "the transition ends after its time");
        Check(out.source.x == aim.source.x && out.front.x == aim.front.x, "then the camera's own view is shown");
    }

    // The source keeps 1.3 m from the look-at point and the line of sight pulls it in.
    {
        sa::CameraTransition transition;
        sa::CameraTransitionStart start;
        start.oldMode = AimWeapon;
        start.newMode = FollowPed;
        start.cam = View({10.2f, 19.9f, 5.5f}, target);
        transition.StartTransition(start);
        sa::CameraTransitionFrame frame;
        frame.cam = follow;
        frame.frontBefore = follow.front;
        frame.targetPosition = target;
        FixtureWorld world;
        world.hit = true;
        world.point = {10.f, 19.f, 5.f};
        const sa::CameraTransitionOutputs out = transition.Process(frame, &world);
        const float flat = std::hypot(world.target.x - target.x, world.target.y - target.y);
        Check(std::fabs(flat - 1.3f) < 1e-4f, "the source is pushed out to 1.3 m from the look-at point");
        Check(out.lineOfSightHit && out.source.y == 19.f && out.nearClipSet && out.nearClip == 0.05f,
              "an obstacle pulls the source in and sets the near clip");
        Check(world.origin.x == target.x && world.origin.z == target.z, "the line starts at the target entity");
    }

    // A vehicle's side view is not blended; CCam::Init keeps the pitch.
    {
        sa::CameraTransition transition;
        sa::CameraTransitionStart start;
        start.cam = follow;
        transition.StartTransition(start);
        sa::CameraTransitionFrame frame;
        frame.cam = aim;
        frame.frontBefore = aim.front;
        frame.targetIsVehicle = true;
        frame.directionWasLooking = 1;
        const sa::CameraTransitionOutputs out = transition.Process(frame, nullptr);
        Check(!out.blended && out.source.x == aim.source.x, "a vehicle's side view is shown as it is");
        sa::FollowCameraState state;
        state.alpha = 0.3f;
        state.beta = 1.f;
        state.resetStatics = false;
        state.historyPoints = 2;
        sa::InitFollowCameraCam(state);
        Check(state.alpha == 0.3f && state.beta == 0.f && state.resetStatics && state.historyPoints == 0,
              "CCam::Init restarts the camera and keeps its pitch");
    }
}

}

int main(int argc, char** argv) {
    if (argc > 1) {
        return Comparison().Run(argv[1]);
    }
    Behaviour();
    if (failures == 0) {
        std::cout << "camera transition behaviour: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
