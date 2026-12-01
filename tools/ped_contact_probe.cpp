// Headless probe: which world surface does the ped touch along a recorded path?
//
// Loads the IDE, IPL (text and binary stream) and COL files of a converted content directory
// (read-only), keeps the instances whose collision bounds come within --radius of a point,
// lists their triangles within 1 m of the path (world heights and normals) and runs the
// port's CCollision::ProcessColModels (0x4185C0) with the ped's collision model
// (PedPhysicsWorld::MakePedColModel, lines off as in ProcessEntityCollision's no-line case)
// at the ped positions of the given trace steps.
//
// Usage: ped_contact_probe <content dir> <trace file> <first step> <last step> [radius]
#include "ColModel.h"
#include "Collision.h"
#include "MapData.h"
#include "PedPhysics.h"
#include "Placement.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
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

std::string Ext(const fs::path& p) { return Lower(p.extension().string()); }

struct TraceRow {
    int step{};
    Vector3 position{};
    Vector3 speed{};
};

std::vector<TraceRow> ReadTrace(const fs::path& path, int first, int last) {
    std::ifstream in(path);
    std::string line;
    std::map<std::string, int> column;
    std::vector<TraceRow> rows;
    while (std::getline(in, line)) {
        if (line.rfind("# fields ", 0) == 0) {
            std::istringstream fields(line.substr(9));
            std::string name;
            for (int i = 0; fields >> name; ++i) column[name] = i;
            continue;
        }
        if (line.empty() || line[0] == '#' || column.empty()) continue;
        std::istringstream values(line);
        std::vector<std::string> v;
        for (std::string token; values >> token;) v.push_back(token);
        const int step = std::stoi(v[column["step"]]);
        if (step < first || step > last) continue;
        auto f = [&](const char* name) { return std::stof(v[column[name]]); };
        rows.push_back({step, {f("ped_x"), f("ped_y"), f("ped_z")}, {f("ped_vx"), f("ped_vy"), f("ped_vz")}});
    }
    return rows;
}

float PointSegmentDistanceXY(const Vector3& p, const Vector3& a, const Vector3& b) {
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float len2 = dx * dx + dy * dy;
    float t = len2 > 0.0f ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2 : 0.0f;
    t = std::clamp(t, 0.0f, 1.0f);
    const float ex = a.x + t * dx - p.x, ey = a.y + t * dy - p.y;
    return std::sqrt(ex * ex + ey * ey);
}

