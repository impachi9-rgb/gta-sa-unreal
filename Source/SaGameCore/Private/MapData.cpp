#include "MapData.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace sa {
namespace {

std::vector<std::string_view> Lines(std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        lines.push_back(text.substr(start, end - start));
        if (end == text.size()) {
            break;
        }
        start = end + 1;
    }
    return lines;
}

std::vector<std::string> Tokens(std::string_view line) {
    std::vector<std::string> tokens;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && line[i] == ' ') {
            ++i;
        }
        const std::size_t start = i;
        while (i < line.size() && line[i] != ' ') {
            ++i;
        }
        if (i > start) {
            tokens.emplace_back(line.substr(start, i - start));
        }
    }
    return tokens;
}

// sscanf %d / %f on one whitespace-separated field: a numeric prefix is required.
bool Int(const std::string& token, std::int32_t& out) {
    char* end = nullptr;
    const long value = std::strtol(token.c_str(), &end, 10);
    if (end == token.c_str()) {
        return false;
    }
    out = static_cast<std::int32_t>(value);
    return true;
}

bool UInt(const std::string& token, std::uint32_t& out) {
    std::int32_t value = 0;
    if (!Int(token, value)) {
        return false;
    }
    out = static_cast<std::uint32_t>(value);
    return true;
}

bool Float(const std::string& token, float& out) {
    char* end = nullptr;
    const float value = std::strtof(token.c_str(), &end);
    if (end == token.c_str()) {
        return false;
    }
    out = value;
    return true;
}

// Counts how many leading conversions of a sscanf format succeed ('d', 'f', 's').
std::size_t Scan(const std::vector<std::string>& tokens, std::string_view format, std::int32_t* ints,
                 float* floats, std::string* strings) {
    std::size_t done = 0;
    std::size_t i = 0, f = 0, s = 0;
    for (std::size_t index = 0; index < format.size(); ++index) {
        if (index >= tokens.size()) {
            break;
        }
        const auto& token = tokens[index];
        bool ok = false;
        switch (format[index]) {
        case 'd':
            ok = Int(token, ints[i++]);
            break;
        case 'f':
            ok = Float(token, floats[f++]);
            break;
        default:
            strings[s++] = token;
            ok = true;
            break;
        }
        if (!ok) {
            break;
        }
        ++done;
    }
    return done;
}

std::string Upper(std::string_view text) {
    std::string result(text);
    for (auto& c : result) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return result;
}

std::string Lower(std::string_view text) {
    std::string result(text);
    for (auto& c : result) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return result;
}

bool StartsWith(std::string_view line, std::string_view prefix) {
    return line.substr(0, prefix.size()) == prefix;
}

// 0x5B3C60
bool LoadObject(const std::vector<std::string>& t, IdeModel& model) {
    std::int32_t ints[4]{};
    float floats[3]{};
    std::string strings[2];
    model.kind = IdeKind::Object;
    if (Scan(t, "dssfd", ints, floats, strings) == 5 && floats[0] >= 4.0f) {
        model.id = ints[0];
        model.drawDistance = floats[0];
        model.flags = static_cast<std::uint32_t>(ints[1]);
    } else {
        if (Scan(t, "dssd", ints, floats, strings) != 4) {
            return false;
        }
        model.id = ints[0];
        switch (ints[1]) {
        case 1:
            if (Scan(t, "dssdfd", ints, floats, strings) < 5) {
                return false;
            }
            model.flags = static_cast<std::uint32_t>(ints[2]);
            break;
        case 2:
            if (Scan(t, "dssdffd", ints, floats, strings) != 7) {
                return false;
            }
            model.flags = static_cast<std::uint32_t>(ints[2]);
            break;
        case 3:
            if (Scan(t, "dssdfffd", ints, floats, strings) != 8) {
                return false;
            }
            model.flags = static_cast<std::uint32_t>(ints[2]);
            break;
        default:
            // The exe leaves the draw distance and flags of the first scan.
            Scan(t, "dssfd", ints, floats, strings);
            model.flags = static_cast<std::uint32_t>(ints[1]);
            model.name = strings[0];
            model.txd = strings[1];
            model.drawDistance = floats[0];
            return true;
        }
        model.drawDistance = floats[0];
    }
    model.name = strings[0];
    model.txd = strings[1];
    return true;
}

