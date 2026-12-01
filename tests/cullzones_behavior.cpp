#include "CullZones.h"

#include "Weather.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

// Expectations follow the identified gta_sa.exe 1.0 US, including differences from gta-reversed.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

void Add(sa::CullZones& zones, std::uint16_t flags, sa::Vector3 center = {}) {
    zones.AddCullZone(center, 5, 0, -5, 0, 5, 5, flags);
}

void Geometry() {
    sa::CullZoneDefinition zone;
    zone.Init({1.25f,-1.25f,999}, 2.9f,0, -3.9f, 0,2.9f, 4.9f);
    Check(zone.cornerX == -1 && zone.cornerY == -4, "corner truncates after both subtractions");
    Check(zone.vector1X == 5 && zone.vector2Y == 5, "half edges double before truncation");
    Check(zone.minimumZ == -3 && zone.maximumZ == 4, "vertical limits truncate toward zero");
    Check(zone.IsPointWithin({-1,-4,0}) && zone.IsPointWithin({4,1,0}), "XY boundaries are inclusive");
    Check(!zone.IsPointWithin({-1.001f,-4,0}) && !zone.IsPointWithin({4.001f,1,0}), "outside XY is rejected");
    Check(!zone.IsPointWithin({0,0,-3}) && !zone.IsPointWithin({0,0,4}), "Z boundaries are exclusive");
    Check(zone.IsPointWithin({0,0,std::nextafter(-3.f,0.f)})
        && zone.IsPointWithin({0,0,std::nextafter(4.f,0.f)}), "inside Z neighbours are included");
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    Check(!zone.IsPointWithin({nan,0,0}) && !zone.IsPointWithin({0,nan,0})
        && !zone.IsPointWithin({0,0,nan}), "ordered x87 comparisons reject NaNs");
    zone.Init({}, 2,2, -1, -2,2, 1);
    Check(zone.IsPointWithin({0,0,0}) && zone.IsPointWithin({0,4,0})
        && !zone.IsPointWithin({3,3,0}), "rotated zone uses edge projections, not its AABB");
    zone.Init({}, 0,0, -1, 0,0, 1);
    Check(zone.IsPointWithin({10000,-10000,0}), "zero edges impose no XY restriction");
    zone.Init({40000,-40000,0}, 0,0, -1, 0,0, 1);
    Check(zone.cornerX == -25536 && zone.cornerY == 25536, "_ftol2 stores the low signed word");
    zone.Init({4096.5f,51,0}, 4096.5f,1, -1, 0,50, 1);
    Check(!zone.IsPointWithin({8193,4,0}), "FILD projection limit stays exact beyond 2^24");
    zone.vector1X = -32768;
    zone.vector1Y = -32768;
    Check(!zone.IsPointWithin({0,0,0}), "IMUL/ADD length overflow is signed 32-bit");
}

void AttributesAndTunnels() {
    sa::CullZones zones;
    Add(zones, sa::kCullNone);
    Check(zones.AttributeZones().empty(), "zero flags do not register a general zone");
    Add(zones, sa::kCullNoRain | sa::kCullCameraTunnel | sa::kCullTunnel | sa::kCullTunnelTransition);
    Check(zones.AttributeZones().size() == 1 && zones.TunnelZones().size() == 1, "tunnel flags create both lists");
    Check(zones.FindAttributesForCoors({}) == (sa::kCullNoRain | sa::kCullCameraTunnel),
        "general list strips only 0x880, preserving camera tunnel 0x2000");
    Check(zones.FindTunnelAttributesForCoors({}) == 0x2888, "tunnel list retains all original flags");
    Add(zones, sa::kCullNoPolice | sa::kCullUnknown20);
    Check(zones.FindAttributesForCoors({}) == 0x2038, "overlapping zones OR their attributes including unknown bits");
    Add(zones, sa::kCullFewerCars);
    Check(zones.FindAttributesForCoors({}) == -24520, "MOVSX preserves signed high bits in query result");
    zones.AddTunnelAttributeZone({}, 5,0,-5,0,5,5, sa::kCullFewerCars);
    Check(zones.FindTunnelAttributesForCoors({}) == -22392, "tunnel query also sign extends zone flags");
    Check(zones.FindAttributesForCoors({100,100,0}) == 0, "no matching zone returns zero");
    sa::CullZones onlyTunnel;
    Add(onlyTunnel, sa::kCullTunnel | sa::kCullTunnelTransition);
    Check(onlyTunnel.AttributeZones().empty() && onlyTunnel.TunnelZones().size() == 1,
        "pure tunnel flags create no general zone");
    sa::CullZoneInputs in;
    in.frameCounter = 2;
    onlyTunnel.Update(in);
    Check(!onlyTunnel.CameraTunnelZone(), "0x800 alone is not the weather camera tunnel flag");
}

