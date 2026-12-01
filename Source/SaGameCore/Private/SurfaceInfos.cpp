#include "SurfaceInfos.h"

#include "SurfaceHandlingText.h"

#include <bit>
#include <initializer_list>

namespace sa {
namespace {

void Field(SurfaceInfo& s, unsigned shift, unsigned mask, unsigned value) {
    auto& flags = shift < 32 ? s.flags1 : s.flags2;
    shift &= 31;
    flags = (flags & ~(mask << shift)) | ((value & mask) << shift);
}

void NamedField(SurfaceInfo& s, unsigned shift, unsigned mask, std::string_view token,
    std::initializer_list<std::string_view> names) {
    unsigned value{};
    for (auto name : names) {
        if (name == token) { Field(s,shift,mask,value); return; }
        ++value;
    }
}

bool ParseSurface(SurfaceInfo& s, const std::vector<std::string_view>& t) {
    float tyre{}, wet{};
    std::array<std::int32_t,29> flags{};
    if (t.size() < 36 || !datafile::Float(t[2],tyre) || !datafile::Float(t[3],wet)) { return false; }
    for (unsigned i = 0; i < flags.size(); ++i) {
        if (!datafile::Integer(t[i+6],flags[i])) { return false; }
    }
    tyre *= 10.f;
    wet *= 100.f;
    if (!(tyre >= -2147483648.f && tyre < 2147483648.f
        && wet >= -2147483648.f && wet < 2147483648.f)) { return false; }
    s.tyreGrip = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(static_cast<std::int32_t>(tyre)));
    s.wetGrip = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(static_cast<std::int32_t>(wet)));
    NamedField(s,0,7,t[1],{"RUBBER","HARD","ROAD","LOOSE","SAND","WET"});
    NamedField(s,3,3,t[4],{"DEFAULT","MUDDY","SANDY"});
    NamedField(s,5,7,t[5],{"NONE","SPARKS"});
    NamedField(s,8,7,t[35],{"NONE","SPARKS","SAND","WOOD","DUST"});
    for (unsigned i = 0; i < 12; ++i) { Field(s,11+i,1,static_cast<unsigned>(flags[i])); }
    Field(s,23,3,static_cast<unsigned>(flags[12]));
    Field(s,25,3,static_cast<unsigned>(flags[13]));
    for (unsigned i = 14; i < flags.size(); ++i) { Field(s,13+i,1,static_cast<unsigned>(flags[i])); }
    return true;
}

}

bool SurfaceInfos::LoadSurfaceInfos(std::string_view bytes, std::string* error) {
    if (error) { error->clear(); }
    auto pending = surfaces_;
    datafile::Lines lines(bytes,true);
    std::string line;
    while (lines.Next(line)) {
        if (line.empty() || line.front() == '#') { continue; }
        const auto tokens = datafile::Tokens(line);
        if (!ParseSurface(pending[GetSurfaceIdFromName(tokens[0])],tokens)) {
            if (error) { *error = "Malformed surface-info record"; }
            return false;
        }
    }
    surfaces_ = pending;
    return true;
}

bool SurfaceInfos::LoadAdhesiveLimits(std::string_view bytes, std::string* error) {
    if (error) { error->clear(); }
    auto pending = adhesiveLimits_;
    datafile::Lines lines(bytes,false);
    std::string line;
    unsigned row{};
    while (lines.Next(line)) {
        if (line.empty() || line.front() == ';') { continue; }
        const auto tokens = datafile::Tokens(line);
        if (row >= 6 || tokens.size() < row+2) {
            if (error) { *error = "Malformed adhesion-table row"; }
            return false;
        }
        for (unsigned col = 0; col <= row; ++col) {
            float limit{};
            if (tokens[col+1].front() != '-' && !datafile::Float(tokens[col+1],limit)) {
                if (error) { *error = "Invalid adhesive limit"; }
                return false;
            }
            pending[row][col] = pending[col][row] = limit;
        }
        ++row;
    }
    adhesiveLimits_ = pending;
    return true;
}

bool SurfaceInfos::LoadSurfaceAudioInfos(std::string_view bytes, std::string* error) {
    if (error) { error->clear(); }
    auto pending = surfaces_;
    datafile::Lines lines(bytes,true);
    std::string line;
    while (lines.Next(line)) {
        if (line.empty() || line.front() == '#') { continue; }
        const auto tokens = datafile::Tokens(line);
        if (tokens.size() < 10) {
            if (error) { *error = "Malformed surface-audio record"; }
            return false;
        }
        auto& surface = pending[GetSurfaceIdFromName(tokens[0])];
        for (unsigned i = 0; i < 9; ++i) {
            std::int32_t value{};
            if (!datafile::Integer(tokens[i+1],value)) {
                if (error) { *error = "Invalid surface-audio flag"; }
                return false;
            }
            Field(surface,42+i,1,static_cast<unsigned>(value));
        }
    }
    surfaces_ = pending;
    return true;
}

}
