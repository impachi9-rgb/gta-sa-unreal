#pragma once
#include "Font.h"
#include <array>
#include <functional>
#include <string>
#include <string_view>

namespace sa::ui {
struct HelpBoxBlockers {
    bool bigMessage{}, garageMessage{}, replayPlayback{}, cutsceneRunning{}, cutsceneProcessing{};
};
struct HelpBoxInputs {
    float timeStep{1.f};
    bool cutsceneRunning{}, wideScreen{}, primaryBigMessage{}, bigMessage{}, garageMessage{};
    float boxWidth{200.f}, verticalOffset{150.f};
    bool menuInUse{};
    float statValue{};
    const GxtChar* statName{};
};
// CHud's fields at their native widths; the timers are manipulated as signed dwords by DrawHelpText.
struct HelpBoxState {
    std::array<GxtChar,400> message{}, last{}, toPrint{};
    float displayTime{1.f};
    bool permanent{}, quick{};
    float statUpdate{};
    std::uint16_t maxStatValue{1000}, statId{};
    std::int32_t state{};
    std::uint32_t fadeTimer{}, timer{};
};
class SA_CORE_API HelpBox {
public:
    HelpBoxState data;
    // 0x588BE0 / 0x588E30 / 0x588D40. Null text is the native clear operation.
    void SetHelpMessage(const GxtChar* text, bool quick=false, bool permanent=false, bool addToBrief=false,
                        const HelpBoxBlockers& blockers={});
    void SetHelpMessageWithNumber(const GxtChar* text, std::int32_t number, bool quick, bool permanent,
                                  const HelpBoxBlockers& blockers={});
    void SetHelpMessageStatUpdate(bool increase, std::uint16_t stat, float difference, float maximum,
                                  const HelpBoxBlockers& blockers={});
    void DrawHelpText(DrawList& list, Font& font, const Screen& screen, const HelpBoxInputs& inputs);
    bool HelpMessageDisplayed() const { return data.state!=0; }
    // Controller configuration is a host service; insertion itself is 0x69E160.
    std::function<std::string(std::string_view)> controlKeyLabel;
    void InsertPlayerControlKeys(std::array<GxtChar,400>& text) const;
    bool IsThisHelpMessageDisplayed(const GxtChar* text) const;
    std::function<void(const GxtChar*)> addPreviousBrief;
    std::vector<std::int32_t> TakeAudioEvents();
private:
    std::vector<std::int32_t> audioEvents_;
};
}