void MirrorAndStairs() {
    sa::CullZones zones;
    zones.AddMirrorAttributeZone({},5,0,-5,0,5,5,0x123,7.25f,1,-0.125f,2);
    zones.AddMirrorAttributeZone({},5,0,-5,0,5,5,2,99,0,1,0);
    const auto* mirror = zones.FindMirrorAttributesForCoors({});
    Check(mirror == &zones.MirrorZones()[0], "first overlapping mirror wins");
    Check(mirror && mirror->flags == 0x23 && mirror->mirrorV == 7.25f
        && mirror->normalX == 100 && mirror->normalY == -12 && mirror->normalZ == -56,
        "mirror normal times 100 truncates and stores signed bytes; flags use low byte");
    Check(zones.FindMirrorAttributesForCoors({100,0,0}) == nullptr, "mirror query can miss");
    Add(zones, sa::kCullNoRain);
    Add(zones, sa::kCullStairs | sa::kCullFirstPerson);
    Add(zones, sa::kCullStairs | sa::kCullNoPolice);
    Check(zones.FindZoneWithStairsAttributeForPlayer({}) == &zones.AttributeZones()[1], "stairs query finds first stairs zone");
    Check(zones.FindZoneWithStairsAttributeForPlayer({100,0,0}) == nullptr, "stairs uses supplied live player position");
}

void FrameCadenceAndHelpers() {
    sa::CullZones zones;
    constexpr std::uint16_t playerFlags = 1|2|4|8|16|32|64|256|1024|4096|16384|32768;
    Add(zones, playerFlags);
    Add(zones, sa::kCullInRoomForAudio | sa::kCullCameraTunnel, {100,0,0});
    sa::CullZoneInputs in;
    in.cameraPosition = {100,0,0};
    for (std::uint32_t frame = 0; frame < 8; ++frame) {
        in.frameCounter = frame;
        const auto event = zones.Update(in);
        Check(zones.State().currentFlagsCamera == (frame >= 2 ? 0x2200 : 0), "camera updates only on frame modulo 8 == 2");
        Check(zones.State().currentFlagsPlayer == (frame >= 6 ? -10881 : 0), "player updates only on frame modulo 8 == 6");
        Check(event.setWantedLevel5NoDrop == (frame == 6), "military request is emitted on the player update");
    }
    Check(zones.CamCloseInForPlayer() && zones.CamStairsForPlayer() && zones.Cam1stPersonForPlayer()
        && zones.PlayerNoRain() && zones.NoPolice() && zones.PoliceAbandonCars() && zones.FewerCars()
        && zones.FewerPeds() && zones.DoINeedToLoadCollision() && zones.DoExtraAirResistanceForPlayer(),
        "player helpers read the right cached bits");
    Check(zones.InRoomForAudio() && zones.CameraTunnelZone() && !zones.CamNoRain(), "camera helpers do not read player flags");
    in.playerAlive = false;
    in.frameCounter = 14;
    Check(!zones.Update(in).setWantedLevel5NoDrop, "dead players do not get military wanted requests");
    in.playerAlive = true;
    zones.SetMilitaryZonesDisabled(true);
    Check(!zones.Update(in).setWantedLevel5NoDrop && (zones.State().currentFlagsPlayer & sa::kCullMilitaryZone),
        "disabled military switch suppresses the side effect, not its flag");
    zones.SetMilitaryZonesDisabled(false);
    in.cameraPosition = in.playerPosition = {1000,0,0};
    in.frameCounter = 0xFFFFFFFAu;
    zones.Update(in);
    Check(zones.State().currentFlagsCamera == 0 && zones.State().currentFlagsPlayer != 0, "camera cadence works across uint32 wrap");
    in.frameCounter = 0xFFFFFFFEu;
    zones.Update(in);
    Check(zones.State().currentFlagsPlayer == 0 && !zones.PlayerNoRain() && !zones.CamCloseInForPlayer()
        && !zones.CamStairsForPlayer() && !zones.Cam1stPersonForPlayer() && !zones.NoPolice()
        && !zones.PoliceAbandonCars() && !zones.FewerCars() && !zones.FewerPeds() && !zones.InRoomForAudio()
        && !zones.DoINeedToLoadCollision() && !zones.DoExtraAirResistanceForPlayer() && !zones.CameraTunnelZone(),
        "leaving zones clears helpers on the scheduled frame");
}

