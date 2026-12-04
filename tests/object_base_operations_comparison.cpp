// CObject base operations against gta_sa.exe 1.0 US, bit for bit.
// docs/notes/object-base-operations.ru.md. Generated from tools/new_oracle.py.
#include "ObjectBaseOperations.h"
#include "OracleFixture.h"
#include <array>
#include <bit>
#include <cstdio>
#include <exception>
#include <vector>

namespace {
std::array<std::uint32_t, 16> MatrixWords(const sa::MatrixPayload& m) {
    const auto& v = m.value;
    return {std::bit_cast<std::uint32_t>(v.right.x), std::bit_cast<std::uint32_t>(v.right.y),
        std::bit_cast<std::uint32_t>(v.right.z), m.metadata[0],
        std::bit_cast<std::uint32_t>(v.forward.x), std::bit_cast<std::uint32_t>(v.forward.y),
        std::bit_cast<std::uint32_t>(v.forward.z), m.metadata[1],
        std::bit_cast<std::uint32_t>(v.up.x), std::bit_cast<std::uint32_t>(v.up.y),
        std::bit_cast<std::uint32_t>(v.up.z), m.metadata[2],
        std::bit_cast<std::uint32_t>(v.position.x), std::bit_cast<std::uint32_t>(v.position.y),
        std::bit_cast<std::uint32_t>(v.position.z), m.metadata[3]};
}
}
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    try {
        sa::oracle::Mismatches report("object_base_operations");
        for (const auto& r : sa::oracle::ReadFixture(argv[1])) {
            report.Case();
            if (r.tag == "M") {
                sa::MatrixPayload m;
                m.value = {{r.F32(1), r.F32(2), r.F32(3)}, {r.F32(5), r.F32(6), r.F32(7)},
                    {r.F32(9), r.F32(10), r.F32(11)}, {r.F32(13), r.F32(14), r.F32(15)}};
                m.metadata = {r.U32(4), r.U32(8), r.U32(12), r.U32(16)};
                sa::SetObjectTrainCrossingMatrix(m, r.F32(0));
                const auto actual = MatrixWords(m);
                for (std::size_t i = 0; i < actual.size(); ++i) report.Check(r, "matrix word", r.At(17 + i), actual[i]);
                continue;
            }
            if (r.tag != "C") { report.Unknown(r); continue; }
            sa::ObjectBaseState object;
            object.handle = 0x2000000;
            object.createdBy = static_cast<std::uint8_t>(r.U32(0));
            object.flags = r.U32(1);
            object.physicalFlags = r.U32(2);
            object.parentModel = static_cast<std::int16_t>(r.I32(4));
            object.remapTexture = r.U32(5) ^ 0xFFFFFFFFu;
            for (std::size_t i = 0; i < 4; ++i) object.colours[i] = static_cast<std::uint8_t>(r.U32(11 + i));
            sa::ObjectRenderState renderer{0x12345678};
            sa::ObjectRopeState rope{0.25f, r.U32(9)};
            std::vector<std::int64_t> events;
            sa::ObjectBaseServices services;
            services.removePointLights = [&] { events.push_back(1); };
            services.setAmbient = [&] { events.push_back(2); };
            services.deactivateDirectional = [&] { events.push_back(3); };
            services.createRwObject = [&] { events.push_back(4); };
            services.registerDummy = [&](std::uint32_t dummy, std::uint32_t& slot) {
                report.Check(r, "live dummy slot", 1, &slot == &object.relatedDummy);
                events.insert(events.end(), {5, dummy, slot});
            };
            services.setVehicleColours = [&](std::int32_t model, const std::array<std::uint8_t, 4>& colours) {
                events.insert(events.end(), {6, model, renderer.remapTexture, colours[0], colours[1], colours[2], colours[3]});
            };
            services.renderEntity = [&] { events.push_back(7); };
            services.addModelReference = [&](std::int32_t model) {
                events.insert(events.end(), {8, model, object.parentModel});
            };
            services.addTextureReference = [&](std::int32_t txd) {
                events.insert(events.end(), {9, txd, object.remapTxd, object.remapTexture});
            };
            services.resolveRope = [&](std::uint32_t handle) -> sa::ObjectRopeState& {
                events.insert(events.end(), {10, handle});
                return rope;
            };
            const bool deletion = sa::CanDeleteObject(object.createdBy);
            const bool target = sa::CanTargetObject(object.flags);
            sa::RemoveObjectLighting(object, static_cast<std::uint8_t>(r.U32(3)), services);
            sa::CreateObjectRwObject(services);
            sa::SetObjectRelatedDummy(object, 0x2001000, services);
            sa::RenderObject(object, renderer, services);
            sa::ReferenceObjectModel(object, r.I32(6), services);
            sa::SetObjectRemapTexture(object, r.U32(5), r.I32(7), services);
            const float before = sa::GetObjectRopeHeight(object, services);
            sa::SetObjectRopeHeight(object, r.F32(8), services);
            const auto carried = sa::GetObjectCarriedWithRope(object, services);
            const std::array<std::int64_t, 10> output{deletion, target, object.relatedDummy, object.parentModel,
                object.remapTxd, object.remapTexture, renderer.remapTexture, sa::oracle::BitsOfFloat(before),
                sa::oracle::BitsOfFloat(rope.height), carried};
            for (std::size_t i = 0; i < output.size(); ++i) report.Check(r, "state/result", r.At(15 + i), output[i]);
            report.Check(r, "event count", r.At(25), static_cast<std::int64_t>(events.size()));
            for (std::size_t i = 0; i < events.size() && i < static_cast<std::size_t>(r.At(25)); ++i)
                report.Check(r, "event", r.At(26 + i), events[i]);
            report.Check(r, "unchanged flags", r.U32(1), object.flags);
            report.Check(r, "unchanged physical flags", r.U32(2), object.physicalFlags);
        }
        return report.Finish();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "object_base_operations_comparison: %s\n", error.what());
        return 1;
    }
}
