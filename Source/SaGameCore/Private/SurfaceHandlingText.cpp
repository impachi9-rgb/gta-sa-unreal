#include "SurfaceHandlingText.h"

#include <charconv>
#include <cmath>

namespace sa::datafile {

Lines::Lines(std::string_view bytes, bool textMode) {
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (textMode && bytes[i] == '\x1a') { break; }
        if (textMode && bytes[i] == '\r' && i+1 < bytes.size() && bytes[i+1] == '\n') { continue; }
        bytes_.push_back(bytes[i]);
    }
}

bool Lines::Next(std::string& line) {
    if (offset_ == bytes_.size()) { return false; }
    line.clear();
    unsigned count{};
    bool terminated{};
    while (offset_ < bytes_.size() && count++ < 511) {
        const auto c = bytes_[offset_++];
        if (!c) { terminated = true; }
        if (!terminated) { line += c == ',' || static_cast<unsigned char>(c) < 32 ? ' ' : c; }
        if (c == '\n') { break; }
    }
    const auto start = line.find_first_not_of(' ');
    line.erase(0,start == std::string::npos ? line.size() : start);
    return true;
}

std::vector<std::string_view> Tokens(std::string_view line) {
    std::vector<std::string_view> result;
    while (!line.empty()) {
        const auto start = line.find_first_not_of(" \t\r\n");
        if (start == line.npos) { break; }
        line.remove_prefix(start);
        const auto end = line.find_first_of(" \t\r\n");
        result.push_back(line.substr(0,end));
        line.remove_prefix(end == line.npos ? line.size() : end);
    }
    return result;
}

bool Float(std::string_view token, float& value) {
    if (!token.empty() && token.front() == '+') { token.remove_prefix(1); }
    const auto parsed = std::from_chars(token.data(),token.data()+token.size(),value);
    return parsed.ec == std::errc{} && std::isfinite(value);
}

bool EngineAcceleration(std::string_view token, float& value) {
    // Apply the loader's decimal 0.4 before the first float store, without double arithmetic.
    bool negative{};
    if (!token.empty() && (token.front() == '-' || token.front() == '+')) {
        negative = token.front() == '-'; token.remove_prefix(1);
    }
    std::string digits;
    bool point{};
    int fractional{}, exponent{};
    std::size_t i{};
    for (; i < token.size(); ++i) {
        const char c = token[i];
        if (c == '.' && !point) { point = true; continue; }
        if (c < '0' || c > '9') { break; }
        digits += c;
        if (point) { ++fractional; }
    }
    if (digits.empty()) { return false; }
    if (i < token.size() && (token[i] == 'e' || token[i] == 'E')) {
        auto exp = token.substr(i+1);
        if (!exp.empty() && exp.front() == '+') { exp.remove_prefix(1); }
        if (std::from_chars(exp.data(),exp.data()+exp.size(),exponent).ec != std::errc{}
            || exponent < -10000 || exponent > 10000) { return false; }
    }
    unsigned carry{};
    for (auto it = digits.rbegin(); it != digits.rend(); ++it) {
        const unsigned product = static_cast<unsigned>(*it-'0')*4+carry;
        *it = static_cast<char>('0'+product%10); carry = product/10;
    }
    if (carry) { digits.insert(digits.begin(),static_cast<char>('0'+carry)); }
    if (negative) { digits.insert(digits.begin(),'-'); }
    digits += 'e'; digits += std::to_string(exponent-fractional-1);
    return Float(digits,value);
}

bool Integer(std::string_view token, std::int32_t& value) {
    if (!token.empty() && token.front() == '+') { token.remove_prefix(1); }
    return std::from_chars(token.data(),token.data()+token.size(),value).ec == std::errc{};
}

bool Hex(std::string_view token, std::uint32_t& value) {
    if (token.starts_with("0x") || token.starts_with("0X")) { token.remove_prefix(2); }
    std::uint64_t parsed{};
    if (std::from_chars(token.data(),token.data()+token.size(),parsed,16).ec != std::errc{}) { return false; }
    value = static_cast<std::uint32_t>(parsed);
    return true;
}

}
