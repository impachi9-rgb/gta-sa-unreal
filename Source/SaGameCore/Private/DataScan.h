#pragma once

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

// The parts of the loaders' sscanf calls that data files reach: %s, %d, %x and %f, each
// skipping leading white space and reading as many characters as the conversion accepts
// (sscanf works on characters, not on whitespace-separated tokens). A loader's local
// variables are modelled as one byte frame addressed by the executable's stack offsets, so
// fields a short line does not reach keep whatever the previous line left there, and
// strings that overrun into a neighbour overwrite it as in the original stack frame.
namespace sa::datascan {

class Frame {
public:
    explicit Frame(std::size_t size) : bytes_(size) {}

    template <typename T>
    T Get(std::size_t offset) const {
        T value{};
        std::memcpy(&value, bytes_.data() + offset, sizeof(T));
        return value;
    }
    template <typename T>
    void Set(std::size_t offset, T value) {
        std::memcpy(bytes_.data() + offset, &value, sizeof(T));
    }
    std::string String(std::size_t offset) const {
        const char* start = reinterpret_cast<const char*>(bytes_.data() + offset);
        return std::string(start, strnlen(start, bytes_.size() - offset));
    }
    void ClearString(std::size_t offset) { bytes_[offset] = 0; }

    // sscanf(line, format, &frame[offsets]...): the number of conversions stored.
    int Scan(std::string_view line, std::string_view format, std::initializer_list<std::size_t> offsets);

private:
    std::vector<std::uint8_t> bytes_;
};

bool IsSpace(char c);

}
