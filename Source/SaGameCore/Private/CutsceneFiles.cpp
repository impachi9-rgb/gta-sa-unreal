#include "Cutscene.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstring>

namespace sa {

namespace {

// CFileLoader::LoadLine (0x536FE0 for a buffer, 0x536F80 for a file): '\r' dropped, ',' and
// characters below ' ' become spaces, leading spaces and tabs skipped (FindFirstNonNullOrWS).
// The file variant reads at most 511 characters per call; a longer line continues as the next
// line, which the cutscene files never need.
std::vector<std::string> SanitisedLines(std::string_view text) {
    std::vector<std::string> lines;
    std::size_t at = 0;
    while (at < text.size() && text[at]) {
        std::string line;
        for (; at < text.size() && text[at] && text[at] != '\n'; ++at) {
            const char c = text[at];
            if (c == '\r') {
                continue;
            }
            line.push_back(static_cast<unsigned char>(c) < ' ' || c == ',' ? ' ' : c);
        }
        ++at;
        std::size_t first = 0;
        while (first < line.size() && (line[first] == ' ' || line[first] == '\t')) {
            ++first;
        }
        lines.push_back(line.substr(first));
    }
    return lines;
}

std::vector<std::string> Tokens(std::string_view line, std::string_view delimiters) {
    std::vector<std::string> out;
    std::size_t at = 0;
    while (at < line.size()) {
        at = line.find_first_not_of(delimiters, at);
        if (at == std::string_view::npos) {
            break;
        }
        const std::size_t end = line.find_first_of(delimiters, at);
        out.emplace_back(line.substr(at, end == std::string_view::npos ? std::string_view::npos : end - at));
        at = end == std::string_view::npos ? line.size() : end;
    }
    return out;
}

bool ParseInt(const std::string& token, std::int32_t& out) {
    const char* begin = token.data();
    if (*begin == '+') {
        ++begin;
    }
    return std::from_chars(begin, token.data() + token.size(), out).ec == std::errc{};
}

// atof (0x823CEE) and sscanf "%f": the longest decimal prefix, as a double stored to float.
float ParseFloat(const std::string& token) {
    double value = 0.0;
    const char* begin = token.data();
    if (*begin == '+') {
        ++begin;
    }
    std::from_chars(begin, token.data() + token.size(), value);
    return static_cast<float>(value);
}

std::string Lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string Upper(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return text;
}

bool Fail(std::string* error, std::string message) {
    if (error) {
        *error = std::move(message);
    }
    return false;
}

}

bool ParseCutsceneFile(std::string_view text, CutsceneFile& out, std::string* error) {
    enum Section { None, Info, Model, Text, Uncompress, Attach, Remove, Peffect, Extracol, Motion };
    static constexpr struct {
        std::string_view name;
        Section section;
    } kSections[] = {{"info", Info}, {"model", Model}, {"text", Text}, {"uncompress", Uncompress},
        {"attach", Attach}, {"remove", Remove}, {"peffect", Peffect}, {"extracol", Extracol}, {"motion", Motion}};
    out = CutsceneFile{};
    Section section = None;
    bool extraColourSet = false;
    int lineNumber = 0;
    for (const std::string& line : SanitisedLines(text)) {
        ++lineNumber;
        const auto bad = [&](const char* what) {
            return Fail(error, "line " + std::to_string(lineNumber) + ": " + what);
        };
        if (line.empty()) {
            continue;
        }
        if (line.starts_with("end")) {
            section = None;
            continue;
        }
        const std::vector<std::string> tokens = Tokens(line, " ");
        switch (section) {
        case None:
            for (const auto& entry : kSections) {
                if (line.starts_with(entry.name)) {
                    section = entry.section;
                    break;
                }
            }
            if (section == None) {
                return bad("unknown section");
            }
            break;
        case Motion:
            break;
        case Info:
            // "offset x y z"; the exe asserts on anything else.
            if (!line.starts_with("offset") || tokens.size() < 4) {
                return bad("info needs offset x y z");
            }
            out.hasOffset = true;
            out.offset = {ParseFloat(tokens[1]), ParseFloat(tokens[2]), ParseFloat(tokens[3])};
            break;
        case Model: {
            // strtok(", "): the first token is ignored, then the model and one or more clips.
            if (tokens.size() < 3) {
                return bad("model needs a number, a name and a clip");
            }
            const std::string model = Lower(tokens[1]);
            for (std::size_t i = 2; i < tokens.size(); ++i) {
                out.models.push_back({model, Lower(tokens[i]), i != 2});
            }
            break;
        }
        case Text: {
            std::int32_t start = 0, duration = 0;
            if (tokens.size() < 3 || !ParseInt(tokens[0], start) || !ParseInt(tokens[1], duration)) {
                return bad("text needs start, duration and key");
            }
            out.texts.push_back({start, duration, Upper(tokens[2])});
            break;
        }
        case Uncompress:
            out.uncompressed.push_back(tokens[0]);
            break;
        case Attach: {
            CutsceneAttachment a;
            if (tokens.size() < 3 || !ParseInt(tokens[0], a.pedObject) || !ParseInt(tokens[1], a.attachmentObject) ||
                !ParseInt(tokens[2], a.boneId)) {
                return bad("attach needs three numbers");
            }
            out.attachments.push_back(a);
            break;
        }
        case Remove:
            if (tokens.size() < 4) {
                return bad("remove needs x y z model");
            }
            out.removals.push_back({{ParseFloat(tokens[0]), ParseFloat(tokens[1]), ParseFloat(tokens[2])}, tokens[3]});
            break;
        case Peffect: {
            CutsceneParticleEffect e;
            if (tokens.size() < 11 || !ParseInt(tokens[1], e.startTime) || !ParseInt(tokens[2], e.endTime) ||
                !ParseInt(tokens[3], e.objectId)) {
                return bad("peffect needs 11 fields");
            }
            e.effectName = tokens[0];
            e.objectPart = tokens[4];
            e.position = {ParseFloat(tokens[5]), ParseFloat(tokens[6]), ParseFloat(tokens[7])};
            e.direction = {ParseFloat(tokens[8]), ParseFloat(tokens[9]), ParseFloat(tokens[10])};
            out.effects.push_back(e);
            break;
        }
        case Extracol: {
            if (extraColourSet) {
                break;
            }
            std::int32_t index = 0;
            if (!ParseInt(tokens[0], index)) {
                return bad("extracol needs a number");
            }
            if (index) {
                out.extraColour = index - 1;
                extraColourSet = true;
            }
            break;
        }
        }
    }
    return true;
}

std::size_t CutscenePathSplines::Count(int array) const {
    const auto& a = arrays[static_cast<std::size_t>(array)];
    return a.empty() ? 0 : static_cast<std::size_t>(static_cast<std::int64_t>(a[0]));
}

bool LoadPathSplines(std::string_view text, CutscenePathSplines& out, std::string* error) {
    out = CutscenePathSplines{};
    int array = -1;
    bool expectHeader = true;
    std::int32_t remaining = 0;
    for (const std::string& line : SanitisedLines(text)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        if (remaining == 0) {
            if (!expectHeader) {
                if (line[0] == ';') {
                    expectHeader = true;
                }
                continue;
            }
            if (++array > 3) {
                break;
            }
            // sscanf("%d"): a line without a number leaves the count at 0.
            const std::vector<std::string> tokens = Tokens(line, " \t");
            std::int32_t count = 0;
            if (!tokens.empty()) {
                ParseInt(tokens[0], count);
            }
            remaining = count;
            out.arrays[static_cast<std::size_t>(array)].push_back(static_cast<float>(count));
            expectHeader = false;
            continue;
        }
        --remaining;
        // strtok(", \t") and atof for every value, written one after another.
        for (const std::string& token : Tokens(line, " \t")) {
            out.arrays[static_cast<std::size_t>(array)].push_back(ParseFloat(token));
        }
    }
    if (array < 3) {
        return Fail(error, "the file holds fewer than four splines");
    }
    for (int i = 0; i < 4; ++i) {
        const std::size_t stride = i < 2 ? 4 : 10;
        auto& a = out.arrays[static_cast<std::size_t>(i)];
        if (out.Count(i) < 1) {
            return Fail(error, "spline " + std::to_string(i) + " has no keys");
        }
        if (a.size() != 1 + stride * out.Count(i)) {
            return Fail(error, "spline " + std::to_string(i) + " has " + std::to_string(a.size() - 1) +
                                   " values for " + std::to_string(out.Count(i)) + " keys");
        }
    }
    out.loaded = true;
    return true;
}

bool IsCutsceneFinale(std::string_view name) {
    return name.size() == 6 && Lower(std::string(name)) == "finale";
}

}

