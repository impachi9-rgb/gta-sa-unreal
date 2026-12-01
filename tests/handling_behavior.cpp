#include "HandlingData.h"

#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <type_traits>

namespace {

int failures{};
unsigned operation{};
void Check(bool ok, const char* message) {
    if (!ok && failures++ < 20) { std::cerr << operation << ": " << message << '\n'; }
}
std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path,std::ios::binary);
    Check(file.good(),"input opens");
    return {std::istreambuf_iterator<char>(file),{}};
}

std::string Car(std::string_view name = "LANDSTAL", std::string_view flags = "0") {
    return std::string(name)+" 1234 3456 1.5 .1 -.2 -.3 81 .72 .83 .54 5 163 35 17 R P "
        "6.5 .52 1 32 1.2 .13 3 .3 -.2 .48 .15 .25 .42 12345 12000001 "+std::string(flags)+" 2 3 4";
}

void Behavior() {
    sa::HandlingDataMgr m;
    std::string error;
    Check(m.LoadHandlingData(Car(),&error),"synthetic vehicle loads");
    const auto& h = m.Vehicles()[0];
    Check(h.mass == 1234 && h.turnMass == 3456 && h.centreOfMass.y == -.2f,"vehicle source fields");
    Check(h.massReciprocal == 1.f/1234 && h.buoyancyConstant == (1234*.8f)/81,"mass and buoyancy conversion");
    Check(h.transmission.engineAcceleration == ((35.f/2.5f)*std::bit_cast<float>(0x39d1b717u))*.5f,
        "loader acceleration factor precedes unit and drive factors");
    Check(h.transmission.engineType == 'P' && h.transmission.handlingFlags == h.handlingFlags
        && h.abs == 1 && h.animGroup == 4,"categorical and copied handling fields");
    Check(m.HasFrontWheelDrive(0) == false && m.HasRearWheelDrive(0),"rear drive query");
    Check(h.HasModelFlag(0x2000000) && h.HasModelFlag(0x10000000),"all model flag bits survive");
    Check(m.FindExactWord("LANDSTAL_extra") == 0 && m.GetHandlingId("LANDSTAL_extra") == 210,
        "prefix loader lookup differs from fixed-width GetHandlingId");
    Check(m.FindExactWord("missing") == 210 && m.GetHandlingId("missing") == 210,"exe returns entry count on miss");
    const std::array<std::string_view,3> names{"AB","ABC","ZZ"};
    Check(m.FindExactWord("ABCD",names) == 0,"prefix lookup keeps first table match");
    Check(m.GetBoatPointer(0) == &m.Boats()[0] && m.GetFlyingPointer(0) == &m.Flying()[0]
        && m.GetBikeHandlingPointer(162) == &m.Bikes()[0],"special handling pointer ranges and fallback");
    Check(!m.GetVehiclePointer(210) && !m.GetBikeHandlingPointer(999),"unsafe native indexes rejected");
    Check(m.LoadHandlingData(Car("RCBANDIT")),"RC handling loads");
    const auto& rc = m.Vehicles()[38].transmission;
    Check(rc.maxVelocity == 163.f*std::bit_cast<float>(0x3bb60b6au)
        && rc.maxFlatVelocity == rc.maxVelocity && rc.maxReverseVelocity == -rc.maxVelocity,
        "RC uses requested speed rather than drag-limited speed");
    Check(m.LoadHandlingData(Car("BRAVURA","1000000")),"max speed flag record loads");
    Check(m.Vehicles()[1].transmission.maxFlatVelocity
        == (163.f*std::bit_cast<float>(0x3bb60b6au))*std::bit_cast<float>(0x3f555555u),
        "max speed flag uses requested speed and exact reciprocal constant");
    Check(m.LoadHandlingData("! BIKE .2 .3 .4 .5 45 30 .6 .7 .8 -.1 35 -20 .9 1.1 1.2\n"),"bike record loads");
    Check(std::abs(m.Bikes()[0].maxLean-std::sin(45.f*std::bit_cast<float>(0x3c8efa35u))) < 1e-7f,
        "bike max lean converted to sine");
    Check(m.Bikes()[0].desiredLean == .6f && m.Bikes()[0].fullAnimationLean
        == 30.f*std::bit_cast<float>(0x3c8efa35u),"only four bike angle fields convert");
    Check(m.LoadHandlingData("$ RCRAIDER 1 2 3 4 5 6 7 8 9 10 11 12 13 14s 15 16 17 18 19 20 21\n"),
        "flying atof prefix accepts trailing s without discarding next token");
    Check(m.Flying()[23].windMultiplier == 14 && m.Flying()[23].moveResistance == 15,"flying fields remain in file units");
    Check(m.LoadHandlingData("% PREDATOR 1 2 3 4 5 6 7 8 9 10 11 12 13 14\n"),"boat record loads");
    Check(m.Boats()[0].lookBehindCameraHeight == 14 && m.Boats()[0].moveResistance.x == 8,"boat field order");
    std::string animation = "^ 2 1 3";
    for (unsigned i = 0; i < 18; ++i) { animation += i == 4 ? " -2" : " 0"; }
    animation += " 1 2 3 4 5 6 7 8 9 10 11 12 13 65";
    Check(m.LoadHandlingData(animation),"animation group loads");
    const auto& a = m.AnimationGroups()[2];
    Check(a.firstGroup == 89 && a.secondGroup == 91 && a.animationFlags == 16 && a.specialFlags == 65,
        "animation base, boolean flags and special flags");
    Check(a.startTiming[2] == 10 && a.endTiming[2] == 11 && a.generalTiming[4] == 5,"animation paired timings");
    auto absRecord = Car();
    absRecord.replace(absRecord.find("6.5 .52 1 32"),12,"6.5 .52 256 32");
    Check(m.LoadHandlingData(absRecord) && m.Vehicles()[0].abs == 1,"ABS tests full integer before byte storage");
    auto invalid = m.Vehicles()[0]; invalid.mass = 0;
    Check(!m.ConvertDataToGameUnits(invalid),"zero mass rejected before conversion");
    const auto mass = m.Vehicles()[0].mass;
    Check(!m.LoadHandlingData(Car()+"\nnot_a_vehicle") && m.Vehicles()[0].mass == mass,"transactional malformed load");
    Check(!m.LoadHandlingData("! NO_BIKE 1") && !m.LoadHandlingData("$ LANDSTAL 1"),"special ranges validated");
    Check(m.LoadHandlingData(std::string_view{";the end\0\ninvalid",17}) && m.LoadedVehicles().count() == 3,"end sentinel stops parsing");
    sa::Transmission t;
    t.numberOfGears = 3; t.maxVelocity = 1.1f; t.maxReverseVelocity = -.23f;
    Check(t.InitGearRatios() && t.gears[0].maxVelocity == -.23f && t.gears[0].changeUpVelocity == -.01f
        && t.gears[1].changeDownVelocity == -.01f && t.gears[3].changeUpVelocity == 1.1f,"gear thresholds");
    t.numberOfGears = 6;
    Check(!t.InitGearRatios(),"six forward gears would overflow the six-slot native array");
}

