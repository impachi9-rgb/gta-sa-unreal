// Original executable transcription, not the gta-reversed CPlane native-call stubs.
#include "PlanePhysics.h"
#include "VehiclePhysicsInternal.h"
#include "PedPhysicsInternal.h"
namespace sa {
using namespace vehphys;
namespace {
float Smooth(float current, float target, float ts) {
    return std::clamp((target-current)*ts*.2f+current,-1.f,1.f);
}
}
void SetPlaneGearDown(VehiclePhysicsState& v) { // 0x6CAC70
    v.plane.landingGear=0.f;
    v.wheelStatus.fill(0);
    using pedphys::Round24;
    v.airResistance=static_cast<float>(Round24(Round24(static_cast<double>(v.handling.dragMultiplier)/1000.0)*0.5));
}
void SetPlaneGearUp(VehiclePhysicsState& v) { // 0x6CAC20
    v.plane.landingGear=1.f;
    v.wheelStatus.fill(2);
    using pedphys::Round24;
    const double base=Round24(Round24(static_cast<double>(v.handling.dragMultiplier)/1000.0)*0.5);
    v.airResistance=static_cast<float>(Round24(base*v.plane.handling.gearUpResistance));
}
void StepPlaneGear(VehiclePhysicsState& v, bool toggle, float ts) {
    auto& angle=v.plane.landingGear;
    const bool airborne=std::all_of(v.wheelsSuspensionCompression.begin(),v.wheelsSuspensionCompression.end(),
        [](float x) { return x==1.f; });
    if (toggle && airborne && v.plane.handling.gearUpResistance<1.f && v.modelId!=464) {
        if (angle==0.f) { v.wheelStatus.fill(2); angle+=ts*.02f; }
        else if (angle==1.f) angle=ts*.02f-1.f;
        else angle=-angle;
        return;
    }
    if (angle<0.f) {
        angle+=ts*.02f;
        if (angle>=0.f) SetPlaneGearDown(v);
    } else if (angle>0.f && angle<1.f) {
        angle+=ts*.02f;
        if (angle>=1.f) SetPlaneGearUp(v);
    }
}
void PlaneKeyboardControls(VehiclePhysicsState& v, const VehiclePadInput& pad, float ts) {
    auto& p=v.plane;
    p.roll=Smooth(p.roll,float(pad.steerLeftRight)*.0078125f,ts);
    p.pitch=Smooth(p.pitch,float(pad.steerUpDown)*.0078125f,ts);
    p.lateral=Smooth(p.lateral,pad.lookLeft ? -1.f : float(pad.lookRight),ts);
    const float forward=DotZYX(v.moveSpeed,v.matrix.forward);
    v.steerAngle=-(v.handling.steeringLock*.01745329238474369f*p.lateral*std::max(.1f,1.f-forward));
    p.throttle=float(int(pad.accelerate)-int(pad.brake))*(1.f/255.f);
    StepPlaneGear(v,pad.landingGearJustDown,ts);
    v.vehicleFlags &= ~VehicleFlag::kIsHandbrakeOn;
    v.gasPedal=0.f;
    if (forward>0.f && pad.brake!=0)
        v.brakePedal=float(pad.brake)*(forward>.35f ? .0019607844296842813f : 1.f/255.f);
    else v.brakePedal=std::sqrt(SquaredXYZ(v.moveSpeed))<.1f && pad.brake<10 && pad.accelerate<10 ? .5f : 0.f;
}
bool StepPlanePropeller(VehiclePhysicsState& v, float ts) {
    auto& p=v.plane;
    if (!(ts>0.f)) return false;
    if (v.status!=0 && v.status!=8 && v.status!=3) {
        const float decay=ts*.001f;
        if (p.propSpeed>decay) { p.propSpeed-=p.propSpeed>.18f ? ts*.003f : decay; v.numEntitiesCollided=0; }
        else { p.propSpeed=0.f; v.vehicleFlags &= ~VehicleFlag::kEngineOn; }
        return false;
    }
    float target=.18f;
    if (p.throttle>0.f) target=(.34f-.18f)*p.throttle+.18f;
    else if (p.throttle<0.f) target=(.18f-.05f)*p.throttle+.18f;
    if ((v.status==0 || v.status==8) && v.matrix.position.z>800.f) {
        const float above=v.matrix.position.z-800.f;
        target*=std::max(0.f,above*.02f);
        p.throttle=std::max(-1.f,p.throttle-above*.04f);
    }
    p.propSpeed+=(target-p.propSpeed)*ts*.01f;
    if (v.vehicleFlags&0x40000000u) {
        v.vehicleFlags &= ~VehicleFlag::kEngineOn;
        p.propSpeed=0.f;p.throttle=0.f;
    }
    return (v.vehicleFlags&VehicleFlag::kEngineOn) &&
        (p.propSpeed>.05f || double(SquaredXYZ(v.moveSpeed))>.05);
}
void FinishPlaneControl(PlanePhysicsState& p) {
    p.stallWarningTime=static_cast<std::uint16_t>(p.stallCounter);
    if (p.stallCounter>0) p.stallCounter=0;
}
void StepPlanePropellerAngle(PlanePhysicsState& p, float ts) {
    p.propAngle+=ts*p.propSpeed;
    while (p.propAngle>6.2831854820251465f) p.propAngle-=6.2831854820251465f;
}
PlaneSurfaceAngles GetPlaneSurfaceAngles(const PlanePhysicsState& p, int modelId) {
    constexpr float radians = .01745329238474369f;
    const float fraction = std::fabs(p.landingGear);
    const float flap = modelId == 476 && p.handling.gearDownLift > 1.f && fraction < 1.f
        ? (1.f-fraction)*.3f : 0.f;
    PlaneSurfaceAngles angles;
    angles.rudder = 40.f*radians*p.lateral;
    angles.leftElevator = 25.f*radians*p.pitch;
    angles.rightElevator = -(25.f*radians*p.pitch);
    angles.leftAileron = -30.f*radians*p.roll-flap;
    angles.rightAileron = -30.f*radians*p.roll+flap;
    if (modelId == 476) {
        angles.leftGear = -1.4835299253463745f*fraction;
        angles.rightGear = 1.4835299253463745f*fraction;
    }
    angles.propeller = p.propAngle+p.propAngle;
    return angles;
}
}
