#include "ObjectData.h"

#include <cctype>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace sa {
namespace {

bool ParseFloat(const std::string& text, float& out) {
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str()) {
        return false;
    }
    out = static_cast<float>(value); // sscanf %f stores a float
    return true;
}

bool ParseInt(const std::string& text, int& out) {
    char* end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (end == text.c_str()) {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

}

std::unordered_map<std::string, PedObjectInfo> LoadObjectData(std::string_view text) {
    std::unordered_map<std::string, PedObjectInfo> rows;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string line(text.substr(start, end - start));
        start = end + 1;
        for (char& c : line) {
            if (c == ',' || static_cast<unsigned char>(c) < 32) {
                c = ' ';
            }
        }
        const std::size_t first = line.find_first_not_of(' ');
        if (first == std::string::npos || line[first] == ';') {
            continue;
        }
        if (line[first] == '*') {
            break;
        }
        if (line[first] == '#') {
            continue;
        }
        std::istringstream words(line);
        std::vector<std::string> fields;
        for (std::string word; words >> word;) {
            fields.push_back(word);
        }
        if (fields.size() < 13) {
            continue;
        }
        float numbers[7];
        int integers[5];
        bool valid = true;
        for (int i = 0; i < 7 && valid; ++i) {
            valid = ParseFloat(fields[1 + i], numbers[i]);
        }
        for (int i = 0; i < 5 && valid; ++i) {
            valid = ParseInt(fields[8 + i], integers[i]);
        }
        if (!valid) {
            continue;
        }
        PedObjectInfo info;
        info.mass = numbers[0];
        info.turnMass = numbers[1];
        info.airResistance = numbers[2];
        info.elasticity = numbers[3];
        info.buoyancy = (100.0f / numbers[4]) * (info.mass / 125.0f);
        info.uprootLimit = numbers[5];
        info.colDamageMultiplier = numbers[6];
        info.colDamageEffect = static_cast<std::uint8_t>(integers[0]);
        info.specialColResponseCase = static_cast<std::uint8_t>(integers[1]);
        info.cameraAvoid = static_cast<std::uint8_t>(integers[2]);
        info.causesExplosion = static_cast<std::uint8_t>(integers[3]);
        info.fxType = static_cast<std::uint8_t>(integers[4]);
        // The rest of the sscanf format, "%f %f %f %s %f %f %f %f %f %d %d": it stops at the
        // first field that does not convert and leaves the record's later fields zero.
        {
            std::size_t next = 13;
            float* const offsets[] = {&info.fxOffset.x, &info.fxOffset.y, &info.fxOffset.z};
            bool more = true;
            for (float* target : offsets) {
                more = more && next < fields.size() && ParseFloat(fields[next], *target);
                next += more ? 1 : 0;
            }
            if (more && next < fields.size()) {
                info.fxName = fields[next++];
                float* const tail[] = {&info.smashMultiplier, &info.breakVelocity.x, &info.breakVelocity.y,
                                       &info.breakVelocity.z, &info.breakVelocityRand};
                for (float* target : tail) {
                    more = more && next < fields.size() && ParseFloat(fields[next], *target);
                    next += more ? 1 : 0;
                }
                int value = 0;
                if (more && next < fields.size() && ParseInt(fields[next], value)) {
                    info.gunBreakMode = value;
                    ++next;
                    if (next < fields.size() && ParseInt(fields[next], value)) {
                        info.sparksOnImpact = value;
                    }
                }
            }
        }
        if (info.mass == 99999.0f && info.colDamageMultiplier == 1.0f && integers[0] == 0 &&
            (integers[1] == 0 || integers[1] == 4)) {
            PedObjectInfo standard; // the default record
            standard.specialColResponseCase = static_cast<std::uint8_t>(integers[1]);
            standard.cameraAvoid = integers[2] != 0 ? 1 : 0;
            info = standard;
        }
        std::string name = fields[0];
        for (char& c : name) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        rows.emplace(std::move(name), info);
    }
    return rows;
}

}
