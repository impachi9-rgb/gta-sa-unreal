#include "HeliPhysics.h"
#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
namespace {
int failures{};
float F(std::istream& f) { unsigned n{}; f >> n; return std::bit_cast<float>(n); }
sa::Vector3 V(std::istream& f) { return {F(f),F(f),F(f)}; }
void Check(bool result, const char* message) {
    if (!result) { ++failures; std::cerr << message << '\n'; }
}
sa::FlyingHandling MaverickHandling() {
    sa::FlyingHandling h;
    h.thrust=.6f; h.thrustFallOff=.85f; h.yaw=-.0005f; h.yawStability=.005f;
    h.sideSlip=.03f; h.roll=.001f; h.rollStability=1.5f; h.pitch=.001f;
    h.pitchStability=1.5f; h.formLift=.6f; h.attackLift=.002f;
    h.gearUpResistance=.2f; h.gearDownLift=1.f; h.windMultiplier=.2f;
    h.moveResistance=.9985f; h.turnResistance={.992f,.992f,.996f};
    h.speedResistance={.5f,.5f,10.f};
    return h;
}
// CHeli::ProcessControlInputs without the mouse camera (0xB6EC2E clear), as the K oracle runs it.
sa::HeliPhysicsState KeyboardControls(const sa::VehiclePadInput& pad) {
    sa::VehiclePhysicsState v;
    std::int32_t last=2;
    sa::HeliPlayerControlInputs(v,last,pad,{});
    return v.heli;
}
void Behaviour() {
    sa::HeliRotorState rotor;
    sa::HeliRotorInputs in;
    in.timeStep=0.f;
    sa::StepHeliRotor(rotor,in);
    Check(rotor.speed==.001f,"rotor increment is per call, even with zero timestep");
    rotor.speed=.2195f; sa::StepHeliRotor(rotor,in);
    Check(rotor.speed>.22f,"rotor can overshoot threshold without a clamp");
    in.physicalFlags=0x100; rotor.speed=0.f; sa::StepHeliRotor(rotor,in);
    Check(rotor.speed==0.f,"submerged rotor does not start");
    in.physicalFlags=0; in.status=5; in.modelFlags=0x2000000; in.timeStep=1.f;
    rotor.speed=.1f; rotor.vehicleFlags=0xFFFFFFFFu; rotor.collisionRecords=3;
    sa::StepHeliRotor(rotor,in);
    Check(rotor.speed==.1f-.00055f && !(rotor.vehicleFlags&0x10) && rotor.collisionRecords==0,
          "rotor shutdown resets engine and collision records");
    rotor.speed=.0001f; sa::StepHeliRotor(rotor,in);
    Check(rotor.speed==0.f,"shutdown stops at zero");
    rotor.speed=.22f; rotor.mainAngle=-6.28f; rotor.tailAngle=-7.f;
    sa::StepHeliRotorAngles(rotor,487,1.f);
    Check(rotor.mainAngle>-6.283186f && rotor.mainAngle<0.f,"main rotor wraps negative angles");
    Check(rotor.tailAngle<-7.f,"tail rotor retains native negative unwrapped angle");
    sa::VehiclePadInput pad;
    pad.accelerate=255;pad.steerLeftRight=200;pad.steerUpDown=-200;
    pad.lookLeft=true;pad.lookRight=true;
    const auto keys=KeyboardControls(pad);
    Check(keys.throttle==1.f && keys.roll==-1.f && keys.pitch==-1.f && keys.lateral==-1.f,
          "keyboard clamp and left yaw precedence");
    {
        // CHeli::ProcessControlInputs beyond the keyboard (0x6C4830).
        sa::VehiclePhysicsState v; v.heli.handling=MaverickHandling();
        sa::VehiclePadInput none; sa::HeliPlayerInputs mouse;
        mouse.useMouse3rdPerson=true; mouse.enableMouseFlying=true; mouse.mouseX=40.f; mouse.mouseY=-20.f;
        std::int32_t last=0;
        sa::HeliPlayerControlInputs(v,last,none,mouse);
        Check(last==2 && v.heli.roll<0.f && v.heli.pitch<0.f,"the mouse flies: right rolls right, up pitches down");
        const float heldRoll=v.heli.roll;
        mouse.mouseX=mouse.mouseY=0.f;
        sa::HeliPlayerControlInputs(v,last,none,mouse);
        Check(last==2 && v.heli.roll<0.f && v.heli.roll>heldRoll,"still mouse controls return towards level");
        sa::VehiclePadInput stick; stick.steerUpDown=128;
        sa::HeliPlayerControlInputs(v,last,stick,mouse);
        Check(last==0 && v.heli.pitch==1.f && v.heli.roll==0.f,"a stick takes over from the mouse");
        sa::VehiclePadInput hover; hover.horn=true; hover.lookRight=true;
        v.moveSpeed={0.f,.2f,0.f};
        sa::HeliPlayerControlInputs(v,last,hover,{});
        Check(v.heli.lateral==0.f && v.heli.pitch==.3f && v.heli.roll==0.f,"the horn hovers against the drift");
        v.matrix.up.z=-1.f;
        sa::HeliPlayerControlInputs(v,last,hover,{});
        Check(v.heli.lateral==1.f,"no hover upside down");
        sa::VehiclePadInput disabled; disabled.disablePlayerControls=true;
        v.moveSpeed={.6f,0.f,.8f}; v.health=200.f;
        const bool keep=sa::HeliPlayerControlInputs(v,last,disabled,{});
        Check(keep && std::fabs(v.moveSpeed.x-.168f)<1e-6f && std::fabs(v.moveSpeed.z-.224f)<1e-6f,
              "disabled controls cap the speed at 0.28 and clear the area");
        Check(v.heli.throttle==-.1f && v.heli.lateral==.5f,"a burning helicopter sinks and spins");
    }
    sa::HandlingDataMgr handling;
    Check(handling.LoadHandlingData("LANDSTAL 1500 3500 2.0 0 0 -.1 75 .75 .8 .5 5 160 20 10 R P 8 .55 0 30 1.2 .1 5 .3 -.15 .5 0 .25 .5 20000 0 0 1 1 0\n"),
          "synthetic ground handling loads");
    sa::CollisionWorld scene;
    sa::ColModel ground;
    ground.boxMin={-200.f,-200.f,-2.f};ground.boxMax={200.f,200.f,0.f};
    ground.sphereCentre={0.f,0.f,-1.f};ground.sphereRadius=300.f;
    ground.boxes.push_back({ground.boxMin,ground.boxMax,{1,0,0,0}});
    scene.AddBuilding({scene.AddModel(ground),sa::Matrix{},true});
    sa::SurfaceInfos surfaces;
    sa::VehiclePhysicsWorld world(scene,surfaces);
    sa::VehicleModelSetup model;
    model.modelId=487;
    model.collision.boxMin={-1.f,-2.f,-.5f};model.collision.boxMax={1.f,2.f,1.f};
    model.collision.sphereRadius=3.f;
    model.collision.spheres.push_back({{0.f,0.f,.1f},.5f,{63,0,255,0}});
    model.wheelPositions={sa::Vector3{-.9f,1.4f,-.35f},{-.9f,-1.4f,-.35f},
                          {.9f,1.4f,-.35f},{.9f,-1.4f,-.35f}};
    model.wheelSizeFront=.7f;model.wheelSizeRear=.7f;
    auto heli=sa::MakeAutomobile(model,handling.Vehicles()[0],{0.f,0.f,1.2f},0.f);
    heli.kind=sa::VehicleKind::Heli;heli.heli.handling=MaverickHandling();
    heli.mass=5000.f;heli.turnMass=29270.8f;heli.vehicleLowerFlags|=0x40;
    sa::VehicleFrameInput frame;frame.pad.accelerate=255;
    for(int i=0;i<400;++i) {
        frame.timeInMilliseconds+=20;frame.frameCounter++;
        world.ProcessFrame(heli,frame);
    }
    Check(heli.heli.rotorSpeed>=.22f,"whole frame spins up the rotor");
    Check(heli.matrix.position.z>5.f && heli.moveSpeed.z>0.f,"whole frame lifts from synthetic ground");
    Check(heli.heli.rotorAngle!=0.f && heli.heli.tailRotorAngle<0.f,"whole frame updates both rotor angles");
    const float startY=heli.matrix.position.y;
    frame.pad.steerUpDown=-64;
    for(int i=0;i<120;++i) {
        frame.timeInMilliseconds+=20;frame.frameCounter++;
        world.ProcessFrame(heli,frame);
    }
    Check(heli.matrix.position.y>startY+1.f,"whole frame pitch moves the helicopter forward");
    Check(std::isfinite(heli.matrix.position.z) && std::isfinite(heli.turnSpeed.x),"whole frame stays finite");
    auto h=MaverickHandling();
    sa::VehiclePhysicsState v;
    v.mass=5000.f;v.turnMass=29270.8f;v.physicalFlags=2;
    sa::HeliFlyingInputs controls;controls.throttle=1.f;
    sa::HeliFlyingControl(v,h,controls);
    Check(v.moveSpeed.z>.008f,"powered upright flight overcomes gravity");
    auto high=v;high.moveSpeed={};high.matrix.position.z=900.f;
    sa::HeliFlyingControl(high,h,controls);
    Check(high.moveSpeed.z<v.moveSpeed.z,"ceiling reduces lift");
    const auto before=v.moveSpeed;controls.timeStep=0.f;
    sa::HeliFlyingControl(v,h,controls);
    Check(v.moveSpeed.x==before.x && v.moveSpeed.y==before.y && v.moveSpeed.z==before.z,
          "zero timestep leaves velocity unchanged");
    v.moveSpeed={};v.turnSpeed={};controls.timeStep=1.f;controls.pitch=-1.f;
    sa::HeliFlyingControl(v,h,controls);
    Check(v.turnSpeed.x<0.f,"forward pitch produces the native signed torque");
}
// One P line of the oracle: all of CHeli::ProcessControlInputs (0x6C4830) on a vehicle.
void PlayerControls(std::istream& f, unsigned scene) {
    int lr,ud,a,b,l,r,horn,disable,look,useMouse,flying,last;
    f >> lr >> ud >> a >> b >> l >> r >> horn >> disable >> look >> useMouse >> flying >> last;
    sa::VehiclePadInput pad;
    pad.steerLeftRight=std::int16_t(lr);pad.steerUpDown=std::int16_t(ud);
    pad.accelerate=std::int16_t(a);pad.brake=std::int16_t(b);pad.lookLeft=l!=0;pad.lookRight=r!=0;
    pad.horn=horn!=0;pad.disablePlayerControls=disable!=0;pad.vehicleMouseLook=look!=0;
    sa::HeliPlayerInputs in;
    in.useMouse3rdPerson=useMouse!=0;in.enableMouseFlying=flying!=0;
    in.mouseX=F(f);in.mouseY=F(f);
    sa::VehiclePhysicsState v;
    v.matrix.right=V(f);v.matrix.forward=V(f);v.matrix.up=V(f);v.moveSpeed=V(f);
    v.heli.lateral=F(f);v.heli.pitch=F(f);v.heli.roll=F(f);v.heli.throttle=F(f);
    v.heli.handling.pitchStability=F(f);v.heli.handling.rollStability=F(f);
    v.health=F(f);in.timeStep=F(f);
    std::int32_t lastControl=last;
    const bool keep=sa::HeliPlayerControlInputs(v,lastControl,pad,in);
    int field=0;
    for (float x : {v.heli.lateral,v.heli.pitch,v.heli.roll,v.heli.throttle,v.moveSpeed.x,v.moveSpeed.y,v.moveSpeed.z}) {
        const float expected=F(f);
        if (std::bit_cast<unsigned>(x)!=std::bit_cast<unsigned>(expected) && failures++ < 30)
            std::cerr << "player control " << scene << " field " << field << " expected " << expected << " actual " << x << '\n';
        ++field;
    }
    int expectedLast{},expectedKeep{}; f >> expectedLast >> expectedKeep;
    if ((lastControl!=expectedLast || int(keep)!=expectedKeep || !f) && failures++ < 30)
        std::cerr << "player control " << scene << " last input/keep-clear differ\n";
}
void Flight(std::istream& f, unsigned scene) {
    sa::VehiclePhysicsState v;
    sa::HeliFlyingInputs in;
    unsigned flags{}; f >> flags;
    in.missionVehicle=(flags&1)!=0;in.minimumTilt=(flags&2)!=0;
    v.matrix.right=V(f);v.matrix.forward=V(f);v.matrix.up=V(f);v.matrix.position=V(f);
    v.mass=F(f);v.turnMass=F(f);v.moveSpeed=V(f);v.turnSpeed=V(f);v.centreOfMass=V(f);
    v.physicalFlags=2;
    in.windDirection=V(f);in.lateral=F(f);in.pitch=F(f);in.roll=F(f);in.throttle=F(f);in.timeStep=F(f);
    sa::FlyingHandling h;
    for (float* x : {&h.thrust,&h.thrustFallOff,&h.yaw,&h.yawStability,&h.sideSlip,&h.roll,&h.rollStability,
                     &h.pitch,&h.pitchStability,&h.formLift,&h.attackLift,&h.gearUpResistance,&h.gearDownLift,
                     &h.windMultiplier,&h.moveResistance}) *x=F(f);
    h.turnResistance=V(f);h.speedResistance=V(f);
    sa::HeliFlyingControl(v,h,in);
    int field=0;
    for (float x : {v.moveSpeed.x,v.moveSpeed.y,v.moveSpeed.z,v.turnSpeed.x,v.turnSpeed.y,v.turnSpeed.z}) {
        const float expected=F(f);
        if (std::bit_cast<unsigned>(x)!=std::bit_cast<unsigned>(expected)) {
            if (failures++ < 30) std::cerr << scene << " field " << field << " expected " << std::bit_cast<unsigned>(expected)
                << " actual " << std::bit_cast<unsigned>(x) << " (" << expected << " vs " << x << ")\n";
        }
        ++field;
    }
}
}
int main(int argc, char** argv) {
    Behaviour();
    if (argc > 1) {
        std::ifstream file(argv[1]);
        unsigned rotors=0,flights=0,controls=0,angles=0,players=0;
        std::string line;
        while (std::getline(file,line)) {
            std::istringstream f(line); char tag{}; f >> tag;
            if (tag=='K') {
                sa::VehiclePadInput pad;
                int lr,ud,a,b,l,r; f >> lr >> ud >> a >> b >> l >> r;
                pad.steerLeftRight=std::int16_t(lr);pad.steerUpDown=std::int16_t(ud);
                pad.accelerate=std::int16_t(a);pad.brake=std::int16_t(b);pad.lookLeft=l!=0;pad.lookRight=r!=0;
                const auto in=KeyboardControls(pad);
                for(float x:{in.lateral,in.pitch,in.roll,in.throttle}) if (std::bit_cast<unsigned>(x)!=std::bit_cast<unsigned>(F(f))) ++failures;
                ++controls; continue;
            }
            if (tag=='A') {
                int model;f >> model;
                sa::HeliRotorState state;state.speed=F(f);const float dt=F(f);
                state.mainAngle=F(f);state.tailAngle=F(f);
                sa::StepHeliRotorAngles(state,model,dt);
                if(std::bit_cast<unsigned>(state.mainAngle)!=std::bit_cast<unsigned>(F(f))) ++failures;
                if(std::bit_cast<unsigned>(state.tailAngle)!=std::bit_cast<unsigned>(F(f))) ++failures;
                ++angles;continue;
            }
            if (tag=='F') { Flight(f,flights++); continue; }
            if (tag=='P') { PlayerControls(f,players++); continue; }
            if (tag!='R') { ++failures; continue; }
            unsigned speed,dt,status,model,flags,physical,models,records,expected,ef,er;
            f >> speed >> dt >> status >> model >> flags >> physical >> models >> records >> expected >> ef >> er;
            sa::HeliRotorState actual;
            actual.speed=std::bit_cast<float>(speed);actual.vehicleFlags=flags;actual.collisionRecords=std::uint8_t(records);
            sa::StepHeliRotor(actual,{std::bit_cast<float>(dt),models,physical,int(model),std::uint8_t(status)});
            if (std::bit_cast<unsigned>(actual.speed)!=expected || actual.vehicleFlags!=ef || actual.collisionRecords!=er) {
                if (failures++ < 10) std::cerr << "rotor case " << rotors << " differs\n";
            }
            if (!f) ++failures;
            ++rotors;
        }
        if (rotors!=3000 || flights!=1000 || controls!=500 || angles!=500 || players!=1500 || !file.eof()) ++failures;
    }
    std::cout << failures << " failures\n";
    return failures ? 1 : 0;
}
