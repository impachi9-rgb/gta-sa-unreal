#include "PlanePhysics.h"
#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <filesystem>
#include "VehiclePad.h"
namespace {
int failures{};
float F(std::istream& f) { unsigned n{}; f >> n; return std::bit_cast<float>(n); }
sa::Vector3 V(std::istream& f) { return {F(f),F(f),F(f)}; }
void Check(bool result,const char* message) { if(!result) { ++failures;std::cerr<<message<<'\n'; } }
void Behaviour() {
    sa::VehiclePhysicsState v;v.modelId=476;v.kind=sa::VehicleKind::Plane;
    v.plane.handling.gearUpResistance=.5f;v.handling.dragMultiplier=2.f;
    sa::StepPlaneGear(v,true,1.f);
    Check(v.plane.landingGear==.02f && v.wheelStatus[0]==2,"gear starts retracting and wheels are disabled");
    for(int i=0;i<50;++i) sa::StepPlaneGear(v,false,1.f);
    Check(v.plane.landingGear==1.f && v.airResistance==.0005f,"gear retraction completes and reduces drag");
    sa::StepPlaneGear(v,true,1.f);
    Check(v.plane.landingGear<0.f,"gear starts extending with native negative encoding");
    for(int i=0;i<50;++i) sa::StepPlaneGear(v,false,1.f);
    Check(v.plane.landingGear==0.f && v.wheelStatus[0]==0,"gear extension restores wheels");
    v.wheelsSuspensionCompression[0]=.5f;sa::StepPlaneGear(v,true,1.f);
    Check(v.plane.landingGear==0.f,"contact prevents gear toggle");
    v.plane.propAngle=-1.f;sa::StepPlanePropellerAngle(v.plane,0.f);
    Check(v.plane.propAngle==-1.f,"negative prop angles remain unwrapped");
    v.wheelsSuspensionCompression.fill(1.f);v.plane.landingGear=.4f;
    sa::StepPlaneGear(v,true,1.f);
    Check(v.plane.landingGear==-.4f,"toggle reverses a moving gear without a jump");
    v.plane.landingGear=0.f;v.plane.handling.gearUpResistance=1.f;
    sa::StepPlaneGear(v,true,1.f);
    Check(v.plane.landingGear==0.f,"fixed Dodo gear stays down");
    sa::FlyingHandling h;
    h.thrust=.5f;h.thrustFallOff=.3f;h.yaw=-.0001f;h.yawStability=.004f;h.sideSlip=.1f;
    h.roll=.002f;h.rollStability=-.002f;h.pitch=.0002f;h.pitchStability=.002f;
    h.formLift=.008f;h.attackLift=.1f;h.gearDownLift=1.2f;h.windMultiplier=.2f;
    h.turnResistance={.998f,.998f,.99f};h.speedResistance={10.f,20.f,0.f};
    sa::VehiclePhysicsState start;start.kind=sa::VehicleKind::Plane;start.physicalFlags=2;
    start.mass=5000.f;start.turnMass=27083.3f;start.collision.boxMin.y=-5.f;
    start.moveSpeed={0.f,.5f,0.f};
    sa::PlaneFlyingInputs in;in.throttle=1.f;
    auto flight=start;sa::PlaneFlyingControl(flight,h,in);
    Check(flight.moveSpeed.y>start.moveSpeed.y && flight.moveSpeed.z>0.f,"powered flight adds forward thrust and lift");
    auto zero=start;in.timeStep=0.f;sa::PlaneFlyingControl(zero,h,in);
    Check(zero.moveSpeed.y==start.moveSpeed.y && zero.moveSpeed.z==0.f,"zero timestep does not apply flight forces");
    in.timeStep=1.f;in.pitch=1.f;auto pitch=start;sa::PlaneFlyingControl(pitch,h,in);
    Check(pitch.turnSpeed.x>0.f,"pulling back pitches the nose up");
    in.pitch=0.f;in.roll=1.f;auto roll=start;sa::PlaneFlyingControl(roll,h,in);
    Check(roll.turnSpeed.y>0.f,"right stick gives native roll torque");
    in.roll=0.f;in.lateral=-1.f;auto yaw=start;sa::PlaneFlyingControl(yaw,h,in);
    Check(yaw.turnSpeed.z>0.f,"left rudder gives native yaw torque");
    in.lateral=0.f;auto up=start;up.plane.landingGear=1.f;sa::PlaneFlyingControl(up,h,in);
    Check(flight.moveSpeed.z>up.moveSpeed.z,"native gear-down multiplier changes lift");
    in.windDirection={.3f,.1f,0.f};auto windy=start;sa::PlaneFlyingControl(windy,h,in);
    in.missionVehicle=true;auto mission=start;sa::PlaneFlyingControl(mission,h,in);
    Check(windy.moveSpeed.x!=mission.moveSpeed.x && mission.moveSpeed.x==0.f,"mission vehicles ignore air-relative wind");
    in.windDirection={};in.missionVehicle=false;auto stall=start;stall.moveSpeed.z=-.3f;
    sa::PlaneFlyingControl(stall,h,in);
    Check(stall.plane.stallCounter==20,"attack above 20 degrees records the native stall time");
}
void Flight(std::istream& f, unsigned scene) {
    sa::VehiclePhysicsState v;
    sa::PlaneFlyingInputs in;
    unsigned flags{}; f >> flags;
    if(flags&4) v.wheelsSuspensionCompression[0]=.5f;
    in.missionVehicle=(flags&1)!=0;
    v.plane.landingGear=F(f);v.collision.boxMin.y=F(f);
    v.kind=sa::VehicleKind::Plane;
    v.matrix.right=V(f);v.matrix.forward=V(f);v.matrix.up=V(f);v.matrix.position=V(f);
    v.mass=F(f);v.turnMass=F(f);v.moveSpeed=V(f);v.turnSpeed=V(f);v.centreOfMass=V(f);
    v.physicalFlags=2;
    in.windDirection=V(f);in.lateral=F(f);in.pitch=F(f);in.roll=F(f);in.throttle=F(f);in.timeStep=F(f);
    sa::FlyingHandling h;
    for (float* x : {&h.thrust,&h.thrustFallOff,&h.yaw,&h.yawStability,&h.sideSlip,&h.roll,&h.rollStability,
                     &h.pitch,&h.pitchStability,&h.formLift,&h.attackLift,&h.gearUpResistance,&h.gearDownLift,
                     &h.windMultiplier,&h.moveResistance}) *x=F(f);
    h.turnResistance=V(f);h.speedResistance=V(f);
    sa::PlaneFlyingControl(v,h,in);
    int field=0;
    for (float x : {v.moveSpeed.x,v.moveSpeed.y,v.moveSpeed.z,v.turnSpeed.x,v.turnSpeed.y,v.turnSpeed.z}) {
        const float expected=F(f);
        if (std::bit_cast<unsigned>(x)!=std::bit_cast<unsigned>(expected)) {
            if (failures++ < 30) std::cerr << scene << " field " << field << " expected " << std::bit_cast<unsigned>(expected)
                << " actual " << std::bit_cast<unsigned>(x) << " (" << expected << " vs " << x << ")\n";
        }
        ++field;
    }
    unsigned stall{};f >> stall;
    Check(stall==v.plane.stallCounter,"stall counter");
}
void Equal(float x,std::istream& f,unsigned scene,int field) {
    const float expected=F(f);
    if(std::bit_cast<unsigned>(x)!=std::bit_cast<unsigned>(expected)) {
        if(failures++<30) std::cerr<<"stage "<<scene<<" field "<<field<<" expected "<<std::bit_cast<unsigned>(expected)
            <<" actual "<<std::bit_cast<unsigned>(x)<<'\n';
    }
}
void Controls(std::istream& f,unsigned scene) {
    sa::VehiclePhysicsState v;sa::VehiclePadInput pad;
    int lr,ud,a,b,l,r,contact,toggle;
    f>>v.modelId>>lr>>ud>>a>>b>>l>>r>>contact>>toggle;
    pad.steerLeftRight=std::int16_t(lr);pad.steerUpDown=std::int16_t(ud);
    pad.accelerate=std::int16_t(a);pad.brake=std::int16_t(b);pad.lookLeft=l!=0;pad.lookRight=r!=0;
    pad.landingGearJustDown=toggle!=0;
    const float dt=F(f);v.plane.lateral=F(f);v.plane.pitch=F(f);v.plane.roll=F(f);
    v.plane.landingGear=F(f);v.handling.dragMultiplier=F(f);v.plane.handling.gearUpResistance=F(f);
    v.handling.steeringLock=F(f);v.moveSpeed=V(f);v.airResistance=.005f;
    if(contact) v.wheelsSuspensionCompression[0]=.5f;
    sa::PlaneKeyboardControls(v,pad,dt);
    int field=0;
    for(float x:{v.plane.lateral,v.plane.pitch,v.plane.roll,v.plane.throttle,v.steerAngle,v.gasPedal,
        v.brakePedal,v.plane.landingGear,v.airResistance}) Equal(x,f,scene,field++);
    for(auto x:v.wheelStatus) { unsigned expected{};f>>expected;Check(x==expected,"gear wheel status"); }
}
void Propeller(std::istream& f,unsigned scene) {
    sa::VehiclePhysicsState v;unsigned status,records;
    f>>v.modelId>>status>>v.vehicleFlags>>records;v.status=std::uint8_t(status);v.numEntitiesCollided=std::uint8_t(records);
    const float dt=F(f);v.plane.propSpeed=F(f);v.plane.throttle=F(f);v.matrix.position.z=F(f);v.moveSpeed=V(f);
    const bool flight=sa::StepPlanePropeller(v,dt);
    Equal(v.plane.propSpeed,f,scene,0);Equal(v.plane.throttle,f,scene,1);
    unsigned flags,expectedRecords,gate;f>>flags>>expectedRecords>>gate;
    if(v.vehicleFlags!=flags || v.numEntitiesCollided!=expectedRecords || flight!=(gate!=0)) { if(failures++<30) std::cerr<<"prop "<<scene<<" flags "<<v.vehicleFlags<<"/"<<flags<<" records "<<int(v.numEntitiesCollided)<<"/"<<expectedRecords<<" gate "<<flight<<"/"<<gate<<" speed "<<v.plane.propSpeed<<"\n"; }
}

std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path,std::ios::binary);return {std::istreambuf_iterator<char>(file),{}};
}
void Runway(const char* fixture,const char* content) {
    std::ifstream file(fixture);Check(bool(file),"runway fixture opens");
    const auto data=std::filesystem::path(content)/"data";
    sa::HandlingDataMgr handling;Check(handling.LoadHandlingData(Read(data/"handling.cfg")),"local handling loads");
    sa::SurfaceInfos surfaces;
    Check(surfaces.LoadSurfaceInfos(Read(data/"surfinfo.dat")),"local surfaces load");
    Check(surfaces.LoadAdhesiveLimits(Read(data/"surface.dat")),"local adhesive limits load");
    std::string name,handlingName;int id{};unsigned models{};
    while(file>>name>>id>>handlingName) {
        ++models;sa::VehicleModelSetup model;model.modelId=id;
        model.wheelSizeFront=F(file);model.wheelSizeRear=F(file);
        for(auto& x:model.wheelPositions) x=V(file);
        auto& col=model.collision;col.boxMin=V(file);col.boxMax=V(file);col.sphereCentre=V(file);col.sphereRadius=F(file);
        unsigned ns,nv,nt;file>>ns>>nv>>nt;
        for(unsigned i=0;i<ns;++i) {
            sa::ColSphere s;s.centre=V(file);s.radius=F(file);unsigned mat,flag,brightness,light;
            file>>mat>>flag>>brightness>>light;s.surface={std::uint8_t(mat),std::uint8_t(flag),std::uint8_t(brightness),std::uint8_t(light)};
            col.spheres.push_back(s);
        }
        for(unsigned i=0;i<nv;++i) { int x,y,z;file>>x>>y>>z;col.vertices.push_back({std::int16_t(x),std::int16_t(y),std::int16_t(z)}); }
        for(unsigned i=0;i<nt;++i) { unsigned a,b,c,m,l;file>>a>>b>>c>>m>>l;col.triangles.push_back({std::uint16_t(a),std::uint16_t(b),std::uint16_t(c),std::uint8_t(m),std::uint8_t(l)}); }
        Check(bool(file),"runway model row parses");
        const int hid=sa::HandlingDataMgr::GetHandlingId(handlingName);
        const auto* h=handling.GetVehiclePointer(unsigned(hid));const auto* fly=handling.GetFlyingPointer(std::uint8_t(hid));
        Check(h && fly,"plane ground and flying handling found");if(!h || !fly) return;
        sa::CollisionWorld scene;sa::ColModel ground;
        ground.boxMin={-2000.f,-2000.f,-2.f};ground.boxMax={2000.f,2000.f,0.f};ground.sphereRadius=3000.f;
        ground.boxes.push_back({ground.boxMin,ground.boxMax,{1,0,255,0}});
        scene.AddBuilding({scene.AddModel(ground),sa::Matrix{},true});
        sa::VehiclePhysicsWorld world(scene,surfaces);
        auto plane=sa::MakeAutomobile(model,*h,{0.f,-500.f,3.f},0.f);
        plane.kind=sa::VehicleKind::Plane;plane.plane.handling=*fly;
        sa::VehicleFrameInput in;
        const auto step=[&] { in.timeInMilliseconds+=20;++in.frameCounter;world.ProcessFrame(plane,in); };
        for(int i=0;i<150;++i) step();
        Check(plane.numContactWheels>0,"plane settles on runway");
        const float rest=plane.matrix.position.z;
        auto steering=plane;steering.moveSpeed={0.f,.15f,0.f};
        sa::VehicleFrameInput steer;steer.pad.accelerate=255;steer.pad.lookLeft=true;
        for(int i=0;i<30;++i) { steer.timeInMilliseconds+=20;world.ProcessFrame(steering,steer); }
        std::cout<<name<<" steer_angle="<<steering.steerAngle<<" fwdx="<<steering.matrix.forward.x<<" turnz="<<steering.turnSpeed.z<<"\n";
        Check(steering.steerAngle>0.f && steering.matrix.forward.x<0.f,"yaw input steers wheels left on runway");
        sa::DrivingKeys keys;keys.accelerate=true;sa::PadInput pad;
        bool roll=false,airborne=false;float maxHeight=rest;
        for(int i=0;i<1500;++i) {
            // Same keys accepted by -SaVehicleRoute: W, then W+DOWN to pull up.
            keys.steerDown=i>=500 && i<800;
            keys.landingGear=i==1000;
            pad.Update(sa::DrivingControllerState(keys));in.pad=sa::DriverPadInput(pad);step();
            roll=roll || (plane.numContactWheels>0 && plane.moveSpeed.y>.1f);
            airborne=airborne || (plane.numContactWheels==0 && plane.matrix.position.z>rest+5.f);
            maxHeight=std::max(maxHeight,plane.matrix.position.z);
            Check(std::isfinite(plane.matrix.position.z),"runway state is finite");
        }
        Check(roll,"plane rolls forward on wheels");Check(airborne,"plane takes off above runway");
        Check(plane.plane.landingGear==(id==476 ? 1.f : 0.f),"route retracts Rustler gear; Dodo keeps its fixed gear");
        auto landing=sa::MakeAutomobile(model,*h,{0.f,0.f,rest+1.f},0.f);
        landing.kind=sa::VehicleKind::Plane;landing.plane.handling=*fly;
        landing.moveSpeed={0.f,.1f,-.03f};
        sa::VehicleFrameInput descend;descend.pad.brake=255;
        bool landed=false;
        for(int i=0;i<300;++i) {
            descend.timeInMilliseconds+=20;world.ProcessFrame(landing,descend);
            landed=landed || landing.numContactWheels>0;
        }
        Check(landed && landing.matrix.position.z>0.f,"extended gear lands on runway");
        std::cout<<name<<" landing_vy="<<landing.moveSpeed.y<<" landing_z="<<landing.matrix.position.z<<" wheels="<<int(landing.numContactWheels)<<"\n";
        Check(std::fabs(landing.moveSpeed.y)<.05f,"wheel brakes stop landing roll");
        std::cout<<name<<" rest="<<rest<<" max_z="<<maxHeight<<" final_z="<<plane.matrix.position.z
            <<" prop="<<plane.plane.propSpeed<<" wheels="<<int(plane.numContactWheels)<<'\n';
    }
    Check(models==2,"both local planes checked");
}

}
int main(int argc,char** argv) {
    if(argc==4 && std::string(argv[1])=="--runway") { Runway(argv[2],argv[3]);return failures ? 1 : 0; }
    if(argc==1) { Behaviour();return failures ? 1 : 0; }
    std::ifstream file(argv[1]);Check(bool(file),"fixture opens");
    std::string line;unsigned flights{},controls{},props{},angles{},stalls{},surfaces{};
    while(std::getline(file,line)) {
        std::istringstream f(line);char tag{};f>>tag;
        if(tag=='F') Flight(f,flights++);
        else if(tag=='K') Controls(f,controls++);
        else if(tag=='P') Propeller(f,props++);
        else if(tag=='S') {
            sa::PlanePhysicsState p;p.lateral=F(f);p.pitch=F(f);p.roll=F(f);p.landingGear=F(f);p.propAngle=F(f);
            p.handling.gearDownLift=1.2f;const auto a=sa::GetPlaneSurfaceAngles(p,476);
            int field=0;for(float x:{a.rudder,a.leftElevator,a.rightElevator,a.leftAileron,a.rightAileron,a.leftGear,a.rightGear,a.propeller}) Equal(x,f,surfaces,field++);
            ++surfaces;
        }
        else if(tag=='T') {
            sa::PlanePhysicsState p;unsigned counter,time;f>>p.stallCounter>>counter>>time;
            sa::FinishPlaneControl(p);Check(p.stallCounter==counter && p.stallWarningTime==time,"stall audio/reset widths");++stalls;
        }
        else if(tag=='A') {
            sa::PlanePhysicsState p;p.propSpeed=F(f);const float dt=F(f);p.propAngle=F(f);
            sa::StepPlanePropellerAngle(p,dt);Equal(p.propAngle,f,angles++,0);
        }
        else Check(false,"unknown record");
        Check(bool(f),"fixture row is complete");
    }
    Check(flights==1600,"flight fixture count");
    Check(controls==800 && props==1200 && angles==300 && stalls==200 && surfaces==400,"stage fixture counts");
    std::cout<<flights<<" flights, "<<failures<<" failures\n";
    return failures ? 1 : 0;
}
