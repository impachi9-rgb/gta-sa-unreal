// CRadar::DrawBlips (0x588050) with its coordinate and entity blips against the executable's
// fixture from tools/prepare_radar_blips_oracle.py: every primitive (texture, vertices, colour),
// the map legend and the "you are here" blink. Without a fixture only the behaviour checks run.
#include "Radar.h"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {
int failures = 0;
float F(std::uint32_t bits) { return std::bit_cast<float>(bits); }
std::uint32_t B(float value) { return std::bit_cast<std::uint32_t>(value); }

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

struct Placed {
    sa::ui::Vec3 position;
    float heading{};
};

class World : public sa::ui::RadarWorld {
public:
    std::map<std::pair<int, std::int32_t>, Placed> entities;
    std::map<std::pair<std::uint32_t, std::uint32_t>, bool> zones;
    bool Entity(std::uint8_t type, std::int32_t handle, sa::ui::Vec3& position, float& heading) const override {
        const auto it = entities.find({type, handle});
        if (it == entities.end()) {
            return false;
        }
        position = it->second.position;
        heading = it->second.heading;
        return true;
    }
    bool ZoneUnlocked(float x, float y) const override {
        const auto it = zones.find({B(x), B(y)});
        return it != zones.end() && it->second;
    }
};

std::uint32_t Argb(sa::ui::Rgba c) {
    return static_cast<std::uint32_t>(c.a) << 24 | static_cast<std::uint32_t>(c.r) << 16 |
           static_cast<std::uint32_t>(c.g) << 8 | c.b;
}

void Behaviour() {
    using namespace sa::ui;
    Radar radar;
    radar.Initialise();
    // Handles: index | counter << 16; a cleared blip's handle no longer resolves.
    const std::int32_t blip = radar.SetCoordBlip(kBlipCoord, {10.0f, 20.0f, 0.0f}, 5, kBlipDisplayBoth);
    Check(blip == (2 << 16 | 0), "first coordinate blip handle");
    Check(radar.Traces()[0].colour == 8, "a coordinate blip starts as the destination colour");
    radar.ChangeBlipScale(blip, 3);
    Check(radar.Traces()[0].size == 3, "scale");
    radar.ClearBlip(blip);
    Check(radar.GetActualBlipArrayIndex(blip) == -1, "cleared handle");
    const std::int32_t again = radar.SetEntityBlip(kBlipChar, 77, 1, kBlipDisplayBoth);
    Check(again == (3 << 16 | 0), "reused trace gets a new counter");
    Check(radar.Traces()[0].colour == 7, "a char blip starts as a threat");
    const std::int32_t shortRange = radar.SetShortRangeCoordBlip(kBlipContactPoint, {}, 5, kBlipDisplayBlipOnly);
    Check(radar.Traces()[radar.GetActualBlipArrayIndex(shortRange)].ShortRange(), "short range");

    // The player's arrow shows in a car (bug 70) and is hidden in a plane.
    DrawList list;
    Screen screen{640, 448};
    RadarInputs in;
    in.inVehicle = true;
    radar.Initialise();
    radar.DrawBlips(list, screen, in);
    bool arrow = false;
    for (const Primitive& p : list.Primitives()) {
        arrow = arrow || p.texture == kRadarBlipFirst + kRadarSpriteCentre;
    }
    Check(arrow, "player arrow in a car");
    list.Clear();
    in.vehicleSubType = 4;
    in.vehicleModel = 593;
    radar.DrawBlips(list, screen, in);
    arrow = false;
    for (const Primitive& p : list.Primitives()) {
        arrow = arrow || p.texture == kRadarBlipFirst + kRadarSpriteCentre;
    }
    Check(!arrow, "no player arrow in a plane");
}
} // namespace