bool FloatWord(char kind, unsigned word) {
    if (kind == 'V' || kind == 'W') {
        return word != 0 && word != 8 && word != 29 && word != 30 && word != 39
            && word != 51 && word != 52 && word != 54 && word != 55;
    }
    if (kind == 'A') { return word >= 3; }
    if (kind == 'G') { return word != 18 && word != 19; }
    return word != 0;
}

template<class T> void Compare(std::istream& input, const T& value, char kind) {
    static_assert(std::is_trivially_copyable_v<T>);
    const auto words = std::bit_cast<std::array<std::uint32_t,sizeof(T)/4>>(value);
    for (unsigned i = 0; i < words.size(); ++i) {
        std::uint32_t expected{}; input >> expected;
        bool same = words[i] == expected;
        if (!same && FloatWord(kind,i) && (kind == 'B' || kind == 'U' || kind == 'C')) {
            same = std::abs(std::bit_cast<float>(words[i])-std::bit_cast<float>(expected)) <= (kind == 'U' ? 4e-6f : 1.2e-7f);
        }
        if (!same && failures < 20) {
            std::cerr << kind << " word " << i << " " << words[i] << " != " << expected
                << " (" << std::bit_cast<float>(words[i]) << " != " << std::bit_cast<float>(expected) << ") ";
        }
        Check(same,"exe handling field");
    }
}

