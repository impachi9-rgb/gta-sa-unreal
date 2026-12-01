// Headless probe: what blocks the sun corona's line of sight, in the port's world and in the
// executable's (bug 230, docs/notes/dawn-colours.ru.md).
//
// CCoronas::DoSunAndMoon (0x6FC5A0) registers the sun corona (id 2) with checkObstacles at
// camera + CTimeCycle's vector to the sun * 0.95 * the far clip; CCoronas::Update fades it out
// while CWorld::GetIsLineOfSightClear (buildings only) fails between the camera and that point.
// The executable tests only the collision that is in memory: CColStore::LoadCollision (0x410860)
// keeps a .col slot loaded while the player is inside its bounding box, grown by 120 m on every
// side by CColStore::BoundingBoxesPostProcess (0x410EC0, 0x858BB0). The port's collision world
// holds every streamed building (ASaBootstrapGameMode -> FSaWorldStreamer::EntityAdded).
//
// This probe loads the IDE, IPL and COL files of a converted content directory (read-only), runs
// sa::TimeCycle for the clock and weather (vector to the sun, far clip), casts the segment
// camera -> sun point against the collision triangles of every area-0 instance (spheres and boxes
// are not tested; buildings are triangle meshes), and lists the hits with the distance and whether
// the executable would have that model's .col slot in memory. A slot's box is approximated as the
// union of its instances' collision bounds in the IPL files (the executable builds it the same
// way while loading the IPLs; not checked against the executable byte for byte).
//
// Usage: sun_los_probe <content dir> <cam x> <cam y> <cam z> <player x> <player y> <hour> <minute> <weather>
#include "ColModel.h"
#include "Collision.h"
#include "MapData.h"
#include "Placement.h"
#include "TimeCycle.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace sa;

namespace {

std::vector<std::uint8_t> ReadFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return s;
}