namespace sa {

namespace {

// _ftol2 (0x821B40) of a float, low 16 bits stored as the exe's `mov word ptr`.
std::int16_t Cut16(float value) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::int64_t>(value)));
}

}

bool BuildCutsceneHierarchy(const AnimClip& clip, bool compressed, AnimBlendHierarchy& out, std::string* error) {
    out = {};
    out.name = clip.name;
    out.loadedCompressed = compressed;
    for (const AnimTrack& track : clip.tracks) {
        AnimPackageSequence sequence;
        if (!BuildPackageSequence(track, sequence, error)) {
            if (error) {
                *error = clip.name + ": " + *error;
            }
            return false;
        }
        if (compressed) {
            std::vector<AnimCompressedKey> keys(sequence.keys.size());
            for (std::size_t k = 0; k < keys.size(); ++k) {
                const AnimPackageKey& key = sequence.keys[k];
                for (int c = 0; c < 4; ++c) {
                    keys[k].rotation[c] = Cut16(key.rotation[c] * 4096.0f);
                }
                for (int c = 0; sequence.translation && c < 3; ++c) {
                    keys[k].translation[c] = Cut16(key.translation[c] * 1024.0f);
                }
                keys[k].time = Cut16(key.time * 60.0f + 0.5f);
            }
            out.sequences.push_back(UncompressSequence(sequence.name, sequence.boneId, sequence.translation, keys));
        } else {
            AnimBlendSequence floats;
            floats.name = sequence.name;
            floats.nameKey = UppercaseKey(sequence.name);
            floats.boneId = sequence.boneId;
            floats.hasTranslation = sequence.translation;
            for (const AnimPackageKey& key : sequence.keys) {
                AnimKeyFrame frame;
                frame.rotation = {key.rotation[0], key.rotation[1], key.rotation[2], key.rotation[3]};
                frame.deltaTime = key.time;
                if (sequence.translation) {
                    frame.translation = {key.translation[0], key.translation[1], key.translation[2]};
                }
                floats.frames.push_back(frame);
            }
            out.sequences.push_back(std::move(floats));
        }
    }
    // The float path runs RemoveQuaternionFlips and CalcTotalTime at load (0x4D5149); kept
    // compressed clips flip keys in CalcDeltasCompressed (0x4D0350) during playback, which is
    // not ported: they take the expanded path's flips (see the notes).
    for (AnimBlendSequence& sequence : out.sequences) {
        RemoveQuaternionFlips(sequence);
    }
    CalcTotalTime(out);
    return true;
}

}
