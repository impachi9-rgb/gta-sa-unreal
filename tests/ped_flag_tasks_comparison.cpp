#include "PedFlagTasks.h"
#include "OracleFixture.h"
#include <exception>
#include <memory>

template<class Task>
void Compare(const sa::oracle::Record& r,sa::oracle::Mismatches& report){
 const auto value=static_cast<std::uint8_t>(r.U32(1));const bool allow=r.U32(2)!=0;
 sa::PedFlagState ped{r.U32(3),r.U32(4)};Task task(value);
 const bool processed=task.ProcessPed(ped),aborted=task.MakeAbortable(r.I32(5));std::size_t next=6;
 const auto check=[&](std::int64_t x){report.Check(r,"state",r.At(next++),x);};
 check(task.value());check(task.GetTaskType());check(processed);check(aborted);check(ped.behaviorFlags);check(ped.weaponFlags);
 int attempts=0;
 auto clone=task.Clone([&](std::uint8_t v)->std::unique_ptr<Task>{++attempts;return allow?std::make_unique<Task>(v):nullptr;});
 const bool expectedClone=r.U32(next++)!=0;
 report.Check(r,"clone allocation",expectedClone,clone!=nullptr);
 if(expectedClone){
  if(!clone){throw std::runtime_error("unexpected null clone");}
  check(clone->value());check(clone->GetTaskType());
  auto normal=task.Clone();report.Check(r,"default allocation",1,normal!=nullptr);
  if(normal){report.Check(r,"default clone value",clone->value(),normal->value());report.Check(r,"default clone type",clone->GetTaskType(),normal->GetTaskType());}
 }
 check(attempts);
 report.Check(r,"record consumed",static_cast<std::int64_t>(r.values.size()),static_cast<std::int64_t>(next));
}
int main(int argc,char** argv){
 if(argc!=2){return 2;}
 try{
  sa::oracle::Mismatches report("ped_flag_tasks");int cases=0;
  for(const auto& r:sa::oracle::ReadFixture(argv[1])){
   if(r.tag!="C"){report.Unknown(r);continue;}
   ++cases;report.Case();
   if(r.U32(0)==0){Compare<sa::IgnoreWeaponRangeTask>(r,report);}
   else if(r.U32(0)==1){Compare<sa::KindaStayInSamePlaceTask>(r,report);}
   else{throw std::runtime_error("unknown task kind");}
  }
  if(cases!=1024){throw std::runtime_error("incomplete fixture");}
  return report.Finish();
 }catch(const std::exception& e){std::fprintf(stderr,"ped_flag_tasks: %s\n",e.what());return 1;}
}