void Comparison(const char* fixture, const char* data) {
    static_assert(sizeof(sa::VehicleHandling) == 224 && sizeof(sa::Transmission) == 104);
    static_assert(sizeof(sa::BikeHandling) == 64 && sizeof(sa::FlyingHandling) == 88);
    static_assert(sizeof(sa::BoatHandling) == 60 && sizeof(sa::VehicleAnimationGroup) == 148);
    sa::HandlingDataMgr m;
    std::string error;
    if (!m.LoadHandlingData(Read(std::filesystem::path(data)/"handling.cfg"),&error)) {
        Check(false,"local handling file loads"); std::cerr << error << '\n'; return;
    }
    std::ifstream input(fixture);
    char kind{};
    bool parsed = true;
    while (input >> kind) {
        ++operation;
        if (kind == 'D') {
            std::array<std::uint32_t,56> words{};
            for (auto& word : words) { input >> word; }
            auto h = std::bit_cast<sa::VehicleHandling>(words);
            Check(m.ConvertDataToGameUnits(h),"synthetic unit conversion completes"); Compare(input,h,kind);
        } else if (kind == 'L') {
            std::string line; std::getline(input,line);
            Check(m.LoadHandlingData(line),"exe synthetic handling record loads");
        } else if (kind == 'N') {
            std::string name; int id{},prefix{}; input >> name >> id >> prefix;
            Check(m.GetHandlingId(name) == id && m.FindExactWord(name) == prefix,"exe handling name lookup");
        } else if (kind == 'C') {
            std::array<std::uint32_t,16> words{};
            for (auto& word : words) { input >> word; }
            auto b = std::bit_cast<sa::BikeHandling>(words);
            m.ConvertBikeDataToGameUnits(b);
            Compare(input,b,kind);
        } else if (kind == 'G') {
            unsigned count{},speed{},reverse{}; input >> count >> speed >> reverse;
            sa::Transmission t;
            t.numberOfGears = static_cast<std::uint8_t>(count);
            t.maxVelocity = std::bit_cast<float>(speed); t.maxReverseVelocity = std::bit_cast<float>(reverse);
            Check(t.InitGearRatios(),"oracle transmission initializes"); Compare(input,t,kind);
        } else {
            unsigned i{}; input >> i;
            if (kind == 'V') { Compare(input,m.Vehicles().at(i),kind); }
            else if (kind == 'B') { Compare(input,m.Bikes().at(i),kind); }
            else if (kind == 'F') { Compare(input,m.Flying().at(i),kind); }
            else if (kind == 'O') { Compare(input,m.Boats().at(i),kind); }
            else if (kind == 'A') { Compare(input,m.AnimationGroups().at(i),kind); }
            else if (kind == 'W') { auto h = m.Vehicles().at(i); m.ConvertDataToWorldUnits(h); Compare(input,h,kind); }
            else if (kind == 'U') { auto b = m.Bikes().at(i); m.ConvertBikeDataToWorldUnits(b); Compare(input,b,kind); }
            else { Check(false,"unknown oracle operation"); }
        }
        if (input.fail()) { parsed = false; break; }
    }
    Check(parsed && input.eof() && operation > 800,"handling oracle fully consumed");
    std::cout << operation << " executable handling operations.\n";
}

}

int main(int argc, char** argv) {
    if (argc == 3) { Comparison(argv[1],argv[2]); } else { Behavior(); }
    return failures ? 1 : 0;
}
