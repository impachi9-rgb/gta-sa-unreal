// Little-endian byte packing for the Save / Load functions of the systems whose blocks the
// saved game holds (docs/notes/savegame.ru.md). Each call is one SaveDataToWorkBuffer or
// LoadDataFromWorkBuffer of the executable: the value's bytes as they lie in its memory.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace sa::savebytes {

struct Out {
    std::vector<std::uint8_t> bytes;

    template <typename T>
    void Put(const T& value) {
        static_assert(std::is_trivially_copyable_v<T>);
        const auto* p = reinterpret_cast<const std::uint8_t*>(&value);
        bytes.insert(bytes.end(), p, p + sizeof(T));
    }
    void Raw(const void* data, std::size_t size) {
        const auto* p = static_cast<const std::uint8_t*>(data);
        bytes.insert(bytes.end(), p, p + size);
    }
};

// Reads stop at the block's end: ok turns false and every later value reads as zero.
struct In {
    const std::uint8_t* data;
    std::size_t size;
    std::size_t at{};
    bool ok{true};

    template <typename T>
    T Get() {
        static_assert(std::is_trivially_copyable_v<T>);
        T value{};
        Raw(&value, sizeof(T));
        return value;
    }
    void Raw(void* out, std::size_t count) {
        if (!ok || size - at < count || at > size) {
            ok = false;
            std::memset(out, 0, count);
            return;
        }
        std::memcpy(out, data + at, count);
        at += count;
    }
    void Skip(std::size_t count) {
        if (!ok || size - at < count) {
            ok = false;
            return;
        }
        at += count;
    }
};

} // namespace sa::savebytes
