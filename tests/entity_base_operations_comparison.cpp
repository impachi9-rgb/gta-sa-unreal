#include "EntityBaseOperations.h"
#include "OracleFixture.h"
using Words=std::vector<std::int64_t>;
sa::MatrixPayload Read(const sa::oracle::Record& r,std::size_t& c) {
    sa::MatrixPayload p;std::size_t m=0;
    for(auto* v:{&p.value.right,&p.value.forward,&p.value.up,&p.value.position}) {
        v->x=r.F32(c++);v->y=r.F32(c++);v->z=r.F32(c++);p.metadata[m++]=r.U32(c++);
    } return p;
}
Words Snapshot(const sa::MatrixPayload& p) {
    Words out;std::size_t m=0;
    for(const auto* v:{&p.value.right,&p.value.forward,&p.value.up,&p.value.position})
        out.insert(out.end(),{sa::oracle::BitsOfFloat(v->x),sa::oracle::BitsOfFloat(v->y),sa::oracle::BitsOfFloat(v->z),p.metadata[m++]});
    return out;
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    try {
        sa::oracle::Mismatches report("entity_base_operations");
        for(const auto& r:sa::oracle::ReadFixture(argv[1])) {
            if(r.tag!="E"){report.Unknown(r);continue;}report.Case();
            std::size_t c=11;auto source=Read(r,c);auto model=Read(r,c);
            std::array<std::uint8_t,4> flags;for(auto& flag:flags)flag=static_cast<std::uint8_t>(r.U32(c++));
            const auto originalFlags=flags;
            sa::EntityMatrixView view{r.At(1)?(r.At(2)?&model:&source):nullptr,r.At(0)?&model:nullptr,
                {r.F32(8),r.F32(9),r.F32(10)},r.F32(7),r.U32(4)};
            sa::BaseEntityProcessControl();sa::BaseEntityProcessCollision();sa::BaseEntityProcessShift();sa::BaseEntityFlagToDestroy();
            const auto collision=sa::BaseEntityTestCollision(r.At(0)!=0);
            sa::BaseEntityTeleport(view.position,r.At(0)!=0);sa::BaseEntityPreCollision(flags);
            const auto steps=sa::BaseEntityCollisionSteps(flags[0],flags[1]);
            if(flags!=originalFlags)throw std::runtime_error("no-op changed collision flags");
            auto check=[&](std::int64_t actual){report.Check(r,"state/trace",r.At(c++),actual);};
            check(collision);check(steps);check(sa::BaseEntityIsPhysical(static_cast<std::uint8_t>(r.U32(3))));
            const auto* parent=sa::GetBaseEntityModellingMatrix(view);
            if(parent && parent!=&model)throw std::runtime_error("wrong modelling identity");check(parent!=nullptr);
            Words trace;std::uint16_t modelIndex=static_cast<std::uint16_t>(r.U32(5));
            sa::UpdateBaseEntityRwMatrix(view);
            sa::SetBaseEntityModelIndex(r.U32(6),[&](std::uint32_t index){
                trace.insert(trace.end(),{1,index,modelIndex});modelIndex=static_cast<std::uint16_t>(index);
            },[&]{trace.insert(trace.end(),{2,0,modelIndex});});
            sa::UpdateBaseEntityRwFrame(view,[&](std::uint32_t frame){trace.insert(trace.end(),{3,frame,modelIndex});});
            for(auto v:Snapshot(source))check(v);for(auto v:Snapshot(model))check(v);check(modelIndex);
            const auto n=r.At(c++);if(n<0)throw std::runtime_error("negative trace size");report.Check(r,"trace size",n,trace.size());
            for(std::int64_t i=0;i<n;++i)check(i<static_cast<std::int64_t>(trace.size())?trace[i]:-999);
            if(c!=r.values.size())throw std::runtime_error("unexpected fixture length");
        }return report.Finish();
    }catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
