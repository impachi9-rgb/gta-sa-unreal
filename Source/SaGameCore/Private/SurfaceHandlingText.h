#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sa::datafile {

class Lines {
public:
    Lines(std::string_view bytes, bool textMode);
    bool Next(std::string& line);
private:
    std::string bytes_;
    std::size_t offset_{};
};

std::vector<std::string_view> Tokens(std::string_view line);
bool Float(std::string_view token, float& value);
bool EngineAcceleration(std::string_view token, float& value);
bool Integer(std::string_view token, std::int32_t& value);
bool Hex(std::string_view token, std::uint32_t& value);

}
