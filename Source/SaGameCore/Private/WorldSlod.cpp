#include "WorldSlod.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <tuple>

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

std::string_view Trim(std::string_view line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) {
        line.remove_suffix(1);
    }
    return line;
}

bool Inside(float x, float y, const SlodCell& cell) {
    return x >= cell.minX && x < cell.maxX && y >= cell.minY && y < cell.maxY;
}

} // namespace

bool WorldSlod::Load(std::string_view registry, std::string* error) {
    cells_.clear();
    const auto fail = [&](const std::string& reason) {
        if (error) {
            *error = reason;
        }
        cells_.clear();
        return false;
    };
    std::map<std::tuple<std::int32_t, std::int32_t, std::int32_t>, std::size_t> seen;
    std::int32_t lineNumber = 0;
    for (std::string_view line : Split(registry, '\n')) {
        ++lineNumber;
        line = Trim(line);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto columns = Split(line, '\t');
        SlodCell cell;
        float box[4]{};
        float pivot[3]{};
        const std::string where = "SlodRegistry.txt line " + std::to_string(lineNumber);
        if (columns.size() < 12 || !ParseInt(columns[0], cell.level) || !ParseInt(columns[1], cell.x) ||
            !ParseInt(columns[2], cell.y) || !ParseFloats(columns[5], box, 4) || !ParseFloats(columns[6], pivot, 3) ||
            !ParseInt(columns[7], cell.instances) || !ParseInt(columns[8], cell.shellTriangles) ||
            !ParseInt(columns[9], cell.cutoutTriangles) || !ParseInt(columns[10], cell.cutoutSections) ||
            !ParseInt(columns[11], cell.textureKb)) {
            return fail(where + " is malformed");
        }
        if (cell.level < 1 || cell.level > kLevels) {
            return fail(where + " has level " + std::to_string(cell.level));
        }
        if (!(box[0] < box[2] && box[1] < box[3])) {
            return fail(where + " has an empty box");
        }
        cell.shell = columns[3] == "-" ? std::string() : std::string(columns[3]);
        cell.cutouts = columns[4] == "-" ? std::string() : std::string(columns[4]);
        if (cell.shell.empty() && cell.cutouts.empty()) {
            return fail(where + " has no mesh");
        }
        cell.minX = box[0];
        cell.minY = box[1];
        cell.maxX = box[2];
        cell.maxY = box[3];
        cell.pivot = {pivot[0], pivot[1], pivot[2]};
        if (!seen.emplace(std::make_tuple(cell.level, cell.x, cell.y), cells_.size()).second) {
            return fail(where + " repeats a cell");
        }
        cells_.push_back(std::move(cell));
    }
    fades_.assign(cells_.size(), 0.f);
    covered_.assign(cells_.size(), 0);
    lodChildren_.assign(cells_.size(), {});
    slodChildren_.assign(cells_.size(), {});
    for (std::size_t parent = 0; parent < cells_.size(); ++parent) {
        for (std::size_t child = 0; child < cells_.size(); ++child) {
            const SlodCell& c = cells_[child];
            if (c.level < cells_[parent].level &&
                Inside((c.minX + c.maxX) * 0.5f, (c.minY + c.maxY) * 0.5f, cells_[parent])) {
                slodChildren_[parent].push_back(static_cast<std::int32_t>(child));
            }
        }
    }
    return true;
}

void WorldSlod::Bind(const std::vector<HlodCell>& lodCells) {
    lodChildren_.assign(cells_.size(), {});
    for (std::size_t parent = 0; parent < cells_.size(); ++parent) {
        for (std::size_t child = 0; child < lodCells.size(); ++child) {
            const HlodCell& c = lodCells[child];
            if (Inside((c.minX + c.maxX) * 0.5f, (c.minY + c.maxY) * 0.5f, cells_[parent])) {
                lodChildren_[parent].push_back(static_cast<std::int32_t>(child));
            }
        }
    }
    lodCovered_.assign(lodCells.size(), 0);
}

void WorldSlod::SetReach(std::int32_t level, float reach, float band) {
    if (level < 1 || level > kLevels) {
        return;
    }
    reach_[level - 1] = reach;
    band_[level - 1] = band > 0.f ? band : 1.f;
}

float WorldSlod::Reach(std::int32_t level) const {
    return level >= 1 && level <= kLevels ? reach_[level - 1] : 0.f;
}

float WorldSlod::Band(std::int32_t level) const {
    return level >= 1 && level <= kLevels ? band_[level - 1] : 1.f;
}

float WorldSlod::CellDistance(std::size_t cell, const Vector3& camera) const {
    const SlodCell& c = cells_[cell];
    const float dx = std::max({c.minX - camera.x, 0.f, camera.x - c.maxX});
    const float dy = std::max({c.minY - camera.y, 0.f, camera.y - c.maxY});
    return std::sqrt(dx * dx + dy * dy);
}

void WorldSlod::UpdateFades(const Vector3& camera, float farClip) {
    for (std::size_t i = 0; i < cells_.size(); ++i) {
        const float distance = CellDistance(i, camera);
        const std::int32_t level = cells_[i].level;
        fades_[i] = distance >= farClip ? 0.f
            : std::clamp((distance - reach_[level - 1]) / band_[level - 1], 0.f, 1.f);
    }
}

void WorldSlod::Resolve(std::size_t lodCellCount) {
    covered_.assign(cells_.size(), 0);
    if (lodCovered_.size() != lodCellCount) {
        lodCovered_.assign(lodCellCount, 0);
    } else {
        std::fill(lodCovered_.begin(), lodCovered_.end(), std::uint8_t{0});
    }
    for (std::size_t parent = 0; parent < cells_.size(); ++parent) {
        if (fades_[parent] < 1.f) {
            continue;
        }
        for (const std::int32_t child : slodChildren_[parent]) {
            covered_[static_cast<std::size_t>(child)] = 1;
        }
        for (const std::int32_t child : lodChildren_[parent]) {
            if (static_cast<std::size_t>(child) < lodCovered_.size()) {
                lodCovered_[static_cast<std::size_t>(child)] = 1;
            }
        }
    }
    coveredLodCells_ = static_cast<std::int32_t>(std::count(lodCovered_.begin(), lodCovered_.end(), std::uint8_t{1}));
}

} // namespace sa