// 0x5B3DE0
bool LoadTimeObject(const std::vector<std::string>& t, IdeModel& model) {
    std::int32_t ints[4]{};
    float floats[3]{};
    std::string strings[2];
    model.kind = IdeKind::TimeObject;
    std::int32_t flags = 0, on = 0, off = 0;
    if (Scan(t, "dssfddd", ints, floats, strings) == 7 && floats[0] >= 4.0f) {
        model.id = ints[0];
        flags = ints[1];
        on = ints[2];
        off = ints[3];
    } else {
        if (Scan(t, "dssd", ints, floats, strings) != 4) {
            return false;
        }
        model.id = ints[0];
        const std::int32_t count = ints[1];
        std::int32_t rest[6]{};
        if (count == 1 && Scan(t, "dssdfddd", rest, floats, strings) == 8) {
            flags = rest[2];
            on = rest[3];
            off = rest[4];
        } else if (count == 2 && Scan(t, "dssdffddd", rest, floats, strings) == 9) {
            flags = rest[2];
            on = rest[3];
            off = rest[4];
        } else if (count == 3 && Scan(t, "dssdfffddd", rest, floats, strings) == 10) {
            flags = rest[2];
            on = rest[3];
            off = rest[4];
        } else {
            return false;
        }
    }
    model.name = strings[0];
    model.txd = strings[1];
    model.drawDistance = floats[0];
    model.flags = static_cast<std::uint32_t>(flags);
    model.timeOn = static_cast<std::uint8_t>(on);
    model.timeOff = static_cast<std::uint8_t>(off);
    return true;
}

// 0x5B40C0
bool LoadAnimatedClumpObject(const std::vector<std::string>& t, IdeModel& model) {
    std::int32_t ints[2]{};
    float floats[1]{2000.0f};
    std::string strings[3];
    if (Scan(t, "dsssfd", ints, floats, strings) != 6) {
        return false;
    }
    model.kind = IdeKind::AnimatedObject;
    model.id = ints[0];
    model.name = strings[0];
    model.txd = strings[1];
    model.anim = strings[2];
    model.drawDistance = floats[0];
    model.flags = static_cast<std::uint32_t>(ints[1]);
    return true;
}

template <typename T>
bool Read(std::span<const std::uint8_t> data, std::size_t offset, T& out) {
    if (offset + sizeof(T) > data.size()) {
        return false;
    }
    std::memcpy(&out, data.data() + offset, sizeof(T));
    return true;
}

bool ParseBinaryIpl(std::span<const std::uint8_t> data, IplFile& out, std::string* error) {
    std::uint32_t numInst = 0, numCars = 0, instOffset = 0, carsOffset = 0;
    if (data.size() < 0x4C || !Read(data, 4, numInst) || !Read(data, 20, numCars) || !Read(data, 28, instOffset) ||
        !Read(data, 60, carsOffset)) {
        if (error) {
            *error = "truncated binary IPL header";
        }
        return false;
    }
    if (static_cast<std::uint64_t>(instOffset) + std::uint64_t{numInst} * 40 > data.size() ||
        static_cast<std::uint64_t>(carsOffset) + std::uint64_t{numCars} * 48 > data.size()) {
        if (error) {
            *error = "truncated binary IPL sections";
        }
        return false;
    }
    out.instances.reserve(numInst);
    for (std::uint32_t i = 0; i < numInst; ++i) {
        const std::size_t o = instOffset + std::size_t{i} * 40;
        IplInstance inst;
        Read(data, o, inst.position);
        Read(data, o + 12, inst.qx);
        Read(data, o + 16, inst.qy);
        Read(data, o + 20, inst.qz);
        Read(data, o + 24, inst.qw);
        Read(data, o + 28, inst.model);
        Read(data, o + 32, inst.flags);
        Read(data, o + 36, inst.lodIndex);
        out.instances.push_back(inst);
    }
    for (std::uint32_t i = 0; i < numCars; ++i) {
        const std::size_t o = carsOffset + std::size_t{i} * 48;
        IplCarGenerator car;
        Read(data, o, car.position);
        Read(data, o + 12, car.angle);
        Read(data, o + 16, car.model);
        Read(data, o + 20, car.primaryColour);
        Read(data, o + 24, car.secondaryColour);
        Read(data, o + 28, car.flags);
        Read(data, o + 32, car.alarmChance);
        Read(data, o + 36, car.doorLockChance);
        Read(data, o + 40, car.minDelay);
        Read(data, o + 44, car.maxDelay);
        out.carGenerators.push_back(car);
    }
    return true;
}

}

