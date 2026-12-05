#include "WorldHlod.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace sa {

namespace {

std::vector<std::string_view> Split(std::string_view text, char separator) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = text.find(separator, start);
        parts.push_back(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
        if (end == std::string_view::npos) {
            return parts;
        }
        start = end + 1;
    }
}

bool ParseFloat(std::string_view text, float& value) {
    const std::string copy(text);
    char* end = nullptr;
    value = std::strtof(copy.c_str(), &end);
    return !copy.empty() && end == copy.c_str() + copy.size();
}

bool ParseInt(std::string_view text, std::int32_t& value) {
    const std::string copy(text);
    char* end = nullptr;
    const long parsed = std::strtol(copy.c_str(), &end, 10);
    value = static_cast<std::int32_t>(parsed);
    return !copy.empty() && end == copy.c_str() + copy.size();
}

bool ParseFloats(std::string_view text, float* values, std::size_t count) {
    const auto parts = Split(text, ',');
    if (parts.size() != count) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (!ParseFloat(parts[i], values[i])) {
            return false;
        }
    }
    return true;
}

std::int32_t Centimetres(float metres) {
    return static_cast<std::int32_t>(std::lround(static_cast<double>(metres) * 100.0));
}

std::string_view Trim(std::string_view line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) {
        line.remove_suffix(1);
    }
    return line;
}

} // namespace

bool WorldHlod::ParseInstance(std::string_view text, Key& key) {
    const std::size_t at = text.find('@');
    std::int32_t model = 0;
    float position[3]{};
    if (at == std::string_view::npos || !ParseInt(text.substr(0, at), model) ||
        !ParseFloats(text.substr(at + 1), position, 3)) {
        return false;
    }
    key = {model, Centimetres(position[0]), Centimetres(position[1]), Centimetres(position[2])};
    return true;
}

WorldHlod::Key WorldHlod::KeyOf(const RenderEntity& entity) {
    return {entity.model, Centimetres(entity.position.x), Centimetres(entity.position.y),
        Centimetres(entity.position.z)};
}

bool WorldHlod::Load(std::string_view registry, std::string_view lods, std::string* error) {
    cells_.clear();
    instanceCell_.clear();
    lodGroup_.clear();
    lodCells_.clear();
    match_.clear();
    corner_.clear();
    reaches_.clear();
    const auto fail = [&](const std::string& reason) {
        if (error) {
            *error = reason;
        }
        cells_.clear();
        instanceCell_.clear();
        lodGroup_.clear();
        lodCells_.clear();
        return false;
    };
    std::map<std::pair<std::int32_t, std::int32_t>, std::int32_t> cellIndex;
    std::int32_t lineNumber = 0;
    for (std::string_view line : Split(registry, '\n')) {
        ++lineNumber;
        line = Trim(line);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto columns = Split(line, '\t');
        HlodCell cell;
        float box[4]{};
        float pivot[3]{};
        std::int32_t models = 0;
        if (columns.size() < 11 || !ParseInt(columns[0], cell.x) || !ParseInt(columns[1], cell.y) ||
            !ParseInt(columns[3], cell.instances) || !ParseInt(columns[4], models) ||
            !ParseInt(columns[5], cell.sections) || !ParseInt(columns[6], cell.triangles) ||
            !ParseFloats(columns[7], box, 4) || !ParseFloats(columns[8], pivot, 3)) {
            return fail("HlodRegistry.txt line " + std::to_string(lineNumber) + " is malformed");
        }
        cell.mesh = std::string(columns[2]);
        cell.minX = box[0];
        cell.minY = box[1];
        cell.maxX = box[2];
        cell.maxY = box[3];
        cell.pivot = {pivot[0], pivot[1], pivot[2]};
        const auto index = static_cast<std::int32_t>(cells_.size());
        if (!cellIndex.emplace(std::make_pair(cell.x, cell.y), index).second) {
            return fail("HlodRegistry.txt line " + std::to_string(lineNumber) + " repeats a cell");
        }
        for (std::string_view instance : Split(columns[10], ';')) {
            Key key;
            if (!ParseInstance(instance, key)) {
                return fail("HlodRegistry.txt line " + std::to_string(lineNumber) + " has a bad instance");
            }
            instanceCell_[key] = index;
        }
        cells_.push_back(std::move(cell));
    }
    lineNumber = 0;
    for (std::string_view line : Split(lods, '\n')) {
        ++lineNumber;
        line = Trim(line);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto columns = Split(line, '\t');
        Key key;
        if (columns.size() < 2 || !ParseInstance(columns[0], key)) {
            return fail("HlodLods.txt line " + std::to_string(lineNumber) + " is malformed");
        }
        std::vector<std::int32_t> cells;
        bool complete = true;
        for (std::string_view pair : Split(columns[1], ';')) {
            const auto xy = Split(pair, ',');
            std::int32_t x = 0;
            std::int32_t y = 0;
            if (xy.size() != 2 || !ParseInt(xy[0], x) || !ParseInt(xy[1], y)) {
                return fail("HlodLods.txt line " + std::to_string(lineNumber) + " has a bad cell");
            }
            const auto found = cellIndex.find({x, y});
            if (found == cellIndex.end()) {
                complete = false; // a cell the registry lost: keep the LOD
                break;
            }
            cells.push_back(found->second);
        }
        if (complete && !cells.empty()) {
            lodGroup_[key] = static_cast<std::int32_t>(lodCells_.size());
            lodCells_.push_back(std::move(cells));
        }
    }
    fades_.assign(cells_.size(), 0.f);
    covered_.assign(cells_.size(), 0);
    return true;
}

