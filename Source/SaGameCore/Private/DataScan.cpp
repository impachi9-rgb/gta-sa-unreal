#include "DataScan.h"

#include <charconv>
#include <cstdlib>

namespace sa::datascan {

bool IsSpace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r';
}

namespace {

bool Digit(char c) { return c >= '0' && c <= '9'; }
bool HexDigit(char c) { return Digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

// The length of the longest prefix the conversion accepts, 0 when none.
std::size_t Accept(std::string_view s, char kind) {
    std::size_t i = 0;
    switch (kind) {
    case 's':
        while (i < s.size() && !IsSpace(s[i])) { ++i; }
        return i;
    case 'd':
        if (i < s.size() && (s[i] == '+' || s[i] == '-')) { ++i; }
        if (i == s.size() || !Digit(s[i])) { return 0; }
        while (i < s.size() && Digit(s[i])) { ++i; }
        return i;
    case 'x':
        if (s.size() >= 3 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X') && HexDigit(s[2])) { i = 2; }
        if (i == s.size() || !HexDigit(s[i])) { return 0; }
        while (i < s.size() && HexDigit(s[i])) { ++i; }
        return i;
    case 'f': {
        if (i < s.size() && (s[i] == '+' || s[i] == '-')) { ++i; }
        const std::size_t mantissa = i;
        while (i < s.size() && Digit(s[i])) { ++i; }
        const bool integer = i > mantissa;
        if (i < s.size() && s[i] == '.') {
            const std::size_t point = i++;
            while (i < s.size() && Digit(s[i])) { ++i; }
            if (!integer && i == point + 1) { return 0; }
        } else if (!integer) {
            return 0;
        }
        if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
            std::size_t e = i + 1;
            if (e < s.size() && (s[e] == '+' || s[e] == '-')) { ++e; }
            if (e < s.size() && Digit(s[e])) {
                while (e < s.size() && Digit(s[e])) { ++e; }
                i = e;
            }
        }
        return i;
    }
    default:
        return 0;
    }
}

}

int Frame::Scan(std::string_view line, std::string_view format, std::initializer_list<std::size_t> offsets) {
    auto target = offsets.begin();
    int stored = 0;
    std::size_t position = 0;
    for (std::size_t f = 0; f < format.size(); ++f) {
        if (format[f] != '%') { continue; }
        bool skip = false;
        if (format[f + 1] == '*') { skip = true; ++f; }
        const char kind = format[++f];
        while (position < line.size() && IsSpace(line[position])) { ++position; }
        const std::string_view rest = line.substr(position);
        const std::size_t length = Accept(rest, kind);
        if (length == 0) { break; }
        const std::string token(rest.substr(0, length));
        position += length;
        if (skip) { continue; }
        const std::size_t offset = *target++;
        if (kind == 's') {
            if (offset + token.size() + 1 <= bytes_.size()) {
                std::memcpy(bytes_.data() + offset, token.c_str(), token.size() + 1);
            }
        } else if (kind == 'f') {
            Set<float>(offset, static_cast<float>(std::strtod(token.c_str(), nullptr)));
        } else {
            const std::string digits = kind == 'x' && token.size() > 2 && (token[1] == 'x' || token[1] == 'X')
                ? token.substr(2) : token;
            const long long value = std::strtoll(digits.c_str(), nullptr, kind == 'x' ? 16 : 10);
            Set<std::uint32_t>(offset, static_cast<std::uint32_t>(value));
        }
        ++stored;
    }
    return stored;
}

}
