// C3dMarkers port (Markers3d.h) against gta_sa.exe 1.0 US: tools/prepare_markers_oracle.py runs the
// executable's PlaceMarker, PlaceMarkerSet, PlaceMarkerCone, HighlightImportantArea, Update and
// Render; this replays the same calls with the same world answers and compares bit for bit.
// Without a fixture it runs the behaviour checks only.
#include "Markers3d.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace sa;
using namespace sa::markers3d;

namespace {

int failures{};
std::size_t record{};

void Check(bool ok, const std::string& what)
{
    if (!ok && failures++ < 40)
    {
        std::cerr << "record " << record << ": " << what << '\n';
    }
}

std::uint32_t Bits(float v) { return std::bit_cast<std::uint32_t>(v); }
float AsFloat(std::uint32_t v) { return std::bit_cast<float>(v); }

struct Answers {
    bool water{}, loaded{}, groundFound{}, los{};
    float level{}, ground{}, ground2d{}, losZ{};
};

MarkerWorld MakeWorld(const Answers& a, const Vector3& centre, const Vector3& camera, const float radii[3],
                      std::uint32_t time, float step)
{
    MarkerWorld w;
    w.playerCentre = centre;
    w.cameraPosition = camera;
    w.timeInMilliseconds = time;
    w.timeStep = step;
    const float r0 = radii[0], r1 = radii[1], r2 = radii[2];
    w.modelRadius = [r0, r1, r2](MarkerModel m) {
        return m == MarkerModel::Diamond ? r0 : m == MarkerModel::Cylinder ? r1 : m == MarkerModel::Hoop ? r2 : 0.0f;
    };
    w.waterLevelNoWaves = [a](float, float, float, float& level) {
        if (a.water)
        {
            level = a.level;
        }
        return a.water;
    };
    w.collisionLoaded = [a](const Vector3&) { return a.loaded; };
    w.groundZFor3DCoord = [a](float, float, float, bool& found) {
        found = a.groundFound;
        return a.ground;
    };
    w.lineOfSightBuildings = [a](const Vector3&, const Vector3&, float& z) {
        if (a.los)
        {
            z = a.losZ;
        }
        return a.los;
    };
    return w;
}

std::vector<std::uint32_t> Dump(const Marker& m)
{
    const Matrix& x = m.matrix;
    std::vector<std::uint32_t> out;
    for (const Vector3* v : {&x.right, &x.forward, &x.up, &x.pos})
    {
        out.push_back(Bits(v->x));
        out.push_back(Bits(v->y));
        out.push_back(Bits(v->z));
    }
    out.insert(out.end(), {static_cast<std::uint32_t>(m.model), m.type, m.isUsed, m.mustBeRenderedThisFrame, m.identifier,
                           m.r, m.g, m.b, m.a, m.pulsePeriod, static_cast<std::uint32_t>(static_cast<std::int32_t>(m.rotateRate)),
                           m.startTime, Bits(m.pulseFraction), Bits(m.stdSize), Bits(m.size), Bits(m.brightness),
                           Bits(m.cameraRange), Bits(m.normal.x), Bits(m.normal.y), Bits(m.normal.z),
                           static_cast<std::uint32_t>(static_cast<std::int32_t>(m.lastMapReadX)),
                           static_cast<std::uint32_t>(static_cast<std::int32_t>(m.lastMapReadY)), Bits(m.roofHeight),
                           Bits(m.lastPosition.x), Bits(m.lastPosition.y), Bits(m.lastPosition.z), m.onScreenTestTime});
    return out;
}

// Bug 307: a blip cone over a still entity, placed once per step, drawn at 4 frames per step.
// The bob (C3dMarkers::Update, 5 degrees of pulseAngle per step, 0.3 m) must move every drawn
// frame by a share of the step's move, never by steps.
void BetweenSteps()
{
    Markers3d state;
    Init(state);
    MarkerWorld world;
    world.playerCentre = {1000.0f, 1000.0f, 10.0f};
    world.cameraPosition = {990.0f, 1000.0f, 12.0f};
    world.timeInMilliseconds = 5000;
    std::vector<Matrix> steps;
    for (int step = 0; step < 12; ++step)
    {
        // The host's order: Update and Render list what the previous step placed, then it places.
        Vector3 p{1000.0f, 1003.0f, 12.7f};
        PlaceMarkerCone(state, world, 0x10001, p, 1.2f, 0, 0, 255, 255, 0x400, 0.2f, 5, true);
        Update(state, 1.0f);
        const auto draws = Render(state, nullptr);
        if (draws.size() == 1)
        {
            steps.push_back(draws[0].matrix);
        }
        world.timeInMilliseconds += 33;
    }
    Check(steps.size() >= 10, "the cone is drawn every step");
    // The first draw is AddMarker's identity frame (PlaceMarker's position is lost): a new marker.
    if (!steps.empty())
    {
        steps.erase(steps.begin());
    }
    float largestStepMove = 0.0f, largestFrameMove = 0.0f;
    float lastZ = steps.size() > 1 ? MatrixBetweenSteps(steps[0], steps[1], 0.0f).pos.z : 0.0f;
    for (std::size_t i = 1; i < steps.size(); ++i)
    {
        largestStepMove = std::max(largestStepMove, std::fabs(steps[i].pos.z - steps[i - 1].pos.z));
        for (int frame = 1; frame <= 4; ++frame)
        {
            const Matrix drawn = MatrixBetweenSteps(steps[i - 1], steps[i], static_cast<float>(frame) * 0.25f);
            largestFrameMove = std::max(largestFrameMove, std::fabs(drawn.pos.z - lastZ));
            lastZ = drawn.pos.z;
        }
        const Matrix end = MatrixBetweenSteps(steps[i - 1], steps[i], 1.0f);
        Check(end.pos.z == steps[i].pos.z, "alpha 1 draws the step's matrix");
    }
    Check(largestStepMove > 0.01f && largestStepMove < 0.1f, "the cone bobs between steps");
    Check(largestFrameMove <= largestStepMove * 0.25f + 1e-5f, "every drawn frame moves a quarter of the step's bob");
    Matrix far = steps.back();
    far.pos.x += 10.0f;
    Check(MatrixBetweenSteps(steps.front(), far, 0.5f).pos.x == far.pos.x, "a marker moved far is drawn where it is");
    Matrix turned = steps.back();
    turned.right = {0.0f, 1.0f, 0.0f};
    turned.forward = {-1.0f, 0.0f, 0.0f};
    Check(MatrixBetweenSteps(steps.back(), turned, 0.5f).right.y == 1.0f, "a marker turned far is drawn as placed");
}

// Bug 318: CRadar::Draw3dMarkers puts a blipped car's cone at its collision box max.z times 1.2
// (0.6 for model 0x229) plus 2 m over the car's position; the host passed 0 and the cone stood
// 2 m over the bike's origin, its tip at the bike's frame. Two steps place the same cone over
// the same car with different box heights; the cones differ by exactly that share of the box.
float CarConeZ(float boxMaxZ, std::int32_t model)
{
    Markers3d state;
    Init(state);
    MarkerWorld world;
    world.playerCentre = {970.0f, -1106.8f, 23.9f};
    world.cameraPosition = {967.4f, -1106.3f, 24.7f};
    world.timeInMilliseconds = 5000;
    std::array<ui::RadarTrace, ui::kMaxRadarTraces> traces{};
    ui::RadarTrace& car = traces[3];
    car.colour = 7;
    car.entityHandle = 0x1505;
    car.counter = 2;
    car.flags = 0x01 | 0x02 | 0x08; // bright, tracking, friendly
    car.kind = static_cast<std::uint8_t>(ui::kBlipCar << 2 | ui::kBlipDisplayBoth);
    BlipMarkerWorld blips;
    blips.playerExists = true;
    blips.entity = [boxMaxZ, model](std::uint8_t type, std::int32_t handle) {
        BlipEntity e;
        if (type == ui::kBlipCar && handle == 0x1505)
        {
            e.exists = true;
            e.position = {971.5f, -1108.0f, 23.4f};
            e.colModelMaxZ = boxMaxZ;
            e.modelIndex = model;
        }
        return e;
    };
    // The first step leaves the new marker at the clone's identity frame; the second places it.
    for (int step = 0; step < 2; ++step)
    {
        Update(state, 1.0f);
        Render(state, nullptr);
        Draw3dMarkers(state, world, traces, blips);
    }
    const Marker& m = state.markers[0];
    Check(m.isUsed && m.type == kCone && m.identifier == (2u << 16 | 3u), "the car's blip places a cone");
    Check(m.matrix.pos.x == 971.5f && m.matrix.pos.y == -1108.0f, "the cone stands over the car");
    return m.matrix.pos.z;
}

void CarConeHeight()
{
    const float none = CarConeZ(0.0f, 481);
    const float bmx = CarConeZ(0.9f, 481);
    const float nevada = CarConeZ(0.9f, 0x229);
    Check(std::fabs((bmx - none) - 0.9f * 1.2f) < 1e-4f, "the box height times 1.2 lifts the cone");
    Check(std::fabs((nevada - none) - 0.9f * 0.6f) < 1e-4f, "model 0x229 takes 0.6 of it");
}

void Behaviour()
{
    CarConeHeight();
    Markers3d state;
    Init(state);
    MarkerWorld world;
    world.playerCentre = {1000.0f, 1000.0f, 10.0f};
    world.timeInMilliseconds = 5000;
    world.collisionLoaded = [](const Vector3&) { return true; };
    world.groundZFor3DCoord = [](float, float, float, bool& found) {
        found = true;
        return 7.0f;
    };
    Vector3 p{1003.0f, 1004.0f, 12.0f};
    const std::int32_t index = PlaceMarker(state, world, 9, kCylinder, p, 2.0f, 255, 0, 0, 200, 0x800, 0.2f, 0, {}, false);
    Check(index == 0, "the first free slot");
    const Marker& m = state.markers[0];
    Check(m.matrix.pos.x == 0.0f && m.matrix.pos.y == 0.0f, "a new marker takes the clone frame's identity");
    Check(m.lastMapReadX == 30000, "the player is too far from the origin for a ground read");
    // Range 5 lies between size + 1 and size + 12: the alpha falls off by 0.0318 per metre.
    Check(m.a == static_cast<std::uint8_t>((1.0f - (14.0f - 5.0f) * 0.0318181850f) * 200.0f), "the alpha falls off near");
    Update(state, 1.0f);
    auto draws = Render(state, nullptr);
    Check(draws.size() == 1 && draws[0].cullNone, "a placed cylinder is drawn without culling");
    // The next frame finds its marker again (not used since Render) and snaps it to the ground.
    PlaceMarker(state, world, 9, kCylinder, p, 2.0f, 255, 0, 0, 200, 0x800, 0.2f, 0, {}, false);
    Check(m.matrix.pos.x == 1003.0f && m.matrix.pos.z == 7.0f - 2.0f * 0.05f, "the second frame snaps to the ground");
    Check(m.size == m.stdSize, "the 1.0 US pulse is the sine of 0");
    Update(state, 1.0f);
    draws = Render(state, nullptr);
    Check(draws.size() == 1, "placed again, drawn again");
    draws = Render(state, nullptr);
    Check(draws.empty() && state.markers[0].type == kNone, "a marker not placed again is freed");
    Vector3 far{1500.0f, 1000.0f, 0.0f};
    PlaceMarker(state, world, 3, 7, far, 1.0f, 1, 2, 3, 4, 0, 0.0f, 0, {}, false);
    Check(state.markers[0].type == kNone, "type 7 places nothing");
    BetweenSteps();
}

void Compare(const char* path)
{
    std::ifstream in(path);
    if (!in)
    {
        Check(false, std::string("cannot read ") + path);
        return;
    }
    Markers3d state;
    Vector3 centre{}, camera{};
    float radii[3]{};
    struct Place {
        std::vector<std::uint32_t> v;
    };
    std::vector<Place> pending;
    std::vector<MarkerDraw> draws;
    std::size_t drawIndex = 0, markerIndex = 0, cases = 0, places = 0, drawn = 0;
    std::string line;
    while (std::getline(in, line))
    {
        ++record;
        std::istringstream s(line);
        char tag{};
        s >> tag;
        std::vector<std::uint32_t> v;
        long long n{};
        while (s >> n)
        {
            v.push_back(static_cast<std::uint32_t>(n));
        }
        if (tag == 'C')
        {
            ++cases;
            Init(state);
            centre = {AsFloat(v[1]), AsFloat(v[2]), AsFloat(v[3])};
            camera = {AsFloat(v[4]), AsFloat(v[5]), AsFloat(v[6])};
            state.forceRender = v[7] != 0;
            radii[0] = AsFloat(v[8]);
            radii[1] = AsFloat(v[9]);
            radii[2] = AsFloat(v[10]);
        }
        else if (tag == 'P')
        {
            pending.push_back({v});
        }
        else if (tag == 'R')
        {
            const float step = AsFloat(v[0]);
            const std::uint32_t time = v[1];
            const std::uint32_t mask = v[2];
            for (const Place& place : pending)
            {
                const auto& q = place.v;
                ++places;
                Answers a;
                a.water = q[18] != 0;
                a.level = AsFloat(q[19]);
                a.loaded = q[20] != 0;
                a.groundFound = q[21] != 0;
                a.ground = AsFloat(q[22]);
                a.ground2d = AsFloat(q[23]);
                a.los = q[24] != 0;
                a.losZ = AsFloat(q[25]);
                const MarkerWorld w = MakeWorld(a, centre, camera, radii, time, step);
                Vector3 p{AsFloat(q[3]), AsFloat(q[4]), AsFloat(q[5])};
                const float size = AsFloat(q[6]);
                const auto r = static_cast<std::uint8_t>(q[7]), g = static_cast<std::uint8_t>(q[8]),
                           b = static_cast<std::uint8_t>(q[9]), al = static_cast<std::uint8_t>(q[10]);
                const auto period = static_cast<std::uint16_t>(q[11]);
                const float fraction = AsFloat(q[12]);
                const auto rotate = static_cast<std::int16_t>(q[13]);
                const Vector3 normal{AsFloat(q[14]), AsFloat(q[15]), AsFloat(q[16])};
                const bool zCheck = q[17] != 0;
                const auto type = static_cast<std::uint16_t>(q[2]);
                switch (q[0])
                {
                case 0:
                    PlaceMarker(state, w, q[1], type, p, size, r, g, b, al, period, fraction, rotate, normal, zCheck);
                    break;
                case 1:
                    PlaceMarkerSet(state, w, q[1], type, p, size, r, g, b, al, period, fraction, rotate);
                    break;
                case 2:
                    PlaceMarkerCone(state, w, q[1], p, size, r, g, b, al, period, fraction, rotate, zCheck);
                    break;
                default: {
                    const float groundZ = a.ground2d;
                    HighlightImportantArea(state, w, q[1], p.x, p.y, size, normal.x, p.z,
                                           [groundZ](float, float) { return groundZ; });
                    p = {AsFloat(q[26]), AsFloat(q[27]), AsFloat(q[28])}; // the caller's vector is not written
                    break;
                }
                }
                Check(Bits(p.x) == q[26] && Bits(p.y) == q[27] && Bits(p.z) == q[28],
                      "position written back by op " + std::to_string(q[0]) + " type " + std::to_string(type));
            }
            pending.clear();
            Update(state, step);
            draws = Render(state, [&state, mask](const Vector3& pos) {
                for (std::int32_t i = 0; i < kMaxMarkers; ++i)
                {
                    if (&state.markers[i].matrix.pos == &pos)
                    {
                        return ((mask >> i) & 1) != 0;
                    }
                }
                return true;
            });
            drawIndex = 0;
            markerIndex = 0;
            Check(state.renderedCount == v[3], "rendered count");
            Check(state.lastRenderedAlpha == v[4], "last rendered alpha");
            Check(Bits(state.pulseAngle) == v[5], "pulse angle");
            Check(draws.size() == v[6], "draw count " + std::to_string(draws.size()) + " vs " + std::to_string(v[6]));
        }
        else if (tag == 'D')
        {
            ++drawn;
            if (drawIndex < draws.size())
            {
                const MarkerDraw& d = draws[drawIndex];
                std::vector<std::uint32_t> mine{static_cast<std::uint32_t>(d.model)};
                for (const Vector3* r : {&d.matrix.right, &d.matrix.forward, &d.matrix.up, &d.matrix.pos})
                {
                    mine.push_back(Bits(r->x));
                    mine.push_back(Bits(r->y));
                    mine.push_back(Bits(r->z));
                }
                mine.insert(mine.end(), {d.r, d.g, d.b, d.a});
                for (std::size_t i = 0; i < mine.size() && i < v.size(); ++i)
                {
                    Check(mine[i] == v[i], "draw " + std::to_string(drawIndex) + " type " + std::to_string(d.type) +
                                               " field " + std::to_string(i));
                }
            }
            ++drawIndex;
        }
        else if (tag == 'M')
        {
            const std::vector<std::uint32_t> mine = Dump(state.markers[markerIndex]);
            for (std::size_t i = 0; i < mine.size() && i < v.size(); ++i)
            {
                Check(mine[i] == v[i], "marker " + std::to_string(markerIndex) + " type " +
                                           std::to_string(state.markers[markerIndex].type) + " field " + std::to_string(i) +
                                           ": " + std::to_string(mine[i]) + " vs " + std::to_string(v[i]));
            }
            ++markerIndex;
        }
    }
    std::cout << "markers: " << cases << " cases, " << places << " placements, " << drawn << " draws\n";
}

} // namespace

int main(int argc, char** argv)
{
    Behaviour();
    if (argc > 1)
    {
        Compare(argv[1]);
    }
    if (failures)
    {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "markers comparison passed\n";
    return 0;
}