std::string LoadLine(std::string_view line) {
    std::string result;
    result.reserve(line.size());
    for (char c : line) {
        result.push_back(static_cast<unsigned char>(c) < ' ' || c == ',' ? ' ' : c);
    }
    const auto first = result.find_first_not_of(' ');
    return first == std::string::npos ? std::string{} : result.substr(first);
}

std::vector<LevelDirective> ParseLevelFile(std::string_view text) {
    std::vector<LevelDirective> result;
    for (const auto raw : Lines(text)) {
        const std::string line = LoadLine(raw);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const auto tokens = Tokens(line);
        if (tokens.size() < 2) {
            continue;
        }
        LevelDirective directive{Upper(tokens[0]), tokens[1]};
        if (directive.keyword == "COLFILE" && tokens.size() >= 3) {
            directive.path = tokens[2];
        }
        result.push_back(std::move(directive));
    }
    return result;
}

void ParseIde(std::string_view text, std::vector<IdeModel>& models) {
    enum class Section { None, Objs, Tobj, Anim, Other } section = Section::None;
    for (const auto raw : Lines(text)) {
        const std::string line = LoadLine(raw);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        if (section == Section::None) {
            if (StartsWith(line, "objs")) {
                section = Section::Objs;
            } else if (StartsWith(line, "tobj")) {
                section = Section::Tobj;
            } else if (StartsWith(line, "anim")) {
                section = Section::Anim;
            } else {
                section = Section::Other;
            }
            continue;
        }
        if (StartsWith(line, "end")) {
            section = Section::None;
            continue;
        }
        const auto tokens = Tokens(line);
        IdeModel model;
        bool ok = false;
        switch (section) {
        case Section::Objs:
            ok = LoadObject(tokens, model);
            break;
        case Section::Tobj:
            ok = LoadTimeObject(tokens, model);
            break;
        case Section::Anim:
            ok = LoadAnimatedClumpObject(tokens, model);
            break;
        default:
            break;
        }
        if (ok) {
            models.push_back(std::move(model));
        }
    }
}

void LinkTimeModels(std::vector<IdeModel>& models) {
    std::unordered_map<std::string, std::size_t> registered;
    for (std::size_t index = 0; index < models.size(); ++index) {
        auto& model = models[index];
        registered[Upper(model.name)] = index;
        if (model.kind != IdeKind::TimeObject) {
            continue;
        }
        std::string other = model.name;
        if (const auto night = other.find("_nt"); night != std::string::npos) {
            other.replace(night, 3, "_dy");
        } else if (const auto day = other.find("_dy"); day != std::string::npos) {
            other.replace(day, 3, "_nt");
        } else {
            continue;
        }
        const auto found = registered.find(Upper(other));
        if (found == registered.end() || models[found->second].kind != IdeKind::TimeObject) {
            continue;
        }
        model.otherTimeModel = models[found->second].id;
        models[found->second].otherTimeModel = model.id;
    }
}

