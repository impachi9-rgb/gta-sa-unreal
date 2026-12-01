#include "PreviousBriefs.h"

// Read from the reviewed gta_sa.exe 1.0 US; gta-reversed's Messages.cpp is the map of names.
namespace sa::ui {
namespace {

std::vector<GxtChar> Copy(const GxtChar* text) {
    std::vector<GxtChar> out;
    for (; text && *text; ++text) {
        out.push_back(*text);
    }
    out.push_back(0);
    return out;
}

}

void PreviousBriefs::Add(const GxtChar* text, const std::array<std::int32_t, 6>& numbers, const GxtChar* string) {
    std::uint16_t i = 0;
    if (entries_[0].text) {
        // 0x69DD70: look for the same brief; the scan also ends at the first empty slot. Past
        // the last slot the executable reads the next array (BriefMessages), which only decides
        // between two ways of leaving with i = 20.
        do {
            if (i > 19) {
                break;
            }
            const PreviousBrief& e = entries_[i];
            if (e.numbers == numbers && e.text == text && e.string == string) {
                return;
            }
            ++i;
        } while (i < kCount && entries_[i].text);
        if (i != 0) {
            std::int16_t last = static_cast<std::int16_t>(i - 1);
            if (i == 20) {
                last = 18;
            }
            for (std::int16_t k = last; k >= 0; --k) {
                entries_[k + 1] = entries_[k];
            }
        }
    }
    PreviousBrief& first = entries_[0];
    first.text = text;
    first.numbers = numbers;
    first.string = string;
    first.textCopy = Copy(text);
    first.stringCopy = Copy(string);
}

void PreviousBriefs::Clear() {
    for (PreviousBrief& e : entries_) {
        e.text = nullptr;
        e.string = nullptr;
        e.textCopy = {0};
        e.stringCopy = {0};
    }
}

void InsertStringInString(std::vector<GxtChar>& text, const GxtChar* string) {
    if (text.empty() || !string) {
        return;
    }
    std::size_t length1 = 0, length2 = 0;
    while (length1 < text.size() && text[length1]) ++length1;
    while (string[length2]) ++length2;
    const std::uint16_t total = static_cast<std::uint16_t>(length1 + length2);
    std::array<GxtChar, 400> out{};
    std::uint32_t in = 0;
    std::uint16_t written = 0;
    const auto at = [&](std::uint32_t i) -> GxtChar { return i < text.size() ? text[i] : 0; };
    while (written < total) {
        const std::uint32_t i = in & 0xFFFF;
        if (at(i) == '~' && at(i + 1) == 'a' && at(i + 2) == '~') {
            in += 3;
            for (std::size_t k = 0; k < length2; ++k) {
                out[written++ % 400] = string[k];
            }
        } else {
            out[written++ % 400] = at(i);
            ++in;
        }
    }
    out[written % 400] = 0;
    std::vector<GxtChar> result;
    for (std::size_t k = 0; k < out.size() && out[k]; ++k) {
        result.push_back(out[k]);
    }
    result.push_back(0);
    text = std::move(result);
}

}
