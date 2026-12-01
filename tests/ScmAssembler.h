#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// A small SCM bytecode writer for the VM tests and the executable comparison.
namespace scmtest {

struct Code {
    std::vector<std::uint8_t> bytes;
    std::uint32_t origin{}; // script space offset of bytes[0]

    std::uint32_t Here() const { return origin + static_cast<std::uint32_t>(bytes.size()); }
    void U8(std::uint8_t v) { bytes.push_back(v); }
    void U16(std::uint16_t v) { U8(static_cast<std::uint8_t>(v)); U8(static_cast<std::uint8_t>(v >> 8)); }
    void U32(std::uint32_t v) { U16(static_cast<std::uint16_t>(v)); U16(static_cast<std::uint16_t>(v >> 16)); }
    Code& Op(std::uint16_t opcode, bool notFlag = false) { U16(opcode | (notFlag ? 0x8000 : 0)); return *this; }
    Code& I32(std::int32_t v) { U8(1); U32(static_cast<std::uint32_t>(v)); return *this; }
    Code& I8(std::int8_t v) { U8(4); U8(static_cast<std::uint8_t>(v)); return *this; }
    Code& I16(std::int16_t v) { U8(5); U16(static_cast<std::uint16_t>(v)); return *this; }
    Code& F(float v) { U8(6); std::uint32_t b; std::memcpy(&b, &v, 4); U32(b); return *this; }
    Code& G(std::uint16_t offset) { U8(2); U16(offset); return *this; }
    Code& L(std::uint16_t index) { U8(3); U16(index); return *this; }
    // Arrays: type 7 global / 8 local (or the string array types), base, index variable,
    // size and the element type with bit 7 set for a global index variable.
    Code& Arr(std::uint8_t type, std::uint16_t base, std::uint16_t indexVar, bool globalIndex,
              std::uint8_t size = 10, std::uint8_t elem = 0) {
        U8(type); U16(base); U16(indexVar); U8(size);
        U8(static_cast<std::uint8_t>(elem | (globalIndex ? 0x80 : 0)));
        return *this;
    }
    Code& Short(const char* text) { U8(9); char b[8]{}; std::strncpy(b, text, 8); for (char c : b) U8(static_cast<std::uint8_t>(c)); return *this; }
    Code& Long(const char* text) { U8(15); char b[16]{}; std::strncpy(b, text, 16); for (char c : b) U8(static_cast<std::uint8_t>(c)); return *this; }
    Code& Pascal(const std::string& text) { U8(14); U8(static_cast<std::uint8_t>(text.size())); for (char c : text) U8(static_cast<std::uint8_t>(c)); return *this; }
    Code& Raw(std::uint8_t type, std::uint16_t value) { U8(type); U16(value); return *this; }
    Code& End() { U8(0); return *this; }
    // A 32-bit label to patch later.
    std::size_t Label() { U8(1); const std::size_t at = bytes.size(); U32(0); return at; }
    void Patch(std::size_t at, std::int32_t value) { std::memcpy(&bytes[at], &value, 4); }
};

}
