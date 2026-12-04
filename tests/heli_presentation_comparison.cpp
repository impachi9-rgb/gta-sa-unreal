#include "HeliPresentation.h"
#include "OracleFixture.h"
#include <array>
#include <bit>
#include <exception>
#include <vector>
using U=std::uint32_t;
namespace {
using namespace sa::heli;
class Backend: public Services {
public:
    std::array<U,4> atomics{};
    std::vector<std::int64_t> events;
    void SetVehicleColours(const std::array<std::uint8_t,4>& colours) override {events.push_back(1);events.insert(events.end(),colours.begin(),colours.end());}
    U CurrentAtomic(U frame) override {events.insert(events.end(),{2,frame});return atomics[frame-1];}
    void SetAtomicAlpha(U atomic,std::uint8_t alpha) override {events.insert(events.end(),{3,atomic,alpha});}
    void RenderEntity() override {events.push_back(4);}
    void KillEffect(U effect) override {events.insert(events.end(),{5,effect});}
    void DestroyEffect(U effect) override {events.insert(events.end(),{6,effect});}
    void FreeGunFlashArray(U array) override {events.insert(events.end(),{7,array==1});}
    void TerminateAudio() override {events.push_back(8);}
};
}
int main(int argc,char** argv){
    if(argc!=2){return 2;}
    try{
        using namespace sa::heli;
        sa::oracle::Mismatches report("heli_presentation");std::array<int,6> counts{};
        for(const auto& r:sa::oracle::ReadFixture(argv[1])){
            report.Case();Backend backend;std::size_t next=0;
            const auto u=[&](){return r.U32(next++);};const auto f=[&](){return r.F32(next++);};
            const auto vec=[&](){float x=f(),y=f(),z=f();return sa::Vector3{x,y,z};};
            const auto light=[&](){SearchLight l;l.source=vec();l.target=vec();l.radius=f();l.brightness=f();l.uniqueId=u();l.clipIfColliding=static_cast<std::uint8_t>(u());l.renderGroundLight=static_cast<std::uint8_t>(u());return l;};
            const auto registry=[&](){Registry reg;reg.helicopters={u(),u()};reg.count=u();reg.policeHelisAllowed=u()!=0;for(auto& l:reg.lights){l=light();}return reg;};
            const auto check=[&](std::int64_t got){report.Check(r,"state",r.At(next++),got);};
            const auto checkfloat=[&](float got){check(std::bit_cast<U>(got));};
            const auto checkreg=[&](const Registry& reg){
                for(auto h:reg.helicopters){check(h);}check(reg.count);check(reg.policeHelisAllowed);
                for(const auto& l:reg.lights){
                    for(float v:{l.source.x,l.source.y,l.source.z,l.target.x,l.target.y,l.target.z,l.radius,l.brightness}){checkfloat(v);}
                    check(l.uniqueId);check(l.clipIfColliding);check(l.renderGroundLight);
                }
            };
            const auto trace=[&](){
                const auto expected=r.values.size()-next;
                report.Check(r,"trace length",static_cast<std::int64_t>(expected),static_cast<std::int64_t>(backend.events.size()));
                for(std::size_t i=0;i<expected;++i){report.Check(r,"service event",r.At(next++),i<backend.events.size()?backend.events[i]:-1);}
            };
            if(r.tag=="R"){
                ++counts[0];RenderState state;const auto time=u();
                for(auto& c:state.colours){c=static_cast<std::uint8_t>(u());}
                for(auto& frame:state.rotorFrames){frame=u();}
                for(auto& atomic:backend.atomics){atomic=u();}
                Render(state,time,backend);check(state.removalDeadline);trace();
            }else if(r.tag=="D"){
                ++counts[1];Handle array=u()?1u:0u;const auto count=u();std::array<U,6> flashes;
                for(auto& effect:flashes){effect=u();}
                ReleaseResources(array,std::span<const U>(flashes.data(),count),backend);check(array!=0);trace();
            }else if(r.tag=="I"){
                ++counts[2];auto reg=registry();InitHelis(reg);checkreg(reg);
            }else if(r.tag=="A"){
                ++counts[3];auto reg=registry();const auto added=light();AddSearchLight(reg,added);checkreg(reg);
            }else if(r.tag=="F"){
                ++counts[4];const auto flags=static_cast<std::uint8_t>(u());check(SetupDamageAfterLoad(flags));
            }else if(r.tag=="N"){
                ++counts[5];check(SetUpWheelColModel());check(BurstTyre());PreRenderAlways();
            }else{report.Unknown(r);}
            report.Check(r,"record consumed",static_cast<std::int64_t>(r.values.size()),static_cast<std::int64_t>(next));
        }
        if(counts!=std::array<int,6>{256,96,128,128,256,1}){throw std::runtime_error("incomplete fixture");}
        return report.Finish();
    }catch(const std::exception& e){std::fprintf(stderr,"heli_presentation: %s\n",e.what());return 1;}
}
