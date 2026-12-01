// Shared tail of CVehicle::FlyingControl (0x6DA900), transcribed from the reviewed exe.
#include "VehiclePhysicsInternal.h"
namespace sa::vehphys {
void FlyingResistance(VehiclePhysicsState& v, const FlyingHandling& h, float ts, float exponent) {
    const Matrix& m = v.matrix;
    const Vector3 com = Multiply3x3(m, v.centreOfMass);
    const Vector3 resistance{float(PowDouble(h.turnResistance.x, ts)), float(PowDouble(h.turnResistance.y, ts)),
                             float(PowDouble(h.turnResistance.z, ts))};
    const auto inverseComponent = [&](const Vector3& axis) {
        return (axis.y*v.turnSpeed.y + axis.x*v.turnSpeed.x) + axis.z*v.turnSpeed.z;
    };
    Vector3 local{DotYZX(v.turnSpeed, m.right), inverseComponent(m.forward), inverseComponent(m.up)};
    Vector3 delta{};
    const auto damp = [&](float& speed, float resist, float limit, float& change) {
        if (limit <= 0.f) speed = static_cast<float>(Mul24(speed, PowDouble(resist, exponent)));
        else change = static_cast<float>(Mul24(PowDouble(resist / (speed * speed * limit + 1.f), ts), speed)) - speed;
    };
    damp(local.x, resistance.x, h.speedResistance.x, delta.x);
    damp(local.y, resistance.y, h.speedResistance.y, delta.y);
    damp(local.z, resistance.z, h.speedResistance.z, delta.z);
    v.turnSpeed = Multiply3x3(m, local);
    delta = Scale(delta, exponent);
    const auto torque = [&](float amount, Vector3 axis, Vector3 point) {
        if (amount != 0.f) ApplyTurnForce(v, Scale(Scale(Neg(axis), amount), v.turnMass), Add(point, com));
    };
    torque(delta.x, m.forward, m.up);
    torque(delta.y, m.up, m.right);
    torque(delta.z, m.right, m.forward);
    const auto cap = [](Vector3& speed, float maximum) {
        const float sq = SquaredXYZ(speed);
        if (sq > maximum * maximum) speed = Scale(speed, maximum / std::sqrt(sq));
    };
    cap(v.moveSpeed, 1.5f);
    cap(v.turnSpeed, .2f);
}
}
