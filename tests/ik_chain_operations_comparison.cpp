#include "IkChain.h"
#include "BoneNodeManager.h"
#include "OracleFixture.h"
#include <array>
#include <utility>

namespace {
using Words = std::vector<std::int64_t>;
Words Node(const sa::IkBoneNode& node) {
    Words out{node.tag};
    for (const auto* v : {&node.limitMin, &node.limitMax})
        out.insert(out.end(), {sa::oracle::BitsOfFloat(v->x), sa::oracle::BitsOfFloat(v->y), sa::oracle::BitsOfFloat(v->z)});
    out.push_back(sa::oracle::BitsOfFloat(node.speed));
    return out;
}
Words Pool(const sa::BoneNodeManager& pool) {
    Words out{pool.first, pool.last, pool.available};
    for (const auto& link : pool.links) out.insert(out.end(), {link.previous, link.next});
    return out;
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        sa::oracle::Mismatches report("ik_chain_operations");
        std::array<bool, 3> coverage{};
        for (const auto& r : sa::oracle::ReadFixture(argv[1])) {
            report.Case();
            std::size_t cursor = 0;
            auto check = [&](const Words& values, const char* name) {
                for (auto actual : values) report.Check(r, name, r.At(cursor++), actual);
            };
            sa::IkChain chain;
            if (r.tag == "S") {
                coverage[0] = true;
                const auto n = r.U32(0);
                chain.priority = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(r.U32(5)));
                cursor = 16;
                for (std::size_t i = 0; i < n; ++i) {
                    sa::IkBoneNode node;
                    node.tag = r.I32(cursor++);
                    node.limitMin = {r.F32(cursor), r.F32(cursor + 1), r.F32(cursor + 2)}; cursor += 3;
                    node.limitMax = {r.F32(cursor), r.F32(cursor + 1), r.F32(cursor + 2)}; cursor += 3;
                    node.speed = r.F32(cursor++);
                    chain.bones.push_back(node);
                }
                chain.SetBlend(r.F32(6)); chain.SetOffsetBoneTag(r.I32(7));
                chain.SetOffsetPos({r.F32(8), r.F32(9), r.F32(10)});
                const auto* found = std::as_const(chain).GetBoneNodeFromTag(r.I32(1));
                const auto foundIndex = found ? static_cast<std::int64_t>(found - chain.bones.data()) : -1;
                float low = r.F32(14), high = r.F32(15);
                chain.GetLimits(r.I32(2), r.I32(3), low, r.At(4) ? low : high);
                const auto speed = chain.GetBoneSpeed(r.I32(2));
                chain.SetLimits(r.I32(2), r.I32(3), r.F32(11), r.F32(12));
                chain.SetBoneSpeed(r.I32(2), r.F32(13));
                check({chain.GetPriority(), foundIndex, sa::oracle::BitsOfFloat(low),
                    sa::oracle::BitsOfFloat(high), sa::oracle::BitsOfFloat(speed)}, "query");
                check({sa::oracle::BitsOfFloat(chain.blend), chain.offsetBone,
                    sa::oracle::BitsOfFloat(chain.offsetPosition.x), sa::oracle::BitsOfFloat(chain.offsetPosition.y),
                    sa::oracle::BitsOfFloat(chain.offsetPosition.z), std::bit_cast<std::uint8_t>(chain.priority)}, "chain");
                for (const auto& node : chain.bones) check(Node(node), "node");
            } else if (r.tag == "T") {
                coverage[1] = true;
                chain.bones.resize(1);
                chain.bones[0].world.pos = {r.F32(0), r.F32(1), r.F32(2)};
                chain.offsetWorld = {r.F32(3), r.F32(4), r.F32(5)};
                chain.blend = r.F32(6);
                chain.effectorPosition = {r.F32(10), r.F32(11), r.F32(12)};
                float distance = r.F32(9);
                const bool result = chain.IsAtTarget(r.F32(7), r.At(8) ? &distance : nullptr);
                cursor = 13;
                check({result, sa::oracle::BitsOfFloat(distance)}, "target");
            } else if (r.tag == "X") {
                coverage[2] = true;
                const auto n = r.U32(cursor++);
                Words indices;
                for (std::uint32_t i = 0; i < n; ++i) indices.push_back(r.At(cursor++));
                sa::BoneNodeManager bones;
                bones.first = r.I32(cursor++); bones.last = r.I32(cursor++); bones.available = r.I32(cursor++);
                for (auto& link : bones.links) { link.previous = r.I32(cursor++); link.next = r.I32(cursor++); }
                chain.bones.resize(n);
                Words trace;
                chain.Exit([&](std::int32_t index, sa::IkBoneNode&) {
                    const auto id = static_cast<std::int32_t>(indices.at(index));
                    trace.insert(trace.end(), {id, static_cast<std::int64_t>(chain.bones.size()), bones.available});
                    sa::ReturnBoneNode(bones, id);
                });
                check({chain.bones.empty()}, "released array"); check(Pool(bones), "bone pool");
                const auto expected = r.At(cursor++);
                if (expected < 0) throw std::runtime_error("negative trace size");
                report.Check(r, "trace size", expected, trace.size());
                for (std::int64_t i = 0; i < expected; ++i)
                    report.Check(r, "return order", r.At(cursor++),
                        static_cast<std::size_t>(i) < trace.size() ? trace[i] : -999);
            } else { report.Unknown(r); continue; }
            if (cursor != r.values.size()) throw std::runtime_error("unexpected fixture length");
        }
        for (bool seen : coverage) if (!seen) throw std::runtime_error("missing function coverage");
        return report.Finish();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ik_chain_operations: %s\n", e.what()); return 1;
    }
}