Vector3 Sub(Vector3 a, Vector3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vector3 Cross(Vector3 a, Vector3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double Dot(Vector3 a, Vector3 b) { return double(a.x) * b.x + double(a.y) * b.y + double(a.z) * b.z; }

// Moller-Trumbore, both faces; t along the segment from 0 to 1.
bool Hit(Vector3 origin, Vector3 dir, Vector3 a, Vector3 b, Vector3 c, double& t) {
    const Vector3 e1 = Sub(b, a), e2 = Sub(c, a);
    const Vector3 p = Cross(dir, e2);
    const double det = Dot(e1, p);
    if (std::abs(det) < 1e-12) return false;
    const Vector3 s = Sub(origin, a);
    const double u = Dot(s, p) / det;
    if (u < 0.0 || u > 1.0) return false;
    const Vector3 q = Cross(s, e1);
    const double v = Dot(dir, q) / det;
    if (v < 0.0 || u + v > 1.0) return false;
    t = Dot(e2, q) / det;
    return t >= 0.0 && t <= 1.0;
}

struct Rect {
    float minX{1e9f}, minY{1e9f}, maxX{-1e9f}, maxY{-1e9f};
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 10) {
        std::fprintf(stderr, "usage: sun_los_probe <content> <cam x> <cam y> <cam z> <player x> <player y> <hour> <minute> <weather>\n");
        return 2;
    }
    const fs::path content = argv[1];
    const Vector3 camera{std::stof(argv[2]), std::stof(argv[3]), std::stof(argv[4])};
    const float playerX = std::stof(argv[5]), playerY = std::stof(argv[6]);
    const int hour = std::stoi(argv[7]), minute = std::stoi(argv[8]);
    const auto weather = static_cast<std::int16_t>(std::stoi(argv[9]));

    TimeCycle cycle;
    const auto dat = ReadFile(content / "data" / "timecyc.dat");
    if (!cycle.Load(std::string_view(reinterpret_cast<const char*>(dat.data()), dat.size()))) {
        std::fprintf(stderr, "timecyc.dat could not be read\n");
        return 1;
    }
    TimeCycleInputs in;
    in.minutesToday = ClockMinutesToday(static_cast<std::uint8_t>(hour), static_cast<std::uint8_t>(minute), 0);
    in.hoursToday = ClockHoursToday(static_cast<std::uint8_t>(hour), static_cast<std::uint8_t>(minute), 0);
    in.oldWeather = in.newWeather = weather;
    in.cameraPosition = camera;
    cycle.Update(in);
    const Vector3 toSun = cycle.VectorToSun();
    const float distance = 0.95f * cycle.Current().farClip;
    const Vector3 sun{camera.x + toSun.x * distance, camera.y + toSun.y * distance, camera.z + toSun.z * distance};
    const Vector3 dir = Sub(sun, camera);
    std::printf("%02d:%02d weather %d: to sun %.4f %.4f %.4f, far clip %.1f, sun point %.1f %.1f %.1f\n", hour, minute,
                weather, toSun.x, toSun.y, toSun.z, cycle.Current().farClip, sun.x, sun.y, sun.z);

    std::vector<IdeModel> models;
    std::vector<fs::path> ipls, cols;
    for (const auto& entry : fs::recursive_directory_iterator(content)) {
        if (!entry.is_regular_file()) continue;
        const std::string ext = Lower(entry.path().extension().string());
        if (ext == ".ide") {
            const auto bytes = ReadFile(entry.path());
            ParseIde(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), models);
        } else if (ext == ".ipl") {
            ipls.push_back(entry.path());
        } else if (ext == ".col") {
            cols.push_back(entry.path());
        }
    }
    std::map<std::int32_t, std::string> nameOf;
    for (const auto& m : models) nameOf[m.id] = Lower(m.name);
    std::map<std::string, ColModel> colOf;
    std::map<std::string, std::string> slotOf;
    for (const auto& path : cols) {
        std::vector<ColFileEntry> entries;
        LoadCollisionFile(ReadFile(path), entries);
        for (auto& e : entries) {
            const auto name = Lower(e.name);
            if (colOf.emplace(name, std::move(e.model)).second) slotOf[name] = path.stem().string();
        }
    }

    struct HitRow {
        double t;
        std::string name, slot, ipl;
        Vector3 at;
    };
    std::map<std::string, Rect> slotRect;
    std::vector<HitRow> hits;
    std::size_t tested = 0;
    for (const auto& path : ipls) {
        IplFile file;
        if (!ParseIpl(ReadFile(path), file)) continue;
        for (const auto& inst : file.instances) {
            if (inst.AreaCode() != 0) continue;
            const auto found = nameOf.find(inst.model);
            if (found == nameOf.end()) continue;
            const auto col = colOf.find(found->second);
            if (col == colOf.end()) continue;
            const Matrix m = EntityMatrixFromIpl(inst.qx, inst.qy, inst.qz, inst.qw, inst.flags, inst.position);
            const Vector3 c = TransformPoint(m, col->second.sphereCentre);
            const float r = col->second.sphereRadius;
            Rect& rect = slotRect[slotOf[found->second]];
            rect.minX = std::min(rect.minX, c.x - r);
            rect.maxX = std::max(rect.maxX, c.x + r);
            rect.minY = std::min(rect.minY, c.y - r);
            rect.maxY = std::max(rect.maxY, c.y + r);
            // Bounding sphere against the segment.
            const double len2 = Dot(dir, dir);
            double s = Dot(Sub(c, camera), dir) / len2;
            s = std::clamp(s, 0.0, 1.0);
            const Vector3 near{float(camera.x + dir.x * s), float(camera.y + dir.y * s), float(camera.z + dir.z * s)};
            const Vector3 d = Sub(c, near);
            if (Dot(d, d) > double(r) * r) continue;
            ++tested;
            double best = 2.0;
            for (const auto& tri : col->second.triangles) {
                double t{};
                if (Hit(camera, dir, TransformPoint(m, col->second.Vertex(tri.a)), TransformPoint(m, col->second.Vertex(tri.b)),
                        TransformPoint(m, col->second.Vertex(tri.c)), t)) {
                    best = std::min(best, t);
                }
            }
            if (best <= 1.0) {
                hits.push_back({best, found->second, slotOf[found->second], path.filename().string(),
                                {float(camera.x + dir.x * best), float(camera.y + dir.y * best), float(camera.z + dir.z * best)}});
            }
        }
    }
    std::sort(hits.begin(), hits.end(), [](const HitRow& a, const HitRow& b) { return a.t < b.t; });
    const auto loadedInExe = [&](const std::string& slot) {
        const Rect& r = slotRect[slot];
        return playerX >= r.minX - 120.0f && playerX <= r.maxX + 120.0f && playerY >= r.minY - 120.0f &&
               playerY <= r.maxY + 120.0f;
    };
    std::printf("%zu instances near the segment, %zu hit its triangles\n", tested, hits.size());
    int exeHits = 0;
    for (const auto& h : hits) {
        const bool exe = loadedInExe(h.slot);
        exeHits += exe;
        std::printf("  %7.1f m  %-28s slot %-14s %-22s at %.1f %.1f %.1f  %s\n", h.t * std::sqrt(Dot(dir, dir)),
                    h.name.c_str(), h.slot.c_str(), h.ipl.c_str(), h.at.x, h.at.y, h.at.z,
                    exe ? "exe: collision in memory" : "exe: slot not loaded");
    }
    std::printf("port: line of sight %s; executable (slots around the player): %s\n", hits.empty() ? "clear" : "blocked",
                exeHits ? "blocked" : "clear");
    return 0;
}
