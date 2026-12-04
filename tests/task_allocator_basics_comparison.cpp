#include "TaskAllocatorBasics.h"
#include "OracleFixture.h"
#include <vector>
struct References final : sa::PlayerAttackReferences {
    std::vector<std::int64_t> trace;
    std::uint32_t* field{};
    void Register(std::uint32_t& f) override { field=&f; trace.push_back(1); }
    void CleanUp(std::uint32_t&) override { field=nullptr; trace.push_back(2); }
    void Resolve() { if (field) *field=0; field=nullptr; }
};
int main(int argc, char** argv) {
    if (argc!=2) return 2;
    try {
        sa::oracle::Mismatches report("task_allocator_basics");
        for (const auto& r: sa::oracle::ReadFixture(argv[1])) {
            report.Case(); std::size_t c=0;
            auto check=[&](std::int64_t v) { report.Check(r,"state",r.At(c++),v); };
            References refs;
            if (r.tag=="F") {
                std::array<std::uint32_t,8> tasks;
                for(auto& t:tasks) t=r.U32(c++);
                sa::AbortTaskAllocator(); check(sa::ProcessBaseTaskAllocator());
                check(sa::IsTaskAllocatorFinished(tasks)); check(sa::AttackAllocatorType());
            } else if(r.tag=="L") {
                c=4;
                { sa::KillOnFootAllocator obj(r.At(1)?r.U32(0):0,r.I32(3),refs);
                  check(obj.target()); check(obj.group()); check(obj.GetType());
                  if(r.At(2)) refs.Resolve(); check(obj.target()); }
                const auto n=r.At(c++); report.Check(r,"trace size",n,refs.trace.size());
                for(std::int64_t i=0;i<n;++i) check(i<static_cast<std::int64_t>(refs.trace.size())?refs.trace[i]:-999);
            } else if(r.tag=="A") {
                sa::TaskTimer timer; c=2;
                sa::AllocateAttackTasks(timer,r.U32(0),0,r.I32(1),refs,[&](const sa::KillOnFootAllocator& obj) {
                    refs.trace.insert(refs.trace.end(),{3,obj.target()!=0,obj.group(),timer.start,timer.interval,timer.started});
                });
                check(timer.start);check(timer.interval);check(timer.started);
                const auto n=r.At(c++);report.Check(r,"trace size",n,refs.trace.size());
                for(std::int64_t i=0;i<n;++i) check(i<static_cast<std::int64_t>(refs.trace.size())?refs.trace[i]:-999);
            } else { report.Unknown(r); continue; }
            if(c!=r.values.size()) throw std::runtime_error("unexpected fixture length");
        }
        return report.Finish();
    } catch(const std::exception& e) { std::fprintf(stderr,"%s\n",e.what());return 1; }
}
