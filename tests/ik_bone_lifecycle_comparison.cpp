#include "IkChain.h"
#include <array>
#include <bit>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
float F(std::uint32_t bits) { return std::bit_cast<float>(bits); }
std::uint32_t B(float value) { return std::bit_cast<std::uint32_t>(value); }
void ReadFloat(std::istream& in, float& f) { std::uint32_t value{}; in >> value; f = F(value); }
void ReadVector(std::istream& in, sa::Vector3& v) { ReadFloat(in,v.x); ReadFloat(in,v.y); ReadFloat(in,v.z); }
void ReadNode(std::istream& in, sa::IkBoneNode& n) {
    in >> n.previous >> n.next >> n.tag >> n.frame;
    ReadFloat(in,n.orientation.x); ReadFloat(in,n.orientation.y); ReadFloat(in,n.orientation.z); ReadFloat(in,n.orientation.w);
    ReadVector(in,n.position);
    in >> n.parent >> n.childHead >> n.childTail >> n.childCount;
    ReadVector(in,n.world.right); ReadVector(in,n.world.up); ReadVector(in,n.world.at); ReadVector(in,n.world.pos);
    in >> n.world.flags;
    ReadVector(in,n.limitMin); ReadVector(in,n.limitMax); ReadFloat(in,n.speed);
}
std::vector<std::int64_t> Values(const sa::IkBoneNode& n) {
    return {n.previous,n.next,n.tag,n.frame,B(n.orientation.x),B(n.orientation.y),B(n.orientation.z),B(n.orientation.w),
        B(n.position.x),B(n.position.y),B(n.position.z),n.parent,n.childHead,n.childTail,n.childCount,
        B(n.world.right.x),B(n.world.right.y),B(n.world.right.z),B(n.world.up.x),B(n.world.up.y),B(n.world.up.z),
        B(n.world.at.x),B(n.world.at.y),B(n.world.at.z),B(n.world.pos.x),B(n.world.pos.y),B(n.world.pos.z),n.world.flags,
        B(n.limitMin.x),B(n.limitMin.y),B(n.limitMin.z),B(n.limitMax.x),B(n.limitMax.y),B(n.limitMax.z),B(n.speed)};
}
}
int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        std::ifstream input(argv[1]);
        if (!input) { throw std::runtime_error("Missing bone lifecycle fixture"); }
        unsigned cases{};
        std::int32_t op{},index{},arg{};
        std::uint32_t a{},b{};
        while (input >> op >> index >> arg >> a >> b) {
            ++cases;
            sa::Quaternion rotation;
            sa::Vector3 translation;
            ReadFloat(input,rotation.x); ReadFloat(input,rotation.y); ReadFloat(input,rotation.z); ReadFloat(input,rotation.w);
            ReadVector(input,translation);
            std::array<sa::IkBoneInfo,32> infos;
            for (auto& info : infos) {
                input >> info.tag >> info.parent;
                ReadVector(input,info.pose);
                ReadFloat(input,info.minX); ReadFloat(input,info.maxX); ReadFloat(input,info.minY);
                ReadFloat(input,info.maxY); ReadFloat(input,info.minZ); ReadFloat(input,info.maxZ);
            }
            std::array<sa::IkBoneNode,8> nodes;
            for (auto& node : nodes) { ReadNode(input,node); }
            auto& n = nodes.at(index);
            std::array<float,2> outputs{F(0xdeadbeef),F(0x12345678)};
            std::int64_t result = -2;
            switch (op) {
            case 0: n.Construct(); result = index; break;
            case 1: n.Destroy(); break;
            case 2: sa::IkBoneAddChild(nodes,index,arg); break;
            case 3: n.GetLimits(arg,outputs[0],outputs[a ? 0 : 1]); break;
            case 4: n.SetLimits(arg,F(a),F(b)); break;
            case 5: result = B(n.GetSpeed()); break;
            case 6: n.SetSpeed(F(a)); break;
            case 7: result = sa::IkBoneIdFromTag(infos,arg); break;
            case 8: n.ClampLimitsDefault(infos,(arg&1)!=0,(arg&2)!=0,(arg&4)!=0,a!=0); break;
            case 9: n.ClampLimitsCurrent((arg&1)!=0,(arg&2)!=0,(arg&4)!=0,a!=0); break;
            case 10: result = n.Init(arg,static_cast<std::int32_t>(a),rotation,translation,infos); break;
            default: throw std::runtime_error("Unknown bone operation");
            }
            std::int64_t expected{};
            input >> expected;
            bool matches = result == expected;
            for (const auto output : outputs) { input >> expected; matches &= B(output) == expected; }
            for (const auto& node : nodes) {
                for (const auto value : Values(node)) { input >> expected; matches &= value == expected; }
            }
            if (!input || !matches) {
                std::cerr << "Bone mismatch case " << cases << " op " << op << " result " << result << '\n';
                return 1;
            }
        }
        if (!input.eof() || cases < 1000) { throw std::runtime_error("Incomplete bone fixture"); }
        std::cout << cases << " cases, eight complete node states and limit/speed outputs, 0 mismatches\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
