// Generated with tools/new_oracle.py; shared fixture/report machinery is OracleFixture.h.
#include "CommonHelpers.h"
#include "OracleFixture.h"
#include <array>
#include <exception>

namespace {
using U = std::uint32_t;
class Writer : public sa::common::RasterWriter {
public:
    U image{};
    const char* filename{};
    std::vector<std::int64_t> events;
    U CreateImage(std::int32_t w, std::int32_t h, std::int32_t d) override {
        events.insert(events.end(), {1, static_cast<U>(w), static_cast<U>(h), static_cast<U>(d)}); return image;
    }
    U AllocatePixels(U handle) override { events.insert(events.end(), {2, handle}); return 99; }
    U SetFromRaster(U handle, U raster) override { events.insert(events.end(), {3, handle, raster == 42}); return 99; }
    U WritePng(U handle, const char* name) override { events.insert(events.end(), {4, handle, name == filename}); return 99; }
    bool DestroyImage(U handle) override { events.insert(events.end(), {5, handle}); return true; }
};
}
int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        sa::oracle::Mismatches report("common_helpers");
        std::array<int,4> counts{};
        for (const auto& record : sa::oracle::ReadFixture(argv[1])) {
            report.Case();
            if (record.tag == "C") {
                ++counts[0];
                auto counter = record.U32(0);
                sa::common::LittleTest(counter);
                report.Check(record, "wrapping counter", record.At(1), counter);
            } else if (record.tag == "U") {
                ++counts[1];
                std::array<std::uint8_t,128> buffer;
                for (std::size_t i = 0; i < buffer.size(); ++i) { buffer[i] = static_cast<std::uint8_t>(record.U32(1+i)); }
                const auto offset = record.U32(0);
                auto* returned = sa::common::MakeUpperCase(buffer.data()+offset, buffer.data()+16);
                report.Check(record, "destination identity", 1, returned == buffer.data()+offset);
                for (std::size_t i = 0; i < buffer.size(); ++i) { report.Check(record, "copied buffer", record.At(129+i), buffer[i]); }
                sa::common::MakeUpperCase(buffer.data()+16);
                for (std::size_t i = 0; i < buffer.size(); ++i) { report.Check(record, "in-place buffer", record.At(257+i), buffer[i]); }
            } else if (record.tag == "L") {
                ++counts[2];
                const bool got = sa::common::IsPointInsideLine(record.F32(0), record.F32(1), record.F32(2),
                    record.F32(3), record.F32(4), record.F32(5), record.F32(6));
                report.Check(record, "half-plane", record.At(7), got);
            } else if (record.tag == "R") {
                ++counts[3];
                Writer writer;
                const char filename[] = "generated.png";
                writer.filename = filename; writer.image = record.U32(3);
                const sa::common::Raster raster{42, record.I32(0), record.I32(1), record.I32(2)};
                sa::common::WriteRaster(raster, filename, writer);
                report.Check(record, "raster event size", static_cast<std::int64_t>(record.values.size()-4),
                    static_cast<std::int64_t>(writer.events.size()));
                for (std::size_t i = 0; i < writer.events.size(); ++i) { report.Check(record, "raster call", record.At(4+i), writer.events[i]); }
            } else { report.Unknown(record); }
        }
        if (counts != std::array<int,4>{37,768,512,32}) { throw std::runtime_error("incomplete fixture"); }
        return report.Finish();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "common_helpers: %s\n", error.what()); return 1;
    }
}
