#include "PedGeometry.h"
#include "OracleFixture.h"
#include <array>
#include <bit>
#include <exception>
#include <vector>
using namespace sa;
using namespace sa::pedgeometry;
int main(int argc,char** argv) {
    if(argc!=2) { return 2; }
    try {
        sa::oracle::Mismatches report("ped_geometry_queries");
        ColModel model; Entity entity; entity.model=&model;
        std::array<int,6> counts{};
        for(const auto& r:sa::oracle::ReadFixture(argv[1])) {
            std::size_t next=0;
            const auto u=[&](){return r.U32(next++);};
            const auto f=[&](){return r.F32(next++);};
            const auto v=[&](){const float x=f(),y=f(),z=f();return Vector3{x,y,z};};
            const auto checkv=[&](const Vector3& got){
                report.Check(r,"vector x",r.At(next++),std::bit_cast<std::uint32_t>(got.x));
                report.Check(r,"vector y",r.At(next++),std::bit_cast<std::uint32_t>(got.y));
                report.Check(r,"vector z",r.At(next++),std::bit_cast<std::uint32_t>(got.z));
            };
            if(r.tag=="E") {
                ++counts[0]; entity.object=u()!=0; model=ColModel{}; model.hasCollisionVolumes=u()!=0;
                entity.matrix.right=v(); entity.matrix.forward=v(); entity.matrix.up=v(); entity.matrix.position=v();
                model.boxMin=v(); model.boxMax=v(); model.sphereRadius=f();
                for(auto n=u();n>0;--n){ColBox b;b.min=v();b.max=v();model.boxes.push_back(b);}
                for(auto n=u();n>0;--n){ColSphere s;s.centre=v();s.radius=f();model.spheres.push_back(s);}
                continue;
            }
            report.Case();
            if(r.tag=="C") {
                ++counts[1]; const float z=f(),radius=f();
                for(const auto& p:BoundingBoxCorners(z,entity,radius)) {checkv(p);}
            } else if(r.tag=="G") {
                ++counts[2]; const float z=f(),radius=f();
                const auto planes=BoundingBoxSegmentPlanes(z,entity,radius);
                for(const auto& p:planes.normals){checkv(p);}
                for(const auto d:planes.d){report.Check(r,"plane d",r.At(next++),std::bit_cast<std::uint32_t>(d));}
                checkv(BoundingBoxCentre(z,entity,radius));
            } else if(r.tag=="Q") {
                ++counts[3]; const float radius=f(); const auto ped=v(),point=v();const float targetRadius=f();
                report.Check(r,"inside",r.At(next++),LiesInsideBoundingBox(ped,point,entity,radius));
                report.Check(r,"blocking",r.At(next++),IsEntityBlockingTarget(entity,point,targetRadius,radius));
                report.Check(r,"ped hit side",r.At(next++),HitSide(ped,entity,radius));
            } else if(r.tag=="H") {
                ++counts[4]; Matrix ped;ped.right=v();ped.forward=v();const auto velocity=v();
                report.Check(r,"physical hit side",r.At(next++),PedHitSide(ped,velocity));
            } else if(r.tag=="T") {
                ++counts[5]; const float radius=f();const auto ped=v(),target=v();const auto force=static_cast<std::int32_t>(u());
                std::vector<std::uint32_t> calls;
                const auto los=[&](const Vector3& a,const Vector3& b){
                    for(float value:{a.x,a.y,a.z,b.x,b.y,b.z}){calls.push_back(std::bit_cast<std::uint32_t>(value));}
                    return LineHit{};
                };
                PointRoute route;
                const auto result=RouteRoundEntityBoundingBox(ped,entity,target,route,force,los,radius);
                report.Check(r,"route result",r.At(next++),result);
                const auto count=static_cast<std::int32_t>(u());
                report.Check(r,"route count",count,route.count);
                for(std::int32_t i=0;i<count;++i){checkv(route.points[static_cast<std::size_t>(i)]);}
                const auto expectedCalls=u();report.Check(r,"LOS call count",expectedCalls,static_cast<std::int64_t>(calls.size()/6));
                for(std::size_t i=0;i<expectedCalls*6;++i){
                    report.Check(r,"LOS argument",r.At(next++),i<calls.size()?calls[i]:0);
                }
            } else { report.Unknown(r); }
            report.Check(r,"record consumed",static_cast<std::int64_t>(r.values.size()),static_cast<std::int64_t>(next));
        }
        if(counts!=std::array<int,6>{192,192,192,768,192,192}){throw std::runtime_error("incomplete fixture");}
        return report.Finish();
    } catch(const std::exception& e){std::fprintf(stderr,"ped_geometry_queries: %s\n",e.what());return 1;}
}
