#include "CollisionTests.h"
#include "CollisionWorld.h"
#include "SurfaceInfos.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

// Compares the CWorld queries with gta_sa.exe 1.0 US run in Unicorn over the player's map
// (tools/prepare_world_lines_oracle.py). Arguments: fixture, content directory.
namespace {

using World = sa::CollisionWorld;

float Float(const std::string& hex) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
}

std::uint32_t Bits(float value) {
    return std::bit_cast<std::uint32_t>(value);
}

std::string Hex(float value) {
    std::ostringstream text;
    text << std::hex;
    text.width(8);
    text.fill('0');
    text << Bits(value);
    return text.str();
}

std::string ReadText(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

std::vector<float> Floats(std::istringstream& in, int count) {
    std::vector<float> values;
    std::string token;
    for (int i = 0; i < count && in >> token; ++i) {
        values.push_back(Float(token));
    }
    return values;
}

World::Query Flags(const std::string& text, bool sphere = false) {
    World::Query query;
    const auto at = [&](std::size_t i) { return i < text.size() && text[i] == '1'; };
    query.buildings = at(0);
    query.vehicles = at(1);
    query.peds = at(2);
    query.objects = at(3);
    query.dummies = at(4);
    if (sphere) {
        query.cameraIgnoreCheck = at(5);
        return query;
    }
    query.seeThroughCheck = at(5);
    query.cameraIgnoreCheck = at(6);
    query.shootThroughCheck = at(7);
    return query;
}

// The fixture's text for a CColPoint: point, normal, then the six surface bytes.
std::string PointText(const sa::ColPoint& p) {
    std::ostringstream text;
    for (const float v : {p.point.x, p.point.y, p.point.z, p.normal.x, p.normal.y, p.normal.z}) {
        text << Hex(v) << ' ';
    }
    text << int(p.surfaceA) << ' ' << int(p.pieceA) << ' ' << int(p.lightingA) << ' ' << int(p.surfaceB) << ' '
         << int(p.pieceB) << ' ' << int(p.lightingB);
    return text.str();
}

std::string Rest(std::istringstream& in) {
    std::string rest;
    std::getline(in, rest);
    const auto first = rest.find_first_not_of(' ');
    return first == std::string::npos ? std::string{} : rest.substr(first);
}

class Comparison {
public:
    explicit Comparison(std::string content) : content_(std::move(content)) {}

    int Run(const std::string& fixturePath) {
        std::ifstream fixture(fixturePath);
        std::string line;
        while (std::getline(fixture, line)) {
            std::istringstream in(line);
            std::string kind;
            in >> kind;
            if (kind == "surfaces") Surfaces(in);
            else if (kind == "e") Entity(in);
            else if (kind == "sb" || kind == "sd" || kind == "ro" || kind == "rv" || kind == "rp") Sector(kind, in);
            else {
                if (!sectorsChecked_) CheckSectors();
                if (kind == "los") LineOfSight(in, line);
                else if (kind == "clear") Clear(in, line);
                else if (kind == "walk") Walk(in, line);
                else if (kind == "vert") Vertical(in, line);
                else if (kind == "globe") Globe(in, line);
                else if (kind == "ground" || kind == "roof" || kind == "ground3d") Ground(kind, in, line);
                else if (kind == "sphere") Sphere(in, line);
                else if (kind == "model") SelectModel(in);
                else if (kind == "tls") TestLineSphere(in, line);
                else if (kind == "tlos") TestLineOfSight(in, line);
                else if (kind == "tlt") TestLineTriangle(in, line);
                else Fail("unknown line", line, "");
            }
        }
        for (const auto& [name, count] : counts_) {
            std::cout << name << ": " << count << " compared, " << hits_[name] << " hits, " << failuresBy_[name]
                      << " mismatches\n";
        }
        std::cout << entities_ << " entities, " << failures_ << " mismatches\n";
        return failures_ || counts_.size() < 10 ? 1 : 0;
    }

private:
    void Fail(const char* what, const std::string& line, const std::string& port) {
        if (++failuresBy_[what] <= 3) {
            std::cerr << what << ": " << line << "\n  port: " << port << '\n';
        }
        ++failures_;
    }

    void Compare(const char* what, const std::string& line, const std::string& expected, const std::string& actual,
                 bool hit) {
        ++counts_[what];
        hits_[what] += hit;
        if (expected != actual) {
            Fail(what, line, actual);
        }
    }

    sa::ColModel* Find(const std::string& file, const std::string& name) {
        auto& entries = files_[file];
        if (entries.empty()) {
            const std::string bytes = ReadText(content_ + "/collision/" + file);
            std::string error;
            if (!sa::LoadCollisionFile({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()}, entries,
                                       &error)) {
                std::cerr << file << ": " << error << '\n';
                std::exit(1);
            }
        }
        for (auto& entry : entries) {
            if (entry.name == name) {
                return &entry.model;
            }
        }
        std::cerr << "missing model " << file << ' ' << name << '\n';
        std::exit(1);
    }

    void Surfaces(std::istringstream& in) {
        std::string see, shoot;
        in >> see >> shoot;
        sa::SurfaceInfos infos;
        std::string error;
        if (!infos.LoadAdhesiveLimits(ReadText(content_ + "/data/surface.dat"), &error) ||
            !infos.LoadSurfaceInfos(ReadText(content_ + "/data/surfinfo.dat"), &error) ||
            !infos.LoadSurfaceAudioInfos(ReadText(content_ + "/data/surfaud.dat"), &error)) {
            std::cerr << "surface data: " << error << '\n';
            std::exit(1);
        }
        world_.surfaces = infos.MakeCollisionFilters();
        // The executable's bits, material 255 first.
        for (int material = 0; material < 256; ++material) {
            const auto bit = [&](const std::string& hex) {
                const int digit = std::stoi(hex.substr(63 - material / 4, 1), nullptr, 16);
                return ((digit >> (material % 4)) & 1) != 0;
            };
            ++counts_["surface filters"];
            if (bit(see) != world_.surfaces.seeThrough.test(static_cast<std::size_t>(material)) ||
                bit(shoot) != world_.surfaces.shootThrough.test(static_cast<std::size_t>(material))) {
                Fail("surface filters", "material " + std::to_string(material), "");
            }
        }
    }

    void Entity(std::istringstream& in) {
        std::string kind, file, name;
        int uses, door, avoid;
        in >> kind >> file >> name >> uses >> door >> avoid;
        const auto v = Floats(in, 12);
        const auto key = file + '/' + name;
        auto found = modelIndices_.find(key);
        if (found == modelIndices_.end()) {
            found = modelIndices_.emplace(key, world_.AddModel(*Find(file, name))).first;
        }
        World::Building entity;
        entity.model = found->second;
        entity.matrix = {{v[0], v[1], v[2]}, {v[3], v[4], v[5]}, {v[6], v[7], v[8]}, {v[9], v[10], v[11]}};
        entity.usesCollision = uses != 0;
        std::int32_t index;
        if (kind == "B") index = world_.AddBuilding(entity);
        else if (kind == "D") index = world_.AddDummy(entity);
        else index = world_.AddObject(entity, {door != 0, static_cast<std::uint8_t>(avoid)});
        if (index != entities_++) {
            Fail("entity index", kind + ' ' + name, std::to_string(index));
        }
    }

    void Sector(const std::string& kind, std::istringstream& in) {
        int index;
        std::string equals;
        in >> index >> equals;
        std::vector<std::int32_t> list;
        std::int32_t item;
        while (in >> item) list.push_back(item);
        expectedSectors_[kind][index] = list;
    }

    void CheckSectors() {
        sectorsChecked_ = true;
        const auto compare = [&](const std::string& kind, int index, const std::vector<std::int32_t>& actual) {
            const auto& expected = expectedSectors_[kind];
            const auto found = expected.find(index);
            const std::vector<std::int32_t> head(actual.rbegin(), actual.rend());
            ++counts_["sector lists"];
            hits_["sector lists"] += !head.empty();
            if ((found == expected.end() ? std::vector<std::int32_t>{} : found->second) != head) {
                Fail("sector list", kind + ' ' + std::to_string(index), std::to_string(head.size()) + " entries");
            }
        };
        for (int y = 0; y < World::kSectors; ++y) {
            for (int x = 0; x < World::kSectors; ++x) {
                compare("sb", y * World::kSectors + x, world_.SectorBuildings(x, y));
                compare("sd", y * World::kSectors + x, world_.SectorDummies(x, y));
            }
        }
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 16; ++x) {
                compare("ro", y * 16 + x, world_.RepeatSectorObjects(x, y));
                compare("rv", y * 16 + x, {});
                compare("rp", y * 16 + x, {});
            }
        }
    }

    void LineOfSight(std::istringstream& in, const std::string& line) {
        std::string flags, spread, equals;
        int ignore, camera;
        in >> flags >> ignore >> camera >> spread;
        const auto v = Floats(in, 6);
        in >> equals;
        world_.ignoreEntity = ignore;
        world_.cameraCollisionVars = static_cast<std::uint8_t>(camera);
        world_.weaponSpreadRate = Float(spread);
        sa::ColPoint point;
        std::int32_t entity = -1;
        const bool hit = world_.ProcessLineOfSight({v[0], v[1], v[2]}, {v[3], v[4], v[5]}, point, entity, Flags(flags));
        const std::string actual = std::to_string(hit) + ' ' + std::to_string(entity) + ' ' + PointText(point) + ' ' +
                                   Hex(world_.weaponSpreadRate);
        Compare("ProcessLineOfSight", line, Rest(in), actual, hit);
        // Port-only coverage: how often each filter changes the result. Skipped with a
        // spread, whose widen/narrow round trip changes the shared models.
        if (Float(spread) == 0.0f) {
            const auto query = Flags(flags);
            for (int which = 0; which < 3; ++which) {
                auto flipped = query;
                bool& flag = which == 0 ? flipped.seeThroughCheck
                                        : which == 1 ? flipped.shootThroughCheck : flipped.cameraIgnoreCheck;
                flag = !flag;
                sa::ColPoint other;
                std::int32_t otherEntity = -1;
                const bool otherHit = world_.ProcessLineOfSight({v[0], v[1], v[2]}, {v[3], v[4], v[5]}, other,
                                                                otherEntity, flipped);
                if (otherHit != hit || otherEntity != entity || PointText(other) != PointText(point)) {
                    ++hits_[which == 0 ? "  seeThrough changes the result" :
                            which == 1 ? "  shootThrough changes the result" : "  cameraIgnore changes the result"];
                    ++counts_[which == 0 ? "  seeThrough changes the result" :
                              which == 1 ? "  shootThrough changes the result" : "  cameraIgnore changes the result"];
                }
            }
        }
        world_.weaponSpreadRate = 0.0f;
    }

    void Clear(std::istringstream& in, const std::string& line) {
        std::string flags, equals;
        int ignore, camera;
        in >> flags >> ignore >> camera;
        const auto v = Floats(in, 6);
        in >> equals;
        world_.ignoreEntity = ignore;
        world_.cameraCollisionVars = static_cast<std::uint8_t>(camera);
        const bool clear = world_.GetIsLineOfSightClear({v[0], v[1], v[2]}, {v[3], v[4], v[5]}, Flags(flags));
        Compare("GetIsLineOfSightClear", line, Rest(in), std::to_string(clear), !clear);
    }

    void Walk(std::istringstream& in, const std::string& line) {
        const auto v = Floats(in, 6);
        std::string equals;
        in >> equals;
        std::string actual;
        World::ForEachClearSector({v[0], v[1], v[2]}, {v[3], v[4], v[5]}, [&](std::int32_t x, std::int32_t y) {
            const auto cx = std::clamp(x, 0, 119), cy = std::clamp(y, 0, 119);
            actual += (actual.empty() ? "" : " ") + std::to_string(cy * 120 + cx) + '/' +
                      std::to_string((y & 15) * 16 + (x & 15));
            return true;
        });
        Compare("GetIsLineOfSightClear sectors", line, Rest(in), actual, false);
    }

    void Vertical(std::istringstream& in, const std::string& line) {
        std::string flags, equals;
        int ignore, usePoly;
        in >> flags >> ignore >> usePoly;
        const auto v = Floats(in, 4);
        in >> equals;
        world_.ignoreEntity = ignore;
        sa::ColPoint point;
        sa::StoredCollPoly poly;
        std::int32_t entity = -1;
        const bool hit = world_.ProcessVerticalLine({v[0], v[1], v[2]}, v[3], point, entity, Flags(flags),
                                                    usePoly ? &poly : nullptr);
        std::string actual = std::to_string(hit) + ' ' + std::to_string(entity) + ' ' + PointText(point);
        for (const auto& vertex : poly.vertices) {
            actual += ' ' + Hex(vertex.x) + ' ' + Hex(vertex.y) + ' ' + Hex(vertex.z);
        }
        actual += ' ' + std::to_string(int(poly.valid)) + ' ' + std::to_string(int(poly.light));
        Compare("ProcessVerticalLine", line, Rest(in), actual, hit);
    }

    void Globe(std::istringstream& in, const std::string& line) {
        std::string flags, equals;
        in >> flags;
        const auto v = Floats(in, 4);
        in >> equals;
        std::array<sa::ColPoint, 32> points{};
        std::int32_t count = -1;
        const bool hit = world_.ProcessVerticalLineFillGlobeColPoints({v[0], v[1], v[2]}, v[3], Flags(flags), points,
                                                                     count);
        std::string actual = std::to_string(hit) + " 1 " + std::to_string(count);
        for (std::int32_t i = 0; i < count; ++i) {
            actual += ' ' + PointText(points[static_cast<std::size_t>(i)]);
        }
        std::string expected = Rest(in);
        while (!expected.empty() && expected.back() == ' ') expected.pop_back();
        Compare("ProcessVerticalLine_FillGlobeColPoints", line, expected, actual, hit);
    }

    void Ground(const std::string& kind, std::istringstream& in, const std::string& line) {
        world_.ignoreEntity = -1;
        const auto v = Floats(in, kind == "ground" ? 2 : 3);
        std::string equals;
        in >> equals;
        std::string actual;
        bool hit = false;
        if (kind == "ground") {
            const float z = world_.FindGroundZForCoord(v[0], v[1]);
            actual = Hex(z);
            hit = z != 20.0f;
            Compare("FindGroundZForCoord", line, Rest(in), actual, hit);
        } else if (kind == "roof") {
            bool found = false;
            const float z = world_.FindRoofZFor3DCoord(v[0], v[1], v[2], &found);
            actual = std::to_string(found) + ' ' + Hex(z);
            Compare("FindRoofZFor3DCoord", line, Rest(in), actual, found);
        } else {
            bool found = false;
            std::int32_t entity = -1;
            const float z = world_.FindGroundZFor3DCoord({v[0], v[1], v[2]}, &found, &entity);
            actual = std::to_string(found) + ' ' + std::to_string(entity) + ' ' + Hex(z);
            Compare("FindGroundZFor3DCoord (existing)", line, Rest(in), actual, found);
        }
    }

    void Sphere(std::istringstream& in, const std::string& line) {
        std::string flags, equals;
        int ignore, camera;
        in >> flags >> ignore >> camera;
        const auto v = Floats(in, 4);
        in >> equals;
        world_.cameraCollisionVars = static_cast<std::uint8_t>(camera);
        const auto hit = world_.TestSphereAgainstWorld({v[0], v[1], v[2]}, v[3], ignore, Flags(flags, true));
        Compare("TestSphereAgainstWorld", line, Rest(in), std::to_string(hit), hit >= 0);
    }

    void SelectModel(std::istringstream& in) {
        std::string file, name;
        in >> file >> name;
        model_ = Find(file, name);
    }

    void TestLineSphere(std::istringstream& in, const std::string& line) {
        const auto v = Floats(in, 10);
        std::string equals;
        in >> equals;
        const bool hit = sa::TestLineSphere({{v[0], v[1], v[2]}, {v[3], v[4], v[5]}}, {{v[6], v[7], v[8]}, v[9], {}});
        Compare("CCollision::TestLineSphere", line, Rest(in), std::to_string(hit), hit);
    }

    void TestLineOfSight(std::istringstream& in, const std::string& line) {
        std::string flags, equals;
        in >> flags;
        const auto v = Floats(in, 18);
        in >> equals;
        const sa::Matrix matrix{{v[0], v[1], v[2]}, {v[3], v[4], v[5]}, {v[6], v[7], v[8]}, {v[9], v[10], v[11]}};
        const bool hit = sa::TestLineOfSight({{v[12], v[13], v[14]}, {v[15], v[16], v[17]}}, matrix, *model_,
                                             flags[0] == '1', flags[1] == '1', &world_.surfaces);
        Compare("CCollision::TestLineOfSight", line, Rest(in), std::to_string(hit), hit);
    }

    void TestLineTriangle(std::istringstream& in, const std::string& line) {
        std::size_t index;
        std::string equals;
        in >> index;
        const auto v = Floats(in, 6);
        in >> equals;
        sa::CalculateTrianglePlanes(*model_);
        const bool hit = sa::TestLineTriangle({{v[0], v[1], v[2]}, {v[3], v[4], v[5]}}, model_->vertices,
                                              model_->triangles[index], model_->trianglePlanes[index]);
        Compare("CCollision::TestLineTriangle", line, Rest(in), std::to_string(hit), hit);
    }

    std::string content_;
    World world_;
    std::map<std::string, std::vector<sa::ColFileEntry>> files_;
    std::map<std::string, std::int32_t> modelIndices_;
    std::map<std::string, std::map<int, std::vector<std::int32_t>>> expectedSectors_;
    std::map<std::string, int> counts_, hits_, failuresBy_;
    sa::ColModel* model_{};
    bool sectorsChecked_{};
    int entities_{}, failures_{};
};

}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: collision_world_comparison <fixture> <content directory>\n";
        return 2;
    }
    return Comparison(argv[2]).Run(argv[1]);
}
