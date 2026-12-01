#include "HeliPhysics.h"
#include "VehiclePhysicsInternal.h"

namespace sa {
using namespace vehphys;
namespace {
double Asin24(float x) { return std::atan2(double(x), double(std::sqrt((1.f+x)*(1.f-x)))); }
double Acos24(float x) { return std::atan2(double(std::sqrt((1.f+x)*(1.f-x))), double(x)); }
float Sin24(double x) { return float(std::sin(x)); }
float Cos24(double x) { return float(std::cos(x)); }
}

void HeliFlyingControl(VehiclePhysicsState& v, const FlyingHandling& h, const HeliFlyingInputs& in) {
    const float ts = in.timeStep;
    if (!(ts > 0.f)) return;
    const Matrix& m = v.matrix;
    const Vector3 wind = in.missionVehicle ? Vector3{} : Scale(in.windDirection, -h.windMultiplier);
    const Vector3 air = Add(v.moveSpeed, wind);
    const Vector3 com = Multiply3x3(m, v.centreOfMass);
    const double decay = PowDouble(h.moveResistance, ts);
    v.moveSpeed = {pedphys::MulPow(decay,v.moveSpeed.x),pedphys::MulPow(decay,v.moveSpeed.y),pedphys::MulPow(decay,v.moveSpeed.z)};
    Vector3 thrust = m.up;
    if (in.minimumTilt) {
        thrust.x = Sin24(Mul24(Asin24(thrust.x),4.f));
        thrust.y = Sin24(Mul24(Asin24(thrust.y),4.f));
        thrust.z = Cos24(Mul24(Acos24(thrust.z),4.f));
    }
    float axial = DotZYX(air, thrust);
    if (axial > 0.f) axial += axial;
    float accel = in.throttle * h.thrust + .45f;
    Vector3 hover = Scale({0.f, 0.f, 1.f}, .5f - v.moveSpeed.z);
    hover = Scale(Scale(Scale(hover, .008f), v.mass), ts);
    ApplyMoveForce(v, hover);
    accel -= axial * h.thrustFallOff;
    if (m.position.z > 800.f) accel = accel / (m.position.z - 800.f + 10.f) * 10.f;
    thrust = Scale(Scale(Scale(Scale(thrust, .008f), accel), v.mass), ts);
    ApplyMoveForce(v, thrust);
    float pitchLevel{};
    if (m.up.z <= 0.f) {
        const float roll = m.right.z < 0.f ? h.formLift : -h.formLift;
        ApplyTurnForce(v, Scale(m.up, roll*h.attackLift*ts*v.turnMass), Add(m.right, com));
        pitchLevel = (m.forward.z < 0.f ? h.formLift : -h.formLift) * h.attackLift;
    } else {
        Vector3 tilted = Add({0.f, 0.f, 1.f}, Scale(in.windDirection, h.windMultiplier));
        Normalise(tilted);
        const float roll = std::clamp(DotZYX(tilted, m.right), -h.formLift, h.formLift);
        ApplyTurnForce(v, Scale(m.up, -roll*h.attackLift*ts*v.turnMass), Add(m.right, com));
        const float pitch = std::clamp(DotZYX(tilted, m.forward), -h.formLift, h.formLift);
        pitchLevel = -pitch * h.attackLift;
    }
    ApplyTurnForce(v, Scale(m.up, pitchLevel*ts*v.turnMass), Add(m.forward, com));
    float pitch = in.pitch, roll = in.roll;
    if (in.minimumTilt) {
        const float tilt = Sin24(Mul24(.25f, Asin24(h.pitch / h.attackLift))) / h.pitch * h.attackLift;
        pitch *= tilt;
        roll *= tilt;
    }
    ApplyTurnForce(v, Scale(Scale(Scale(Scale(m.up, pitch), h.pitch), v.turnMass), ts), Add(m.forward, com));
    ApplyTurnForce(v, Scale(Scale(Scale(Scale(m.up, roll), h.roll), v.turnMass), ts), Add(m.right, com));
    const float side = -1.f * DotZYX(air, m.right);
    const float slip = std::fabs(side) * h.sideSlip * side;
    ApplyMoveForce(v, Scale(Scale(Scale(m.right, slip), v.mass), ts));
    const float yaw = (std::fabs(side) * h.yawStability * side + in.lateral * h.yaw) * ts * v.turnMass;
    ApplyTurnForce(v, Scale(m.right, yaw), Add(Neg(m.forward), com));
    ApplyTurnForce(v, Scale(Scale(Scale(Scale(m.forward, in.lateral), h.yaw), v.turnMass), ts), Add(m.right, com));

    FlyingResistance(v, h, ts, std::sqrt(SquaredXYZ(v.moveSpeed)) + 1.f);
}
}
