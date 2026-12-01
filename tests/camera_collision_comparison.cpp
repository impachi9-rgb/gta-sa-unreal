#include "CameraCollision.h"
#include "CollisionWorld.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// Compares sa::CameraCollision with BuildCacheOfCameraCollision (0x41AC40) and
// CameraConeCastVsWorldCollision (0x41B000) of gta_sa.exe 1.0 US run in Unicorn over the
// player's map (tools/prepare_camera_collision_oracle.py). Arguments: fixture, content.
namespace {

constexpr std::uint32_t kSentinel = 0x7FC0DEAD;

float Float(const std::string& hex) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
}

std::string Hex(std::uint32_t value) {
    std::ostringstream text;
    text << std::hex;
    text.width(8);
    text.fill('0');
    text << value;
    return text.str();
}

std::string ReadText(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

std::string Rest(std::istringstream& in) {
    std::string rest;
    std::getline(in, rest);
    const auto first = rest.find_first_not_of(' ');
    const auto last = rest.find_last_not_of(' ');
    return first == std::string::npos ? std::string{} : rest.substr(first, last - first + 1);
}

class Comparison {
public:
    explicit Comparison(std::string content) : content_(std::move(content)), cast_(world_) {}

    int Run(const std::string& fixturePath) {
        std::ifstream fixture(fixturePath);
        std::string line;
        while (std::getline(fixture, line)) {
            std::istringstream in(line);
            std::string kind;
            in >> kind;
            if (kind == "e") Entity(in);
            else if (kind == "build" || kind == "cone") Case(kind, in, line);
            else if (kind == "axis") Axis(in, line);
            else Fail("unknown line", line, "");
        }
        for (const auto& [name, count] : counts_) {
            std::cout << name << ": " << count << " compared, " << hits_[name] << " hits, " << failuresBy_[name]
                      << " mismatches\n";
        }
        std::cout << entities_ << " entities, " << failures_ << " mismatches\n";
        return failures_ || counts_.size() < 6 ? 1 : 0;
    }

private:
    // GetPrincipleAxis (0x4156D0) on a normal: "axis x y z = axis".
    void Axis(std::istringstream& in, const std::string& line) {
        std::string x, y, z, equals;
        int expected = -1;
        in >> x >> y >> z >> equals >> expected;
        const int actual = sa::GetPrincipleAxis({Float(x), Float(y), Float(z)});
        ++counts_["axis"];
        if (actual != expected) {
            Fail("axis", line, std::to_string(actual));
        }
    }

    void Fail(const std::string& what, const std::string& line, const std::string& port) {
        if (++failuresBy_[what] <= 3) {
            std::cerr << what << ": " << line << "\n  port: " << port << '\n';
        }
        ++failures_;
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

    void Entity(std::istringstream& in) {
        std::string kind, file, name, token;
        int uses, door, avoid;
        in >> kind >> file >> name >> uses >> door >> avoid;
        std::vector<float> v;
        while (v.size() < 12 && in >> token) v.push_back(Float(token));
        const auto key = file + '/' + name;
        auto found = modelIndices_.find(key);
        if (found == modelIndices_.end()) {
            found = modelIndices_.emplace(key, world_.AddModel(*Find(file, name))).first;
        }
        sa::CollisionWorld::Building entity;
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

    void Case(const std::string& kind, std::istringstream& in, const std::string& line) {
        std::string group, flags, extra, token, equals;
        int ignore, colvars;
        in >> group >> ignore >> colvars >> flags >> extra;
        std::vector<float> v;
        while (v.size() < 8 && in >> token) v.push_back(Float(token));
        in >> equals;
        const std::string expected = Rest(in);

        world_.ignoreEntity = ignore;
        world_.cameraCollisionVars = static_cast<std::uint8_t>(colvars);
        cast_.collideWithVehicles = flags[0] == '1';
        cast_.collideWithObjects = flags[1] == '1';
        cast_.collideWithBuildings = flags[2] == '1';
        cast_.extraEntitiesToIgnore.clear();
        if (extra != "-") {
            std::istringstream list(extra);
            std::string item;
            while (std::getline(list, item, ',')) cast_.extraEntitiesToIgnore.push_back(std::stoi(item));
        }
        const sa::ColSphere lookAt{{v[0], v[1], v[2]}, v[3], {0, 0, 0xFF, 0}};
        const sa::ColSphere camera{{v[4], v[5], v[6]}, v[3], {0, 0, 0xFF, 0}};
        std::ostringstream actual;
        bool hit;
        if (kind == "build") {
            hit = cast_.BuildCacheOfCameraCollision(lookAt, camera);
            actual << int(hit) << ' ' << cast_.left << ' ' << cast_.bottom << ' ' << cast_.right << ' ' << cast_.top
                   << ' ' << cast_.CacheCount();
            for (std::int32_t i = 0; i < cast_.CacheCount(); ++i) {
                const auto& entry = cast_.BuiltCache()[static_cast<std::size_t>(i)];
                const int item = entry.type == sa::CameraColCacheEntry::Triangle ? entry.triangle
                                 : entry.type == sa::CameraColCacheEntry::Sphere ? entry.sphere
                                 : entry.type == sa::CameraColCacheEntry::Box    ? entry.box
                                                                                 : 0;
                actual << ' ' << int(entry.type) << ':' << entry.entity << ':' << item;
            }
        } else {
            float distance = std::bit_cast<float>(kSentinel);
            hit = cast_.CameraConeCastVsWorldCollision(lookAt, camera, distance, v[7]);
            actual << int(hit) << ' ' << Hex(std::bit_cast<std::uint32_t>(distance)) << ' '
                   << Hex(hit ? std::bit_cast<std::uint32_t>(cast_.LastRadiusUsed()) : kSentinel);
        }
        const std::string what = kind + ' ' + group;
        ++counts_[what];
        hits_[what] += hit;
        if (actual.str() != expected) {
            Fail(what, line, actual.str());
        }
    }

    std::string content_;
    sa::CollisionWorld world_;
    sa::CameraCollision cast_;
    std::map<std::string, std::vector<sa::ColFileEntry>> files_;
    std::map<std::string, std::int32_t> modelIndices_;
    std::map<std::string, int> counts_, hits_, failuresBy_;
    int failures_{};
    int entities_{};
};

}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: camera_collision_comparison <fixture> <content directory>\n";
        return 2;
    }
    Comparison comparison(argv[2]);
    return comparison.Run(argv[1]);
}