void InitSemantics() {
    sa::CullZones zones;
    Add(zones, sa::kCullNoRain | sa::kCullTunnel);
    zones.AddMirrorAttributeZone({},5,0,-5,0,5,5,1,0,1,0,0);
    zones.SetMilitaryZonesDisabled(true);
    zones.Update({2});
    zones.Update({6});
    zones.Init();
    Check(zones.AttributeZones().empty() && zones.FindAttributesForCoors({}) == 0,
        "Init ignores old general array entries after resetting the count");
    Check(zones.TunnelZones().size() == 1 && zones.MirrorZones().size() == 1,
        "Init retains tunnel and mirror counts");
    Check(zones.FindTunnelAttributesForCoors({}) == (sa::kCullTunnel|sa::kCullNoRain)
        && zones.FindMirrorAttributesForCoors({}) != nullptr, "retained zone contents remain queryable");
    Check(zones.State().currentFlagsCamera == 0 && zones.State().currentFlagsPlayer == 0
        && zones.State().militaryZonesDisabled, "Init clears flags and retains military toggle");
    Add(zones, sa::kCullNoPolice, {100,0,0});
    Check(zones.FindAttributesForCoors({}) == 0 && zones.FindAttributesForCoors({100,0,0}) == sa::kCullNoPolice,
        "old slots beyond the new count are never scanned");
}

void IndividualAttributeHelpers() {
    struct Expected {
        std::uint16_t bit;
        bool (sa::CullZones::*helper)() const;
        bool camera;
    };
    constexpr std::array expected{
        Expected{0x0001, &sa::CullZones::CamCloseInForPlayer, false},
        Expected{0x0002, &sa::CullZones::CamStairsForPlayer, false},
        Expected{0x0004, &sa::CullZones::Cam1stPersonForPlayer, false},
        Expected{0x0008, &sa::CullZones::PlayerNoRain, false},
        Expected{0x0010, &sa::CullZones::NoPolice, false},
        Expected{0x0040, &sa::CullZones::DoINeedToLoadCollision, false},
        Expected{0x0100, &sa::CullZones::PoliceAbandonCars, false},
        Expected{0x0200, &sa::CullZones::InRoomForAudio, true},
        Expected{0x0400, &sa::CullZones::FewerPeds, false},
        Expected{0x2000, &sa::CullZones::CameraTunnelZone, true},
        Expected{0x4000, &sa::CullZones::DoExtraAirResistanceForPlayer, false},
        Expected{0x8000, &sa::CullZones::FewerCars, false},
        Expected{0x0008, &sa::CullZones::CamNoRain, true}
    };
    for (int bit = 0; bit < 16; ++bit) {
        for (const bool camera : {false, true}) {
            sa::CullZones zones;
            const auto flags = static_cast<std::uint16_t>(1u << bit);
            Add(zones, flags);
            sa::CullZoneInputs in;
            in.cameraPosition = camera ? sa::Vector3{} : sa::Vector3{100,0,0};
            in.playerPosition = camera ? sa::Vector3{100,0,0} : sa::Vector3{};
            in.frameCounter = 2;
            zones.Update(in);
            in.frameCounter = 6;
            zones.Update(in);
            for (const auto& entry : expected) {
                Check((zones.*entry.helper)() == (entry.bit == flags && entry.camera == camera),
                    "individual attribute helper uses exactly its bit and camera/player source");
            }
        }
    }
}