int main(int argc, char** argv) {
    Behaviour();
    if (argc < 2) {
        std::printf("%s\n", failures ? "FAILED" : "behaviour ok (no fixture)");
        return failures ? 1 : 0;
    }
    std::ifstream file(argv[1]);
    if (!file) {
        std::printf("FAIL: cannot open %s\n", argv[1]);
        return 1;
    }
    int cases = 0, primitives = 0, mismatchedCases = 0;
    std::string line;
    sa::ui::Radar radar;
    sa::ui::MapView map;
    sa::ui::RadarInputs in;
    sa::ui::Screen screen;
    World world;
    std::vector<std::string> expected;
    while (std::getline(file, line)) {
        std::istringstream s(line);
        std::string tag;
        s >> tag;
        if (tag == "case") {
            radar.Initialise();
            radar.ClearLegend();
            world = {};
            expected.clear();
            map = {};
            in = {};
            std::uint32_t drawingMap, showLoc, showContacts, showMission, showOther, range, ox, oy, sinBits, cosBits,
                orientation, cx, cy, cz, heading, topDown, hidden, inVehicle, normal, zoom, showAll, onMission,
                zones, pauseMs, timer, display;
            std::int32_t subType, model;
            s >> screen.width >> screen.height >> drawingMap >> showLoc >> showContacts >> showMission >> showOther >>
                range >> ox >> oy >> sinBits >> cosBits >> orientation >> cx >> cy >> cz >> heading >> topDown >>
                hidden >> inVehicle >> subType >> model >> normal >> zoom >> showAll >> onMission >> zones >> pauseMs >>
                timer >> display;
            map.drawingMap = drawingMap != 0;
            map.mapLoaded = false;
            map.showLocationsBlips = showLoc != 0;
            map.showContactsBlips = showContacts != 0;
            map.showMissionBlips = showMission != 0;
            map.showOtherBlips = showOther != 0;
            radar.SetMapView(&map);
            radar.SetWorld(&world);
            radar.SetOrigin({F(ox), F(oy)}, F(range));
            radar.SetCachedSinCos(F(sinBits), F(cosBits), F(orientation));
            radar.SetYouAreHereState(timer, display != 0);
            in.playerCentre = {F(cx), F(cy)};
            in.playerZ = F(cz);
            in.playerHeading = F(heading);
            in.cameraTopDown = topDown != 0;
            in.playerHidden = hidden != 0;
            in.inVehicle = inVehicle != 0;
            in.vehicleSubType = subType;
            in.vehicleModel = model;
            in.normalWorld = normal != 0;
            in.radarZoomValue = static_cast<std::uint8_t>(zoom);
            in.showBlipsOnAllLevels = showAll != 0;
            in.playerOnMission = onMission != 0;
            in.zonesRevealed = zones;
            in.timeInMsPauseMode = pauseMs;
        } else if (tag == "trace") {
            std::int32_t index, sprite;
            std::uint32_t colour, handle, x, y, z, size, flags, kind, exists, ex, ey, ez, eh, zone;
            s >> index >> colour >> handle >> x >> y >> z >> size >> sprite >> flags >> kind >> exists >> ex >> ey >>
                ez >> eh >> zone;
            sa::ui::RadarTrace& t = radar.Traces()[index];
            t.colour = colour;
            t.entityHandle = static_cast<std::int32_t>(handle);
            t.position = {F(x), F(y), F(z)};
            t.size = static_cast<std::uint16_t>(size);
            t.sprite = static_cast<std::int8_t>(sprite);
            t.flags = static_cast<std::uint8_t>(flags);
            t.kind = static_cast<std::uint8_t>(kind);
            if (exists) {
                world.entities[{t.Type(), t.entityHandle}] = {{F(ex), F(ey), F(ez)}, F(eh)};
            }
            world.zones[{x, y}] = zone != 0;
        } else if (tag == "prim") {
            std::string rest;
            std::getline(s, rest);
            expected.push_back(rest);
        } else if (tag == "legend") {
            sa::ui::DrawList list;
            radar.DrawBlips(list, screen, in);
            std::vector<std::string> got;
            for (const sa::ui::Primitive& p : list.Primitives()) {
                std::ostringstream o;
                const int texture = p.texture == sa::ui::kNoTexture ? -1 : p.texture - sa::ui::kRadarBlipFirst;
                o << " 5 " << texture << ' ' << int(p.count);
                for (int v = 0; v < p.count; ++v) {
                    const sa::ui::Vertex& vx = p.vertices[v];
                    o << ' ' << B(vx.x) << ' ' << B(vx.y) << ' ' << B(vx.u) << ' ' << B(vx.v) << ' ' << Argb(vx.colour);
                }
                got.push_back(o.str());
            }
            std::ostringstream legendGot;
            const auto& legend = radar.Legend();
            legendGot << legend.size();
            for (std::int32_t entry : legend) {
                legendGot << ' ' << entry;
            }
            legendGot << ' ' << radar.YouAreHereTimer() << ' ' << int(radar.YouAreHereDisplay());
            std::string legendWant;
            std::getline(s, legendWant);
            legendWant = legendWant.substr(1);
            bool bad = got.size() != expected.size() || legendGot.str() != legendWant;
            for (std::size_t i = 0; !bad && i < got.size(); ++i) {
                bad = got[i] != expected[i];
            }
            primitives += static_cast<int>(expected.size());
            if (bad) {
                if (mismatchedCases < 5) {
                    std::printf("FAIL case %d: %zu primitives, expected %zu\n", cases, got.size(), expected.size());
                    for (std::size_t i = 0; i < std::max(got.size(), expected.size()); ++i) {
                        const std::string g = i < got.size() ? got[i] : "-";
                        const std::string e = i < expected.size() ? expected[i] : "-";
                        if (g != e) {
                            std::printf("  #%zu got %s\n      want %s\n", i, g.c_str(), e.c_str());
                            break;
                        }
                    }
                    if (legendGot.str() != legendWant) {
                        std::printf("  legend got %s\n         want %s\n", legendGot.str().c_str(), legendWant.c_str());
                    }
                }
                ++mismatchedCases;
            }
        } else if (tag == "end") {
            ++cases;
        }
    }
    if (mismatchedCases) {
        std::printf("FAIL: %d of %d cases differ\n", mismatchedCases, cases);
        ++failures;
    }
    std::printf("%s: %d cases, %d primitives\n", failures ? "FAILED" : "ok", cases, primitives);
    return failures ? 1 : 0;
}
