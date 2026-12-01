#pragma once

#include "SaCoreExport.h"
#include "GxtText.h"

#include <array>
#include <cstdint>
#include <vector>

namespace sa::ui {

// CMessages::PreviousBriefs (0xC1A570): the 20 last brief messages, newest first, which the
// pause menu's Brief page lists. The executable keeps pointers into the loaded GXT tables and
// compares them to drop a repeat; the port keeps those pointers only as identities for that
// comparison and copies the text, so a brief still reads as it was printed after the mission
// text is replaced (the executable would show what the new table holds at the old address).
// docs/notes/pause-menu-pages.ru.md.
struct PreviousBrief {
    const GxtChar* text{};                         // identity of the GXT string; null: empty slot
    std::array<std::int32_t, 6> numbers{-1, -1, -1, -1, -1, -1};
    const GxtChar* string{};                       // identity of the inserted string
    std::vector<GxtChar> textCopy{0}, stringCopy{0};
};

class SA_CORE_API PreviousBriefs {
public:
    static constexpr int kCount = 20;
    // CMessages::AddToPreviousBriefArray (0x69DD50): a brief equal to one already listed
    // (same text, numbers and string) is not added again; otherwise the list moves down by one
    // and the brief goes first.
    void Add(const GxtChar* text, const std::array<std::int32_t, 6>& numbers = {-1, -1, -1, -1, -1, -1},
             const GxtChar* string = nullptr);
    // CMessages::ClearPreviousBriefArray (0x69DE70): text and string of every slot.
    void Clear();
    const std::array<PreviousBrief, kCount>& Entries() const { return entries_; }

private:
    std::array<PreviousBrief, kCount> entries_{};
};

// CMessages::InsertStringInString (0x69E040): every "~a~" is replaced by `string` while the
// result is shorter than both strings together; the buffer holds 400 characters.
SA_CORE_API void InsertStringInString(std::vector<GxtChar>& text, const GxtChar* string);

}