void Parser() {
    sa::CullZones zones;
    std::string error;
    const std::string text = "# all unrelated sections are ignored\r\ninst\nnot an instance\nend\n"
        "  cull suffix\n\t0, 0, 999, 5, 0, -5, 0, 5, 5, 10376, 65535 # flags2 ignored\n"
        "0 0 0 5 0 -5 0 5 5 291 1 -0.125 2 7.25 extra\nend suffix\n";
    Check(zones.LoadIpl(text, &error) && error.empty(), "IPL handles comments, commas, controls and section prefixes");
    Check(zones.AttributeZones().size() == 1 && zones.TunnelZones().size() == 1 && zones.MirrorZones().size() == 1,
        "11 assignments register attributes; 14 assignments register a mirror only");
    Check(zones.FindAttributesForCoors({}) == 0x2008 && zones.FindTunnelAttributesForCoors({}) == 0x2888,
        "parser ignores center Z and flags2 and splits tunnel flags");
    const auto& mirror = zones.MirrorZones()[0];
    Check(mirror.flags == 0x23 && mirror.mirrorV == 7.25f && mirror.normalX == 100 && mirror.normalY == -12,
        "parser maps mirror normal and plane fields in executable order");
    Check(zones.LoadIpl("cull\n100 0 0 5 0 -5 0 5 5 -32768 0\n"), "EOF inside cull is accepted and files append");
    Check(zones.FindAttributesForCoors({100,0,0}) == -32768, "signed textual flags keep low 16 bits");
    const auto count = zones.AttributeZones().size();
    Check(!zones.LoadIpl("cull\n0 0 0 1 0 -1 0 1 1 8 0\nbad\n", &error)
        && !error.empty() && zones.AttributeZones().size() == count, "malformed files are rejected transactionally");
    Check(!zones.LoadIpl("cull\nnan 0 0 1 0 -1 0 1 1 8 0\n", &error), "non-finite file coordinates are rejected");
    sa::CullZones fallback;
    Check(fallback.LoadIpl("cull\n0 0 0 5 0 -5 0 5 5 8 0 1 2\nend\n")
        && fallback.AttributeZones().size() == 1 && fallback.MirrorZones().empty(),
        "13 mirror assignments fall back to the 11-field attribute form");
    Check(fallback.LoadIpl("CULL\nbad\nEND\n") && fallback.AttributeZones().size() == 1,
        "IPL section names are case sensitive");
    const std::string nulLine{"cull\0ignored\n", 13};
    Check(fallback.LoadIpl(nulLine + "0 0 0 5 0 -5 0 5 5 16 0\nend\n")
        && fallback.FindAttributesForCoors({}) == 24, "LoadLine consumes but ignores text after embedded NUL");
    const auto fallbackCount = fallback.AttributeZones().size();
    Check(!fallback.LoadIpl("cull\n" + std::string(511, ' ') + "bad\n", &error)
        && error.find("line 3") != std::string::npos && fallback.AttributeZones().size() == fallbackCount,
        "512-byte fgets buffer splits long physical lines into separate records");
    sa::CullZones path;
    Check(path.LoadIpl("path\nend\ncull\n0 0 0 5 0 -5 0 5 5 8 0\nend\n")
        && path.AttributeZones().size() == 1, "empty path section does not stop LoadScene");
    Check(path.LoadIpl("path\n0 0 0\nend\ncull\nbad\n") && path.AttributeZones().size() == 1,
        "LoadScene stops after a path data record");
}

void WeatherConnection() {
    sa::CullZones zones;
    Add(zones, sa::kCullNoRain | sa::kCullCameraTunnel);
    zones.Update({2});
    zones.Update({6});
    sa::WeatherInputs weather;
    weather.camNoRain = zones.CamNoRain();
    weather.playerNoRain = zones.PlayerNoRain();
    weather.cameraTunnelZone = zones.CameraTunnelZone();
    Check(weather.camNoRain && weather.playerNoRain && weather.cameraTunnelZone,
        "WeatherInputs can consume all three independent zone signals");
}

}

int main() {
    Geometry();
    AttributesAndTunnels();
    MirrorAndStairs();
    FrameCadenceAndHelpers();
    InitSemantics();
    IndividualAttributeHelpers();
    Parser();
    WeatherConnection();
    if (failures) {
        return 1;
    }
    std::cout << "Cull-zone executable-derived behavior checks passed.\n";
}
