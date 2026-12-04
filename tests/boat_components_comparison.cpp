#include "BoatComponents.h"
#include "OracleFixture.h"
#include <array>
#include <bit>
#include <exception>
#include <vector>

namespace {
using U = std::uint32_t;
class Backend : public sa::boat::Services {
public:
    std::array<U,12> supplied{};
    sa::boat::Position position{};
    std::vector<std::int64_t> events;
    void FillFrameArray(U clump, std::array<U,12>& nodes) override {
        events.push_back(clump);
        events.insert(events.end(),nodes.begin(),nodes.end());
        nodes = supplied;
    }
    sa::boat::Position FrameWorldPosition(U frame) override { events.push_back(frame); return position; }
    void KillEffect(U effect) override { events.insert(events.end(),{1,effect}); }
    void TerminateAudio() override { events.insert(events.end(),{2,1}); }
    void FormatHandling(bool thrust, double value) override {
        const auto bits = std::bit_cast<std::uint64_t>(value);
        events.insert(events.end(),{thrust,static_cast<U>(bits),static_cast<U>(bits>>32)});
    }
};
}
int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        sa::oracle::Mismatches report("boat_components");
        std::array<int,8> counts{};
        for (const auto& r : sa::oracle::ReadFixture(argv[1])) {
            report.Case();
            sa::boat::Components boat;
            Backend backend;
            const auto trace = [&](std::size_t offset) {
                report.Check(r,"trace size",static_cast<std::int64_t>(r.values.size()-offset),
                    static_cast<std::int64_t>(backend.events.size()));
                for (std::size_t i=0;i<backend.events.size();++i) { report.Check(r,"service event",r.At(offset+i),backend.events[i]); }
            };
            const auto nodes = [&](std::size_t offset) {
                for (std::size_t i=0;i<12;++i) { report.Check(r,"node",r.At(offset+i),boat.nodes[i]); }
            };
            if (r.tag == "A") {
                ++counts[0]; U selected=77;
                const auto returned=sa::boat::GetAtomicObject(17,static_cast<std::uint8_t>(r.U32(0)),selected);
                report.Check(r,"return identity",r.At(1),returned==17);
                report.Check(r,"selected object",r.At(2),selected==17);
                report.Check(r,"preserved selection",r.At(3),selected==77);
            } else if (r.tag == "D") {
                ++counts[1]; boat.engineFire=r.U32(0); boat.propellerEffects={r.U32(1),r.U32(2)};
                sa::boat::ReleaseResources(boat,backend);
                report.Check(r,"engine fire",r.At(3),boat.engineFire);
                for (std::size_t i=0;i<2;++i) { report.Check(r,"propeller",r.At(4+i),boat.propellerEffects[i]); }
                trace(6);
            } else if (r.tag == "S") {
                ++counts[2]; boat.clump=55;
                for (std::size_t i=0;i<12;++i) { boat.nodes[i]=r.U32(i); backend.supplied[i]=r.U32(12+i); }
                sa::boat::SetupModelNodes(boat,backend); nodes(24); trace(36);
            } else if (r.tag == "P") {
                ++counts[3];
                for (std::size_t i=0;i<12;++i) { boat.nodes[i]=r.U32(1+i); }
                backend.position={r.F32(13),r.F32(14),r.F32(15)};
                const auto position=sa::boat::ComponentWorldPosition(boat,r.I32(0),backend);
                report.Check(r,"world x",r.At(16),std::bit_cast<U>(position.x));
                report.Check(r,"world y",r.At(17),std::bit_cast<U>(position.y));
                report.Check(r,"world z",r.At(18),std::bit_cast<U>(position.z)); trace(19);
            } else if (r.tag == "B") {
                ++counts[4]; boat.clump=55; boat.handlingId=static_cast<std::uint8_t>(r.U32(5));
                for (std::size_t i=0;i<12;++i) { boat.nodes[i]=r.U32(6+i); backend.supplied[i]=r.U32(18+i); }
                const sa::boat::DebugInput input{r.U32(0)!=0,static_cast<std::uint16_t>(r.U32(1)),
                    static_cast<std::uint16_t>(r.U32(2)),static_cast<std::uint16_t>(r.U32(3)),static_cast<std::uint8_t>(r.U32(4))};
                sa::boat::DebugCode(boat,input,backend);
                report.Check(r,"handling selection",r.At(30),boat.handlingId); nodes(31); trace(43);
            } else if (r.tag == "M") {
                ++counts[5]; boat.currentField=static_cast<std::uint8_t>(r.U32(0));
                sa::boat::Handling handling{0,0,r.F32(2)};
                sa::boat::ModifyHandlingValue(boat,handling,r.U32(1)!=0);
                report.Check(r,"steering lock",r.At(3),std::bit_cast<U>(handling.steeringLock));
            } else if (r.tag == "F") {
                ++counts[6]; sa::boat::DisplayHandlingData({r.F32(0),r.F32(1),r.F32(2)},backend); trace(3);
            } else if (r.tag == "N") {
                ++counts[7];
                report.Check(r,"component present",r.At(1),sa::boat::IsComponentPresent(r.I32(0)));
                sa::boat::ProcessOpenDoor();
            } else { report.Unknown(r); }
        }
        if (counts!=std::array<int,8>{256,64,128,128,128,256,256,6}) { throw std::runtime_error("incomplete fixture"); }
        return report.Finish();
    } catch (const std::exception& e) { std::fprintf(stderr,"boat_components: %s\n",e.what()); return 1; }
}
