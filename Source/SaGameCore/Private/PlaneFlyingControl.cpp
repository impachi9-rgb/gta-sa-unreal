// Transcribed from gta_sa.exe 1.0 US; see docs/notes/planes.ru.md for identity and scope.
#include "PlanePhysics.h"
#include "VehiclePhysicsInternal.h"

namespace sa {
using namespace vehphys;
void PlaneFlyingControl(VehiclePhysicsState& v, const FlyingHandling& h, const PlaneFlyingInputs& in) {
    const float ts = in.timeStep;
    if (!(ts > 0.f)) return;
    const Matrix& m = v.matrix;
    const Vector3 air = Add(v.moveSpeed, in.missionVehicle ? Vector3{} : Scale(in.windDirection, -h.windMultiplier));
    const Vector3 com = Multiply3x3(m, v.centreOfMass);
    float lateral = in.lateral, pitch = in.pitch;
    const float angle = float(std::atan2(double(pitch), double(lateral)));
    constexpr float pi = 3.1415927410125732f, halfPi = 1.5707963705062866f, quarterPi = .7853981852531433f;
    // The native fcos result is divided before it is stored to float.
    float scale = 1.f;
    if (angle > -quarterPi && angle <= quarterPi) scale = float(1. / std::cos(double(angle)));
    else if (angle > quarterPi && angle <= 2.356194496154785f) scale = float(1. / std::cos(double(angle-halfPi)));
    else if (angle > 2.356194496154785f) scale = float(1. / std::cos(double(angle-pi)));
    else if (angle <= -2.356194496154785f) scale = float(1. / std::cos(double(angle+pi)));
    else if (angle < -quarterPi) scale = float(1. / std::cos(double(angle+halfPi)));
    lateral *= scale;
    pitch = -(pitch * scale);
    const Vector3 tail = Scale(m.forward, v.collision.boxMin.y);
    const float forward = (m.forward.y*air.y + m.forward.x*air.x) + m.forward.z*air.z;
    float thrust{};
    const bool contact = in.automobile && std::any_of(v.wheelsSuspensionCompression.begin(), v.wheelsSuspensionCompression.end(),
        [](float x) { return x != 1.f; });
    if (contact && in.throttle <= 0.f) {
        if (in.throttle != 0.f && DotZYX(m.forward, v.moveSpeed) < .02f)
            thrust = std::min(in.throttle - forward*7.76f, 0.f)*h.thrust;
    } else {
        thrust = (in.throttle + 1.f)*h.thrust*.5f;
        if (forward > 0.f && h.thrustFallOff < 1.f) {
            const float x = h.thrustFallOff < 0.f ? forward+h.thrustFallOff : forward-h.thrustFallOff;
            thrust *= std::max(1.f-x*x*(h.thrustFallOff<0.f ? 3.f : .65f),0.f);
        }
    }
    if (in.glider) thrust *= .1f;
    ApplyMoveForce(v, Scale(Scale(Scale(Scale(m.forward,.008f),thrust),v.mass),ts));
    const float side = -DotZYX(air,m.right);
    const float slip = std::fabs(side)*h.sideSlip*side;
    ApplyMoveForce(v, Scale(Scale(Scale(m.right,slip),v.mass),ts));
    const float tailSide = -DotZYX(GetSpeed(v,tail),m.right);
    const float yaw = (std::fabs(tailSide)*h.yawStability*tailSide + forward*h.yaw*lateral)*ts*v.turnMass;
    ApplyTurnForce(v,Scale(m.right,yaw),Add(tail,com));
    const float roll = ts*h.roll*forward*(in.rollFromLateral ? lateral : in.roll)*v.turnMass;
    ApplyTurnForce(v,Scale(m.right,roll),Add(m.up,com));
    Vector3 horizontal = CrossProduct(m.forward,{0.f,0.f,1.f});
    if (m.up.z <= 0.f) horizontal=Neg(horizontal);
    const float level = (1.f-DotZYX(horizontal,m.right))*(m.right.z>0.f ? -1.f : 1.f)*(1.f-std::fabs(m.forward.z));
    ApplyTurnForce(v,Scale(m.right,level*h.rollStability*ts*v.turnMass*.5f),Add(m.up,com));
    const float tailUp = -DotZYX(GetSpeed(v,tail),m.up);
    const float pitchTorque = (std::fabs(tailUp)*h.pitchStability*tailUp + forward*h.pitch*pitch)*ts*v.turnMass;
    ApplyTurnForce(v,Scale(m.up,pitchTorque),Add(tail,com));
    const float ratio = std::clamp(DotZYX(air,m.up)/std::max(.01f,std::sqrt(SquaredXYZ(air))),-1.f,1.f);
    // 0x6D96DB multiplies the CRT result by -1 at PC=24, rounding it before lift.
    const float attack = float(-std::atan2(double(ratio),double(std::sqrt((1.f+ratio)*(1.f-ratio)))));
    if (in.plane && attack > .3490658402442932f)
        v.plane.stallCounter += static_cast<std::uint32_t>(ts*.02f*1000.f);
    float form = h.formLift;
    if (in.plane && v.plane.landingGear < 1.f) form *= h.gearDownLift;
    float lift = float(Mul24(Mul24(Mul24(Add24(Mul24(attack,h.attackLift),form),v.mass),ts),forward*forward));
    if (lift > ts*v.mass*.008f && m.position.z > 800.f)
        lift = std::max(0.f,1.f-(m.position.z-800.f)*.02f)*v.mass*ts*.008f;
    ApplyMoveForce(v,Scale(m.up,lift));
    FlyingResistance(v,h,ts,std::sqrt(SquaredXYZ(v.moveSpeed))*2.f);
}
void PlaneFlyingControlsFromPad(PlaneFlyingInputs& in, const VehiclePadInput* pad) {
    // 0x6D8B42: int16 * 1/128 (0x858B88); 0x6D8DDC: (accelerate - brake) * 1/255 (0x859A3C).
    in.lateral = pad ? float(std::int32_t(pad->steerLeftRight))*.0078125f : 0.f;
    in.pitch = 0.f;
    if (pad) {
        in.pitch = float(std::int32_t(pad->steerUpDown))*.0078125f;
        if (std::fabs(float(std::int32_t(pad->carGunUpDown))) > 1.f)
            in.pitch = float(-std::int32_t(pad->carGunUpDown))*.0078125f;
    }
    in.throttle = pad ? float(std::int32_t(pad->accelerate)-std::int32_t(pad->brake))*.003921568859368563f : 0.f;
    in.rollFromLateral = true;
}
void AutomobileFlyingCarStuff(VehiclePhysicsState& v, const VehicleFrameInput& input) {
    // m_nStatus 0 (player), 3 (physics) or 8 (remote controlled).
    if (v.status != kStatusPlayer && v.status != kStatusPhysics && v.status != 8) return;
    if (!input.carsFly) return;
    // 0x6A851B: the magnitude stays on the x87 stack (extended) and is compared with 0.
    const double sx = v.moveSpeed.x, sy = v.moveSpeed.y, sz = v.moveSpeed.z;
    if (!(std::sqrt(sx*sx + sy*sy + sz*sz) > 0.)) return;
    if (!(input.timeStep > 0.f)) return;
    PlaneFlyingInputs in;
    in.timeStep = input.timeStep;
    in.windDirection = input.windDirection;
    in.missionVehicle = input.missionVehicle;
    in.plane = false;
    PlaneFlyingControlsFromPad(in, v.status == kStatusPlayer ? &input.pad : nullptr);
    // m_pFlyingHandlingData of CAutomobile's constructor: GetFlyingPointer(handling id), the
    // first flying line for an ordinary car (0x6F52EC); the host fills plane.handling with it.
    PlaneFlyingControl(v, v.plane.handling, in);
}
void BoatFlyingControl(VehiclePhysicsState& v, const VehicleFrameInput& input) {
    if (v.modelId == 460 || !input.boatsFly || !(input.timeStep > 0.f)) return;
    PlaneFlyingInputs in;
    in.timeStep = input.timeStep;
    in.windDirection = input.windDirection;
    in.missionVehicle = input.missionVehicle;
    in.plane = false;
    in.automobile = false;
    in.glider = true;
    PlaneFlyingControlsFromPad(in, v.status == kStatusPlayer ? &input.pad : nullptr);
    // CBoat's constructor: GetFlyingPointer(handling id) (0x6F2940); the host fills plane.handling.
    PlaneFlyingControl(v, v.plane.handling, in);
}
}
