#include "PlaneLifecycle.h"
#include "PlanePhysics.h"
#include "OracleFixture.h"
#include <array>
#include <bit>
#include <exception>
#include <vector>
using U=std::uint32_t;
namespace {
using namespace sa::plane;
class Backend:public Services{
public:
    std::array<float,8> wheel{};std::array<U,3> flags{255,255,255};std::vector<std::int64_t> events;
    void HideFirstObject(std::int32_t node)override{events.insert(events.end(),{2,node});flags[node==4?0:node==5?1:2]=0;}
    float WheelPositionZ(std::int32_t i,bool alt)override{events.insert(events.end(),{1,i,alt});return wheel[static_cast<std::size_t>(i)*2+alt];}
    void KillEffect(U h)override{events.insert(events.end(),{3,h});}
    void DestroyEffect(U h)override{events.insert(events.end(),{4,h});}
    void FreeGunFlashArray(U h)override{events.insert(events.end(),{5,h==1});}
    void TerminateAudio()override{events.push_back(6);}
};
struct Fields{
    std::vector<std::int64_t> values;
    void F(float x){values.push_back(std::bit_cast<U>(x));}
    void I(std::int64_t x){values.push_back(x);}
};
Fields Snapshot(const State& s){
    Fields f;
    for(auto x:{s.yaw,s.pitch,s.roll,s.throttle,s.scriptThrottle,s.engineSpeed,s.propellerAngle,s.gearAngle,s.takeoffDirection,
        s.flightDirection,s.avoidingTerrain,s.lowestHeight,s.desiredHeight,s.minTerrainHeight,s.oldTilt,s.previousRoll}){f.F(x);}
    for(auto x:{s.stallCounter,s.onGroundTimer,s.damageWaveCounter,s.firePressedTime,s.lastMissileTarget,s.gunFlashArray,s.fire}){f.I(x);}
    for(auto x:s.nozzles){f.I(x);}
    for(auto x:{s.firingRate,s.sizeFlags,s.removalFlags,static_cast<std::uint8_t>(s.fxActive)}){f.I(x);}
    f.I(s.physicalFlags);f.I(s.subType);f.I(s.extendedRemovalRange);f.I(s.miscComponentAngle);
    for(auto x:s.wheelHeights){f.F(x);}
    f.F(s.door.openAngle);f.F(s.door.closedAngle);f.I(s.door.dirn);f.I(s.door.axis);f.I(s.door.state);
    f.F(s.door.angle);f.F(s.door.prevAngle);f.F(s.door.angVel);f.I(s.doorStatus);
    f.I(s.panel.frameId);f.I(s.panel.axis);f.F(s.panel.angleLimit);
    for(auto x:{s.panel.rotation.x,s.panel.rotation.y,s.panel.rotation.z,s.panel.position.x,s.panel.position.y,s.panel.position.z}){f.F(x);}
    return f;
}
}
int main(int argc,char** argv){
    if(argc!=2){return 2;}
    try{
        using namespace sa::plane;sa::oracle::Mismatches report("plane_lifecycle");std::array<int,6> counts{};
        for(const auto& r:sa::oracle::ReadFixture(argv[1])){
            report.Case();std::size_t next=0;Backend backend;
            const auto u=[&](){return r.U32(next++);};const auto f=[&](){return r.F32(next++);};
            const auto check=[&](std::int64_t x){report.Check(r,"state",r.At(next++),x);};
            const auto trace=[&](){const auto n=r.values.size()-next;report.Check(r,"trace count",static_cast<std::int64_t>(n),static_cast<std::int64_t>(backend.events.size()));for(std::size_t i=0;i<n;++i){check(i<backend.events.size()?backend.events[i]:-1);}};
            if(r.tag=="C"){
                ++counts[0];const auto model=static_cast<std::int32_t>(u());const auto limit=static_cast<std::uint16_t>(u());State s;
                for(float* x:{&s.yaw,&s.pitch,&s.roll,&s.throttle,&s.scriptThrottle,&s.engineSpeed,&s.propellerAngle,&s.gearAngle,&s.takeoffDirection,
                    &s.flightDirection,&s.avoidingTerrain,&s.lowestHeight,&s.desiredHeight,&s.minTerrainHeight,&s.oldTilt,&s.previousRoll}){*x=f();}
                for(U* x:{&s.stallCounter,&s.onGroundTimer,&s.damageWaveCounter,&s.firePressedTime,&s.lastMissileTarget,&s.gunFlashArray,&s.fire}){*x=u();}
                for(auto& x:s.nozzles){x=u();}
                s.firingRate=static_cast<std::uint8_t>(u());s.sizeFlags=static_cast<std::uint8_t>(u());s.removalFlags=static_cast<std::uint8_t>(u());s.fxActive=u()!=0;
                s.physicalFlags=u();s.subType=u();s.extendedRemovalRange=static_cast<std::uint16_t>(u());s.miscComponentAngle=static_cast<std::uint16_t>(u());
                for(auto& x:s.wheelHeights){x=f();}
                s.door.openAngle=f();s.door.closedAngle=f();s.door.dirn=static_cast<std::uint16_t>(u());s.door.axis=static_cast<std::uint8_t>(u());s.door.state=static_cast<std::uint8_t>(u());
                s.door.angle=f();s.door.prevAngle=f();s.door.angVel=f();s.doorStatus=static_cast<std::uint8_t>(u());
                s.panel.frameId=static_cast<std::int16_t>(r.I32(next++));s.panel.axis=static_cast<std::int16_t>(r.I32(next++));s.panel.angleLimit=f();
                s.panel.rotation={f(),f(),f()};s.panel.position={f(),f(),f()};
                for(auto& x:backend.wheel){x=f();}
                Initialise(s,model,limit,backend);for(auto x:Snapshot(s).values){check(x);}for(auto x:backend.flags){check(x);}trace();
            }else if(r.tag=="D"){
                ++counts[1];State s;s.gunFlashArray=u()?1u:0u;const auto count=u();std::array<U,6> flashes;
                for(auto& x:flashes){x=u();}for(auto& x:s.nozzles){x=u();}s.fire=u();
                ReleaseResources(s,std::span<const U>(flashes.data(),count),backend);check(s.gunFlashArray!=0);for(auto x:s.nozzles){check(x);}check(s.fire);trace();
            }else if(r.tag=="G"){
                ++counts[2];const auto up=u();sa::VehiclePhysicsState v;v.handling.dragMultiplier=f();v.plane.handling.gearUpResistance=f();
                if(up){sa::SetPlaneGearUp(v);}else{sa::SetPlaneGearDown(v);}
                check(std::bit_cast<U>(v.plane.landingGear));check(std::bit_cast<U>(v.airResistance));for(auto x:v.wheelStatus){check(x);}
            }else if(r.tag=="T"){
                ++counts[3];State s;const auto time=u();IsAlreadyFlying(s,time);check(s.onGroundTimer);
            }else if(r.tag=="F"){
                ++counts[4];const auto flags=static_cast<std::uint8_t>(u());check(SetupDamageAfterLoad(flags));
            }else if(r.tag=="N"){++counts[5];check(SetUpWheelColModel());check(BurstTyre());}else{report.Unknown(r);}
            report.Check(r,"record consumed",static_cast<std::int64_t>(r.values.size()),static_cast<std::int64_t>(next));
        }
        if(counts!=std::array<int,6>{96,96,384,384,256,1}){throw std::runtime_error("incomplete fixture");}
        return report.Finish();
    }catch(const std::exception& e){std::fprintf(stderr,"plane_lifecycle: %s\n",e.what());return 1;}
}
