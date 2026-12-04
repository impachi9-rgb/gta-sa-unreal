#include "CoreUtilities.h"
#include "ColourOctree.h"
#include "MatrixLinkLists.h"
#include "OracleFixture.h"
#include <array>
#include <bit>
#include <exception>
#include <vector>
using U=std::uint32_t;
int main(int argc,char** argv){
 if(argc!=2){return 2;}
 try{
  sa::oracle::Mismatches report("core_utilities");sa::ColourOctree tree;std::array<int,7> counts{};
  for(const auto& r:sa::oracle::ReadFixture(argv[1])){
   std::size_t next=0;const auto u=[&](){return r.U32(next++);};const auto i=[&](){return r.I32(next++);};const auto f=[&](){return r.F32(next++);};
   const auto check=[&](std::int64_t x){report.Check(r,"value",r.At(next++),x);};
   const auto v=[&](){float x=f(),y=f(),z=f();return sa::Vector3{x,y,z};};
   const auto cv=[&](const sa::Vector3& p){check(std::bit_cast<U>(p.x));check(std::bit_cast<U>(p.y));check(std::bit_cast<U>(p.z));};
   if(r.tag=="B"){++counts[5];tree=sa::ColourOctree{};tree.InitPool(u());tree.Construct();continue;}
   if(r.tag=="A"){++counts[6];tree.includeAlpha=u()!=0;continue;}
   report.Case();
   if(r.tag=="K"){
    ++counts[0];const auto length=i();const auto key=u();std::array<std::uint8_t,64> bytes;
    for(auto& b:bytes){b=static_cast<std::uint8_t>(u());}
    check(sa::GetKey(bytes.data(),length));check(sa::AppendStringToKey(key,bytes.data()));
   }else if(r.tag=="Q"){
    ++counts[1];const sa::Quaternion q{f(),f(),f(),f()};sa::Matrix m;m.right=v();m.forward=v();m.up=v();m.position=v();
    sa::QuaternionGetMatrix(q,m);cv(m.right);cv(m.forward);cv(m.up);cv(m.position);
   }else if(r.tag=="M"){
    ++counts[2];const auto after=i();sa::MatrixLinkLists list;std::array<sa::MatrixListLinks,1> element;list.storage.elements=element;
    for(auto& l:list.sentinels){l.previous=i();l.next=i();}element[0].previous=i();element[0].next=i();
    const auto snapshot=[&](){for(const auto& l:list.sentinels){check(l.previous);check(l.next);}check(element[0].previous);check(element[0].next);};
    sa::InsertMatrixLink(list,after,6);snapshot();sa::RemoveMatrixLink(list,6);snapshot();
   }else if(r.tag=="E"){
    ++counts[3];auto head=i();std::array<sa::EntryInfoLinks,8> nodes;for(auto& n:nodes){n.previous=i();n.next=i();}
    std::array<std::uint8_t,8> flags;for(auto& flag:flags){flag=static_cast<std::uint8_t>(u());}std::int32_t cursor=7;std::vector<std::int32_t> released;
    sa::FlushEntryInfoList(head,nodes,[&](std::int32_t index){released.push_back(index);flags[index]|=0x80u;if(index<cursor){cursor=index;}});
    check(head);for(const auto& n:nodes){check(n.previous);check(n.next);}for(auto flag:flags){check(flag);}check(cursor);
    const auto size=u();report.Check(r,"release count",size,static_cast<std::int64_t>(released.size()));for(U n=0;n<size;++n){check(n<released.size()?released[n]:-1);}
   }else if(r.tag=="O"){
    ++counts[4];const auto op=u(),n=u();std::vector<std::int32_t> p;for(U k=0;k<n;++k){p.push_back(i());}
    std::int32_t result=-1;std::array<sa::OctreeColour,32> palette;palette.fill({0xCC,0xCC,0xCC,0xCC});
    if(op==0){tree.InitColours(p.at(0));}
    else if(op==1){result=tree.InsertBaseTree(static_cast<std::uint8_t>(p.at(0)),static_cast<std::uint8_t>(p.at(1)),static_cast<std::uint8_t>(p.at(2)));}
    else if(op==2){result=tree.InsertColour(static_cast<std::uint8_t>(p.at(0)),static_cast<std::uint8_t>(p.at(1)),static_cast<std::uint8_t>(p.at(2)));}
    else if(op==3){tree.includeAlpha=true;tree.ReduceBranches(p.at(0));}
    else if(op==4){tree.FillBasePalette(palette);}else{throw std::runtime_error("unknown octree action");}
    check(result);check(tree.coloursLeft);check(tree.includeAlpha);check(tree.level);check(tree.failed);check(tree.reducible);check(tree.number);check(tree.cursor);
    const auto node=[&](const sa::ColourOctreeNode& x){check(x.count);check(x.leaf);for(auto c:x.children){check(c);}check(x.red);check(x.green);check(x.blue);};
    node(tree.root);
    for(std::size_t k=0;k<tree.nodes.size();++k){check(tree.flags[k]);const auto initialized=u();report.Check(r,"initialized node",initialized,tree.initialized[k]);if(initialized){node(tree.nodes[k]);}}
    if(op==4){for(auto colour:palette){for(auto c:colour){check(c);}}}
   }else{report.Unknown(r);}
   report.Check(r,"record consumed",static_cast<std::int64_t>(r.values.size()),static_cast<std::int64_t>(next));
  }
  if(counts!=std::array<int,7>{384,256,128,64,278,12,2}){throw std::runtime_error("incomplete fixture");}
  return report.Finish();
 }catch(const std::exception& e){std::fprintf(stderr,"core_utilities: %s\n",e.what());return 1;}
}