float WorldHlod::CellDistance(std::size_t cell, const Vector3& camera) const {
    const HlodCell& c = cells_[cell];
    const float dx = std::max({c.minX - camera.x, 0.f, camera.x - c.maxX});
    const float dy = std::max({c.minY - camera.y, 0.f, camera.y - c.maxY});
    return std::sqrt(dx * dx + dy * dy);
}

void WorldHlod::UpdateFades(const Vector3& camera, float farClip) {
    for (std::size_t i = 0; i < cells_.size(); ++i) {
        const float distance = CellDistance(i, camera);
        fades_[i] = distance >= farClip ? 0.f : std::clamp((distance - reach_) / band_, 0.f, 1.f);
    }
    std::fill(covered_.begin(), covered_.end(), std::uint8_t{0});
}

void WorldHlod::Forget(std::int32_t entity) {
    if (entity >= 0 && static_cast<std::size_t>(entity) < match_.size()) {
        match_[static_cast<std::size_t>(entity)] = -2;
        corner_[static_cast<std::size_t>(entity)] = -1.f;
        reaches_[static_cast<std::size_t>(entity)] = 0.f;
    }
}

void WorldHlod::Match(std::int32_t entity, const RenderEntity& data) {
    std::int32_t& slot = match_[static_cast<std::size_t>(entity)];
    slot = -1;
    corner_[static_cast<std::size_t>(entity)] = -1.f;
    if (data.removed) {
        return;
    }
    // Looked up in both lists whatever numLodChildren says: it counts the children loaded so far
    // (CFileLoader raises it as each child is created), so a far LOD whose children's stream IPL
    // is not loaded has 0 and would never be recognised. The two lists hold different models.
    const Key key = KeyOf(data);
    if (const auto found = instanceCell_.find(key); found != instanceCell_.end()) {
        slot = found->second;
        if (data.lod < 0 || chain_) {
            const HlodCell& c = cells_[static_cast<std::size_t>(slot)];
            const float dx = std::max(data.position.x - c.minX, c.maxX - data.position.x);
            const float dy = std::max(data.position.y - c.minY, c.maxY - data.position.y);
            corner_[static_cast<std::size_t>(entity)] = std::sqrt(dx * dx + dy * dy);
        }
    } else if (const auto lod = lodGroup_.find(key); lod != lodGroup_.end()) {
        slot = -3 - lod->second;
    } else if (chain_ && data.lod >= 0) {
        uncovered_.push_back(entity); // an HD instance with an SA LOD in no LOD cell: a gap
    }
}

std::int32_t WorldHlod::Hide(const std::vector<RenderEntity>& entities, float* fade, std::size_t count) {
    count = std::min(count, entities.size());
    if (match_.size() < count) {
        match_.resize(count, -2);
        corner_.resize(count, -1.f);
        reaches_.resize(count, 0.f);
    }
    std::int32_t hidden = 0;
    matchedInstances_ = 0;
    matchedLods_ = 0;
    extended_ = 0;
    chainHiddenLods_ = 0;
    const auto opaque = [&](std::int32_t cell) {
        return fades_[static_cast<std::size_t>(cell)] >= 1.f || covered_[static_cast<std::size_t>(cell)] != 0;
    };
    for (std::size_t e = 0; e < count; ++e) {
        if (match_[e] == -2) {
            Match(static_cast<std::int32_t>(e), entities[e]);
        }
        const std::int32_t slot = match_[e];
        bool covered = false;
        float reach = 0.f;
        if (slot >= 0) {
            ++matchedInstances_;
            covered = opaque(slot);
            if (extendReach_ && !covered && corner_[e] >= 0.f) {
                reach = reach_ + band_ + corner_[e];
                ++extended_;
            }
        } else if (slot <= -3) {
            ++matchedLods_;
            covered = true;
            for (const std::int32_t cell : lodCells_[static_cast<std::size_t>(-3 - slot)]) {
                covered = covered && opaque(cell);
            }
            if (chain_ && !covered) {
                covered = true;
                chainHiddenLods_ += fade[e] > 0.f ? 1 : 0;
            }
        }
        reaches_[e] = reach;
        if (covered && fade[e] > 0.f) {
            fade[e] = 0.f;
            ++hidden;
        }
    }
    return hidden;
}

} // namespace sa
