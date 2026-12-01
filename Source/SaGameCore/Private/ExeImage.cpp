#include "ExeImage.h"

#include <bit>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

namespace sa {
namespace {

std::uint32_t Le32(const std::vector<std::uint8_t>& b, std::size_t at) {
    return static_cast<std::uint32_t>(b[at]) | static_cast<std::uint32_t>(b[at + 1]) << 8 |
           static_cast<std::uint32_t>(b[at + 2]) << 16 | static_cast<std::uint32_t>(b[at + 3]) << 24;
}

std::uint16_t Le16(const std::vector<std::uint8_t>& b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | b[at + 1] << 8);
}

std::string Hex(std::uint32_t value) {
    char text[16];
    std::snprintf(text, sizeof(text), "0x%X", value);
    return text;
}

}

bool ExeImage::Open(const std::string& path, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = path + ": cannot open";
        return false;
    }
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (!Assign(std::move(bytes), error)) {
        error = path + ": " + error;
        return false;
    }
    return true;
}

bool ExeImage::Assign(std::vector<std::uint8_t> bytes, std::string& error) {
    sections_.clear();
    bytes_.clear();
    if (bytes.size() < 0x40 || bytes[0] != 'M' || bytes[1] != 'Z') {
        error = "not an executable (no MZ header)";
        return false;
    }
    const std::size_t pe = Le32(bytes, 0x3C);
    if (pe + 24 > bytes.size() || std::memcmp(bytes.data() + pe, "PE\0\0", 4) != 0) {
        error = "not a PE executable";
        return false;
    }
    const std::uint16_t machine = Le16(bytes, pe + 4);
    const std::uint16_t count = Le16(bytes, pe + 6);
    const std::uint32_t stamp = Le32(bytes, pe + 8);
    const std::uint16_t optionalSize = Le16(bytes, pe + 20);
    if (machine != 0x14C || pe + 24 + optionalSize + 40u * count > bytes.size() || optionalSize < 32) {
        error = "not a 32-bit x86 PE executable";
        return false;
    }
    const std::uint32_t base = Le32(bytes, pe + 24 + 28);
    if (stamp != kTimeDateStamp10Us || base != kImageBase) {
        error = "not gta_sa.exe 1.0 US (time stamp " + Hex(stamp) + ", image base " + Hex(base) + "; expected " +
                Hex(kTimeDateStamp10Us) + ", " + Hex(kImageBase) + ")";
        return false;
    }
    std::vector<Section> sections;
    for (std::uint16_t i = 0; i < count; ++i) {
        const std::size_t header = pe + 24 + optionalSize + 40u * i;
        const std::uint32_t virtualAddress = Le32(bytes, header + 12);
        const std::uint32_t rawSize = Le32(bytes, header + 16);
        const std::uint32_t rawOffset = Le32(bytes, header + 20);
        if (static_cast<std::uint64_t>(rawOffset) + rawSize > bytes.size()) {
            error = "section " + std::to_string(i) + " lies past the end of the file";
            return false;
        }
        sections.push_back({base + virtualAddress, rawSize, rawOffset});
    }
    bytes_ = std::move(bytes);
    sections_ = std::move(sections);
    return true;
}

bool ExeImage::Read(std::uint32_t address, void* out, std::size_t size) const {
    for (const Section& s : sections_) {
        if (address >= s.address && static_cast<std::uint64_t>(address) + size <= static_cast<std::uint64_t>(s.address) + s.size) {
            std::memcpy(out, bytes_.data() + s.offset + (address - s.address), size);
            return true;
        }
    }
    return false;
}

bool ExeReader::Bytes(std::uint32_t address, void* out, std::size_t size) {
    if (image_.Read(address, out, size)) {
        return true;
    }
    std::memset(out, 0, size);
    Fail(Hex(address) + " (" + std::to_string(size) + " bytes) is not in the executable's file-backed sections");
    return false;
}

std::uint8_t ExeReader::U8(std::uint32_t address) {
    std::uint8_t b[1];
    Bytes(address, b, 1);
    return b[0];
}

std::uint16_t ExeReader::U16(std::uint32_t address) {
    std::uint8_t b[2];
    Bytes(address, b, 2);
    return static_cast<std::uint16_t>(b[0] | b[1] << 8);
}

std::uint32_t ExeReader::U32(std::uint32_t address) {
    std::uint8_t b[4];
    Bytes(address, b, 4);
    return static_cast<std::uint32_t>(b[0]) | static_cast<std::uint32_t>(b[1]) << 8 |
           static_cast<std::uint32_t>(b[2]) << 16 | static_cast<std::uint32_t>(b[3]) << 24;
}

float ExeReader::F32(std::uint32_t address) {
    return std::bit_cast<float>(U32(address));
}

std::string ExeReader::String(std::uint32_t address, std::size_t capacity) {
    std::string text;
    for (std::size_t i = 0; i < capacity; ++i) {
        std::uint8_t c = 0;
        if (!image_.Read(address + static_cast<std::uint32_t>(i), &c, 1)) {
            Fail("the string at " + Hex(address) + " runs out of the executable");
            return {};
        }
        if (c == 0) {
            return text;
        }
        if (c < 0x20 || c > 0x7E) {
            Fail("the string at " + Hex(address) + " is not printable ASCII");
            return {};
        }
        text.push_back(static_cast<char>(c));
    }
    Fail("the string at " + Hex(address) + " has no terminator within " + std::to_string(capacity) + " bytes");
    return {};
}

void ExeReader::Fail(const std::string& what) {
    if (error_.empty()) {
        error_ = what;
    }
}

}
