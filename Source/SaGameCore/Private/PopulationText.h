#pragma once
#include <charconv>
#include <string>
#include <string_view>
#include <vector>

namespace sa::population_text {
inline std::string_view Line(std::string_view& bytes) {
    const auto end = bytes.find('\n');
    auto line = bytes.substr(0, end);
    bytes = end == bytes.npos ? std::string_view{} : bytes.substr(end + 1);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    return line;
}
inline std::vector<std::string_view> Tokens(std::string_view line) {
    std::vector<std::string_view> result;
    while (!line.empty()) {
        const auto start = line.find_first_not_of(" \t\r,");
        if (start == line.npos) break;
        line.remove_prefix(start);
        if (line.front() == '#') break;
        const auto end = line.find_first_of(" \t\r,");
        result.push_back(line.substr(0, end));
        if (end == line.npos) break;
        line.remove_prefix(end);
    }
    return result;
}
inline bool Integer(std::string_view text, int& value) {
    if (!text.empty() && text.front() == '+') text.remove_prefix(1);
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}
inline bool EqualName(std::string_view first, std::string_view second) {
    if (first.size() != second.size()) return false;
    for (unsigned i = 0; i < first.size(); ++i) {
        auto upper = [](unsigned char c) { return c >= 'a' && c <= 'z' ? c - 32 : c; };
        if (upper(first[i]) != upper(second[i])) return false;
    }
    return true;
}
inline bool Fail(std::string* error, std::string_view message) {
    if (error) *error = message;
    return false;
}
}
