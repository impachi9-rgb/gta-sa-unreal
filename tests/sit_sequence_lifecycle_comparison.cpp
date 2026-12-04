#include "PedAttractorUse.h"
#include "PlayerControl.h"
#include "OracleFixture.h"
#include <exception>
#include <memory>
#include <vector>
int main(int argc,char** argv){
 if(argc!=2){return 2;}
 try{
  sa::oracle::Mismatches report("sit_sequence_lifecycle");int cases=0;
  for(const auto& r:sa::oracle::ReadFixture(argv[1])){
   if(r.tag!="C"){report.Unknown(r);continue;}
   ++cases;report.Case();const auto duration=r.I32(0);const bool step=r.U32(1)!=0,instant=r.U32(2)!=0,loaded=r.U32(3)!=0,allow=r.U32(4)!=0;
   const auto index=r.I32(5),passes=r.I32(6);std::size_t next=7;
   const auto check=[&](std::int64_t value){report.Check(r,"state",r.At(next++),value);};
   std::vector<std::int64_t> events;sa::CrtRandom random;
   auto source=std::make_unique<sa::PedSitSequence>(duration,step,instant);auto* const current=source.get();
   sa::PedSitServices services;
   services.attractorsBlockLoaded=[&](){if(!loaded){events.insert(events.end(),{3,index+0x63E7,8});}return loaded;};
   services.retainAttractorsBlock=[&events,current,index](){
    events.insert(events.end(),{1,index,current->animsReferenced()});
    return [&events,current,index](){events.insert(events.end(),{2,index,current->animsReferenced()});};
   };
   for(int i=0;i<passes;++i){source->Process(0,services,random);}
   check(source->duration());check(source->sitOnStep());check(source->doInstantly());check(source->animsReferenced());check(source->GetTaskType());
   auto clone=source->Clone([&](std::int32_t ms,bool onStep,bool instantly)->std::unique_ptr<sa::PedSitSequence>{
    events.insert(events.end(),{4,0,0});return allow?std::make_unique<sa::PedSitSequence>(ms,onStep,instantly):nullptr;
   });
   const bool expectedClone=r.U32(next++)!=0;
   report.Check(r,"allocation result",expectedClone,clone!=nullptr);
   if(expectedClone){
    if(!clone){throw std::runtime_error("unexpected null clone");}
    check(clone->duration());check(clone->sitOnStep());check(clone->doInstantly());check(clone->animsReferenced());check(clone->GetTaskType());
    check(clone->stage()==sa::PedSitSequence::Stage::StandStill && !clone->idleAnimation());
    // The ordinary allocation path must produce the same fresh configuration too.
    auto normal=source->Clone();
    report.Check(r,"default clone allocated",1,normal!=nullptr);
    if(normal){
     report.Check(r,"default duration",clone->duration(),normal->duration());
     report.Check(r,"default step",clone->sitOnStep(),normal->sitOnStep());
     report.Check(r,"default instant",clone->doInstantly(),normal->doInstantly());
     report.Check(r,"default no reference",0,normal->animsReferenced());
    }
   }
   clone.reset();source.reset();
   const auto expectedEvents=r.U32(next++);
   report.Check(r,"event count",expectedEvents,static_cast<std::int64_t>(events.size()/3));
   for(std::size_t i=0;i<expectedEvents*3;++i){check(i<events.size()?events[i]:-1);}
   report.Check(r,"record consumed",static_cast<std::int64_t>(r.values.size()),static_cast<std::int64_t>(next));
  }
  if(cases!=128){throw std::runtime_error("incomplete fixture");}
  return report.Finish();
 }catch(const std::exception& e){std::fprintf(stderr,"sit_sequence_lifecycle: %s\n",e.what());return 1;}
}
