// The player's own gta_sa.exe 1.0 US, read by virtual address (docs/adr/0134-exe-tables-at-runtime.ru.md).
// The data tables the port takes from the executable are read from the player's copy when the
// game starts (ExeTables.h); nothing copied out of the executable is checked in or shipped.
#pragma once

#include "SaCoreExport.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sa {

class SA_CORE_API ExeImage {
public:
    // IMAGE_FILE_HEADER::TimeDateStamp of gta_sa.exe 1.0 US (2005-04-28); other versions keep
    // their tables at other addresses and are refused.
    static constexpr std::uint32_t kTimeDateStamp10Us = 0x427101CA;
    static constexpr std::uint32_t kImageBase = 0x400000;

    // Reads a PE32 file and checks that it is gta_sa.exe 1.0 US. False with a reason otherwise.
    bool Open(const std::string& path, std::string& error);
    bool Assign(std::vector<std::uint8_t> bytes, std::string& error);

    // The file-backed bytes of the sections at [address, address + size); false when any of them
    // lies outside (past a section's raw data, or between sections).
    bool Read(std::uint32_t address, void* out, std::size_t size) const;
    bool Valid() const { return !sections_.empty(); }

private:
    struct Section {
        std::uint32_t address, size, offset;
    };
    std::vector<std::uint8_t> bytes_;
    std::vector<Section> sections_;
};

// Little-endian reads that remember the first failure, so that a loader reads a whole table and
// checks once at the end.
class SA_CORE_API ExeReader {
public:
    explicit ExeReader(const ExeImage& image) : image_(image) {}

    std::uint8_t U8(std::uint32_t address);
    std::int8_t I8(std::uint32_t address) { return static_cast<std::int8_t>(U8(address)); }
    std::uint16_t U16(std::uint32_t address);
    std::int16_t I16(std::uint32_t address) { return static_cast<std::int16_t>(U16(address)); }
    std::uint32_t U32(std::uint32_t address);
    std::int32_t I32(std::uint32_t address) { return static_cast<std::int32_t>(U32(address)); }
    float F32(std::uint32_t address);
    // A NUL-terminated ASCII string of at most `capacity` bytes including the NUL (a char[N]
    // field, or the target of a pointer with a generous capacity).
    std::string String(std::uint32_t address, std::size_t capacity);

    // Records `what` as the error unless one is recorded already.
    void Fail(const std::string& what);
    bool Ok() const { return error_.empty(); }
    const std::string& Error() const { return error_; }

private:
    bool Bytes(std::uint32_t address, void* out, std::size_t size);

    const ExeImage& image_;
    std::string error_;
};

}