bool ParseIpl(std::span<const std::uint8_t> data, IplFile& out, std::string* error) {
    out = {};
    if (data.size() >= 4 && std::memcmp(data.data(), "bnry", 4) == 0) {
        out.binary = true;
        return ParseBinaryIpl(data, out, error);
    }
    const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
    enum class Section { None, Inst, Enex, Cars, Grge, Other } section = Section::None;
    for (const auto raw : Lines(text)) {
        const std::string line = LoadLine(raw);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        if (section == Section::None) {
            section = StartsWith(line, "inst") ? Section::Inst
                    : StartsWith(line, "enex") ? Section::Enex
                    : StartsWith(line, "cars") ? Section::Cars
                    : StartsWith(line, "grge") ? Section::Grge
                                               : Section::Other;
            continue;
        }
        if (StartsWith(line, "end")) {
            section = Section::None;
            continue;
        }
        if (section == Section::Grge) {
            out.garages.push_back(line);
            continue;
        }
        const auto t = Tokens(line);
        if (section == Section::Inst) {
            // LoadObjectInstance (0x538690): "%d %s %d %f %f %f %f %f %f %f %d".
            std::int32_t ints[3]{};
            float f[7]{};
            std::string name[1];
            if (Scan(t, "dsdfffffffd", ints, f, name) != 11) {
                continue;
            }
            IplInstance inst;
            inst.model = ints[0];
            inst.flags = static_cast<std::uint32_t>(ints[1]);
            inst.position = {f[0], f[1], f[2]};
            inst.qx = f[3];
            inst.qy = f[4];
            inst.qz = f[5];
            inst.qw = f[6];
            inst.lodIndex = ints[2];
            out.instances.push_back(inst);
        } else if (section == Section::Enex) {
            // LoadEntryExit: 11 floats, area, flags, the quoted name, then four integers.
            std::int32_t ints[6]{};
            float f[11]{};
            std::string name[1];
            if (Scan(t, "fffffffffffdds", ints, f, name) != 14) {
                continue;
            }
            IplEntryExit enex;
            enex.enter = {f[0], f[1], f[2]};
            enex.enterAngle = f[3];
            enex.rangeX = f[4];
            enex.rangeY = f[5];
            enex.unused = f[6];
            enex.exit = {f[7], f[8], f[9]};
            enex.exitAngle = f[10];
            enex.area = ints[0];
            enex.flags = static_cast<std::uint32_t>(ints[1]);
            std::string quoted = name[0];
            quoted.erase(std::remove(quoted.begin(), quoted.end(), '"'), quoted.end());
            enex.name = quoted;
            std::uint32_t tail[4]{0, 2, 0, 24};
            for (std::size_t i = 0; i < 4 && 14 + i < t.size(); ++i) {
                UInt(t[14 + i], tail[i]);
            }
            enex.skyColour = tail[0];
            enex.numPeds = tail[1];
            enex.timeOn = tail[2];
            enex.timeOff = tail[3];
            out.entryExits.push_back(std::move(enex));
        } else if (section == Section::Cars) {
            std::int32_t ints[8]{};
            float f[4]{};
            if (Scan(t, "ffffdddddddd", ints, f, nullptr) != 12) {
                continue;
            }
            IplCarGenerator car;
            car.position = {f[0], f[1], f[2]};
            car.angle = f[3];
            car.model = ints[0];
            car.primaryColour = ints[1];
            car.secondaryColour = ints[2];
            car.flags = static_cast<std::uint32_t>(ints[3]);
            car.alarmChance = ints[4];
            car.doorLockChance = ints[5];
            car.minDelay = ints[6];
            car.maxDelay = ints[7];
            out.carGenerators.push_back(car);
        }
    }
    return true;
}

bool IsIplInterior(std::string_view baseName) {
    static constexpr std::string_view kInteriors[] = {"gen_int1", "gen_int2", "gen_int3", "gen_int4", "gen_int5",
                                                      "gen_intb", "savehous", "stadint",  "int_la",   "int_sf",
                                                      "int_veg",  "int_cont", "levelmap"};
    const std::string lower = Lower(baseName);
    return std::find(std::begin(kInteriors), std::end(kInteriors), lower) != std::end(kInteriors);
}

std::string IplBaseName(std::string_view path) {
    const auto slash = path.find_last_of("/\\");
    std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
    const auto dot = name.find('.');
    if (dot != std::string_view::npos) {
        name = name.substr(0, dot);
    }
    return Lower(name);
}

}
