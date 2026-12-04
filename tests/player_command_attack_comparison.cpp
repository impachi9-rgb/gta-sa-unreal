#include "PlayerCommandAttack.h"
#include "OracleFixture.h"
#include <array>
#include <exception>
#include <vector>
namespace {
struct Event {int kind;std::uint32_t value;std::uint32_t* field;};
class References:public sa::PlayerAttackReferences {
public:
 std::vector<Event> events;
 void Register(std::uint32_t& field)override{events.push_back({1,field,&field});}
 void CleanUp(std::uint32_t& field)override{events.push_back({2,field,&field});}
};
}
int main(int argc,char** argv){
 if(argc!=2){return 2;}
 try{
  sa::oracle::Mismatches report("player_command_attack");int cases=0;
  for(const auto& r:sa::oracle::ReadFixture(argv[1])){
   if(r.tag!="C"){report.Unknown(r);continue;}
   ++cases;report.Case();References refs;std::size_t next=5;
   const auto check=[&](std::int64_t value){report.Check(r,"state",r.At(next++),value);};
   const auto target=r.U32(0),player=r.U32(1),clear=r.U32(4);
   const std::uint32_t* targetAddress=nullptr;const std::uint32_t* playerAddress=nullptr;
   {
    sa::PlayerCommandAttackAllocator allocator(target,r.I32(2),r.I32(3),player,refs);
    targetAddress=&allocator.target();playerAddress=&allocator.originator();
    check(1);check(allocator.target());check(allocator.groupId());check(allocator.originator());
    check(allocator.timer().start);check(allocator.timer().interval);check(allocator.timer().started);check(allocator.timerStopped());
    check(allocator.pedType());check(allocator.GetType());
    for(auto& event:refs.events){
     if(((clear&1u)&&event.field==targetAddress)||((clear&2u)&&event.field==playerAddress)){*event.field=0;}
    }
   }
   const auto count=r.U32(next++);
   report.Check(r,"reference event count",count,static_cast<std::int64_t>(refs.events.size()));
   for(std::uint32_t i=0;i<count;++i){
    if(i<refs.events.size()){
     const auto& event=refs.events[i];check(event.kind);check(event.value);
     check(event.field==targetAddress?1:event.field==playerAddress?2:0);
    }else{check(-1);check(-1);check(-1);}
   }
   report.Check(r,"record consumed",static_cast<std::int64_t>(r.values.size()),static_cast<std::int64_t>(next));
  }
  if(cases!=256){throw std::runtime_error("incomplete fixture");}
  return report.Finish();
 }catch(const std::exception& e){std::fprintf(stderr,"player_command_attack: %s\n",e.what());return 1;}
}