// Distance in XY from the path polyline to a triangle (vertices or the triangle containing a
// path point).
float TriangleToPathXY(const std::array<Vector3, 3>& tri, const std::vector<TraceRow>& rows) {
    float best = 1e9f;
    for (std::size_t i = 0; i + 1 < rows.size(); ++i) {
        for (const auto& v : tri) best = std::min(best, PointSegmentDistanceXY(v, rows[i].position, rows[i + 1].position));
        for (int e = 0; e < 3; ++e) {
            const Vector3& a = tri[e];
            const Vector3& b = tri[(e + 1) % 3];
            best = std::min(best, PointSegmentDistanceXY(rows[i].position, a, b));
        }
    }
    return best;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: ped_contact_probe <content> <trace> <first step> <last step> [radius]\n");
        return 2;
    }
    const fs::path content = argv[1];
    const std::vector<TraceRow> rows = ReadTrace(argv[2], std::stoi(argv[3]), std::stoi(argv[4]));
    const float radius = argc > 5 ? std::stof(argv[5]) : 30.0f;
    if (rows.empty()) {
        std::fprintf(stderr, "no trace rows in range\n");
        return 1;
    }
    const Vector3 centre = rows[rows.size() / 2].position;

    std::vector<IdeModel> models;
    std::vector<fs::path> ipls, cols;
    for (const auto& entry : fs::recursive_directory_iterator(content)) {
        if (!entry.is_regular_file()) continue;
        const std::string ext = Ext(entry.path());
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
    for (const auto& path : cols) {
        std::vector<ColFileEntry> entries;
        LoadCollisionFile(ReadFile(path), entries);
        for (auto& e : entries) colOf.emplace(Lower(e.name), std::move(e.model));
    }
    std::printf("content: %zu IDE models, %zu IPL files, %zu COL models\n", models.size(), ipls.size(), colOf.size());

    struct Placed {
        std::string name;
        std::string ipl;
        IplInstance instance;
        Matrix matrix;
        ColModel* col{};
    };
    std::vector<Placed> placed;
    for (const auto& path : ipls) {
        IplFile file;
        if (!ParseIpl(ReadFile(path), file)) continue;
        for (const auto& inst : file.instances) {
            const float dx = inst.position.x - centre.x, dy = inst.position.y - centre.y;
            if (std::sqrt(dx * dx + dy * dy) > 300.0f) continue;
            const auto name = nameOf.count(inst.model) ? nameOf[inst.model] : std::to_string(inst.model);
            auto it = colOf.find(name);
            ColModel* col = it == colOf.end() ? nullptr : &it->second;
            const Matrix m = EntityMatrixFromIpl(inst.qx, inst.qy, inst.qz, inst.qw, inst.flags, inst.position);
            if (col) {
                const Vector3 c = TransformPoint(m, col->sphereCentre);
                const float ex = c.x - centre.x, ey = c.y - centre.y;
                if (std::sqrt(ex * ex + ey * ey) > col->sphereRadius + radius) continue;
            } else if (std::sqrt(dx * dx + dy * dy) > radius) {
                continue;
            }
            placed.push_back({name, path.filename().string(), inst, m, col});
        }
    }

    std::printf("\ninstances near (%.3f, %.3f, %.3f), radius %.1f:\n", centre.x, centre.y, centre.z, radius);
    for (std::size_t i = 0; i < placed.size(); ++i) {
        const auto& p = placed[i];
        std::printf("  [%zu] %-24s id %5d area %3u flags 0x%05X lod %4d at (%.3f, %.3f, %.3f) %s col=%s tris=%zu spheres=%zu boxes=%zu\n", i,
                    p.name.c_str(), p.instance.model, p.instance.AreaCode(), p.instance.flags, p.instance.lodIndex,
                    p.instance.position.x, p.instance.position.y, p.instance.position.z, p.ipl.c_str(),
                    p.col ? "yes" : "no", p.col ? p.col->triangles.size() : 0u, p.col ? p.col->spheres.size() : 0u,
                    p.col ? p.col->boxes.size() : 0u);
    }

    float groundZ = 1e9f;
    for (const auto& r : rows) groundZ = std::min(groundZ, r.position.z - 1.0f);
    std::printf("\ntriangles within 1 m of the path (XY), above path ground - 0.5 m and below +2.5 m:\n");
    for (std::size_t i = 0; i < placed.size(); ++i) {
        const auto& p = placed[i];
        if (!p.col) continue;
        for (std::size_t t = 0; t < p.col->triangles.size(); ++t) {
            const auto& tri = p.col->triangles[t];
            const std::array<Vector3, 3> w{TransformPoint(p.matrix, p.col->Vertex(tri.a)),
                                           TransformPoint(p.matrix, p.col->Vertex(tri.b)),
                                           TransformPoint(p.matrix, p.col->Vertex(tri.c))};
            const float lo = std::min({w[0].z, w[1].z, w[2].z}), hi = std::max({w[0].z, w[1].z, w[2].z});
            if (hi < groundZ - 0.5f || lo > groundZ + 2.5f) continue;
            if (TriangleToPathXY(w, rows) > 1.0f) continue;
            const Vector3 e1{w[1].x - w[0].x, w[1].y - w[0].y, w[1].z - w[0].z};
            const Vector3 e2{w[2].x - w[0].x, w[2].y - w[0].y, w[2].z - w[0].z};
            Vector3 n{e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
            const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            if (len > 0.0f) n = {n.x / len, n.y / len, n.z / len};
            std::printf("  [%zu] tri %4zu mat %3u z %.3f..%.3f n (%.3f, %.3f, %.3f)  (%.3f,%.3f,%.3f) (%.3f,%.3f,%.3f) (%.3f,%.3f,%.3f)\n", i, t,
                        tri.material, lo, hi, n.x, n.y, n.z, w[0].x, w[0].y, w[0].z, w[1].x, w[1].y, w[1].z, w[2].x,
                        w[2].y, w[2].z);
        }
        for (std::size_t s = 0; s < p.col->spheres.size(); ++s) {
            const Vector3 c = TransformPoint(p.matrix, p.col->spheres[s].centre);
            std::printf("  [%zu] sphere %zu at (%.3f, %.3f, %.3f) r %.3f\n", i, s, c.x, c.y, c.z, p.col->spheres[s].radius);
        }
        for (std::size_t b = 0; b < p.col->boxes.size(); ++b) {
            const auto& box = p.col->boxes[b];
            std::printf("  [%zu] box %zu local min (%.3f, %.3f, %.3f) max (%.3f, %.3f, %.3f)\n", i, b, box.min.x, box.min.y,
                        box.min.z, box.max.x, box.max.y, box.max.z);
        }
    }

    // The ped's spheres against every instance at each trace position (lines off).
    ColModel ped = PedPhysicsWorld::MakePedColModel();
    std::printf("\nped sphere contacts (ProcessColModels, port) per trace step:\n");
    for (const auto& r : rows) {
        Matrix m;
        m.position = r.position;
        int total = 0;
        for (std::size_t i = 0; i < placed.size(); ++i) {
            auto& p = placed[i];
            if (!p.col) continue;
            std::array<ColPoint, 32> points{};
            const int count = ProcessColModels(m, ped, p.matrix, *p.col, points, nullptr, nullptr, false);
            for (int k = 0; k < count; ++k) {
                const auto& pt = points[static_cast<std::size_t>(k)];
                std::printf("  step %d pos (%.4f, %.4f, %.4f): [%zu] %s sphere %u surfB %u depth %.4f at (%.3f, %.3f, %.3f) n (%.3f, %.3f, %.3f)\n",
                            r.step, r.position.x, r.position.y, r.position.z, i, p.name.c_str(), pt.pieceA, pt.surfaceB,
                            pt.depth, pt.point.x, pt.point.y, pt.point.z, pt.normal.x, pt.normal.y, pt.normal.z);
                ++total;
            }
        }
        if (total == 0) std::printf("  step %d pos (%.4f, %.4f, %.4f): no contact\n", r.step, r.position.x, r.position.y, r.position.z);
    }
    return 0;
}
