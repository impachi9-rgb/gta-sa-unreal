// Reading an executable oracle's fixture and reporting mismatches (tools/exe_oracle.py writes it,
// tools/new_oracle.py generates comparisons that use this header).
//
// A fixture line is `<tag> <value> <value>...`: integers as they are, floats as their float32
// bits. Lines starting with # are comments. The values come from the executable; a comparison
// runs the port on the inputs of a line and checks the port's results against the rest.
#pragma once

#include <bit>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace sa::oracle {

inline float FloatFromBits(std::int64_t value) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(value));
}

inline std::int64_t BitsOfFloat(float value) {
    return std::bit_cast<std::uint32_t>(value);
}

struct Record {
    std::string tag;
    std::vector<std::int64_t> values;
    std::size_t line{};

    // The value at index, checked: a fixture shorter than the comparison expects is an error.
    std::int64_t At(std::size_t index) const {
        if (index >= values.size()) {
            throw std::runtime_error("fixture line " + std::to_string(line) + " (" + tag + ") has " +
                                     std::to_string(values.size()) + " values, needs more than " +
                                     std::to_string(index));
        }
        return values[index];
    }
    std::int32_t I32(std::size_t index) const { return static_cast<std::int32_t>(At(index)); }
    std::uint32_t U32(std::size_t index) const { return static_cast<std::uint32_t>(At(index)); }
    float F32(std::size_t index) const { return FloatFromBits(At(index)); }
};

inline std::vector<Record> ReadFixture(const char* path) {
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error(std::string("cannot open fixture ") + path);
    }
    std::vector<Record> records;
    std::string text;
    std::size_t number = 0;
    while (std::getline(input, text)) {
        ++number;
        if (text.empty() || text[0] == '#') {
            continue;
        }
        std::istringstream words(text);
        Record record;
        record.line = number;
        words >> record.tag;
        std::int64_t value{};
        while (words >> value) {
            record.values.push_back(value);
        }
        if (!words.eof()) {
            throw std::runtime_error("fixture line " + std::to_string(number) + ": not an integer");
        }
        records.push_back(std::move(record));
    }
    return records;
}

// Thrown by a comparison whose port call is still a TODO: an unfinished comparison never passes.
inline std::int64_t NotPorted(const char* what) {
    throw std::logic_error(std::string("TODO: ") + what);
}

// Counts cases and mismatches, prints the first few mismatches with their fixture line.
class Mismatches {
public:
    explicit Mismatches(std::string name, int shown = 10) : name_(std::move(name)), shown_(shown) {}

    void Case() { ++cases_; }

    // Compares one value; returns whether it matched. Floats are compared as bits.
    bool Check(const Record& record, const char* field, std::int64_t expected, std::int64_t actual) {
        if (expected == actual) {
            return true;
        }
        if (++failures_ <= shown_) {
            std::printf("%s line %zu (%s): %s port %lld, exe %lld\n", name_.c_str(), record.line,
                        record.tag.c_str(), field, static_cast<long long>(actual),
                        static_cast<long long>(expected));
        }
        return false;
    }

    bool CheckFloat(const Record& record, const char* field, std::int64_t expectedBits, float actual) {
        const std::int64_t actualBits = BitsOfFloat(actual);
        if (expectedBits == actualBits) {
            return true;
        }
        if (++failures_ <= shown_) {
            std::printf("%s line %zu (%s): %s port %.9g (0x%08llx), exe %.9g (0x%08llx)\n", name_.c_str(),
                        record.line, record.tag.c_str(), field, actual,
                        static_cast<unsigned long long>(actualBits), FloatFromBits(expectedBits),
                        static_cast<unsigned long long>(expectedBits));
        }
        return false;
    }

    void Unknown(const Record& record) {
        ++failures_;
        std::printf("%s line %zu: unknown tag %s\n", name_.c_str(), record.line, record.tag.c_str());
    }

    // The exit code: 0 only with at least one case and no mismatch.
    int Finish() const {
        std::printf("%s: %d cases, %d mismatches\n", name_.c_str(), cases_, failures_);
        return cases_ > 0 && failures_ == 0 ? 0 : 1;
    }

private:
    std::string name_;
    int shown_;
    int cases_ = 0;
    int failures_ = 0;
};

}  // namespace sa::oracle
