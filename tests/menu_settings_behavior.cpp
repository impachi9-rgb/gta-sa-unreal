#include "MenuSettings.h"

#include <cstring>
#include <iostream>
#include <vector>

// gta_sa.set as CMenuManager::LoadSettings (0x57C8F0) reads it. The menu tail below is the
// layout of a real version 6 file (mouse 0.0003125, invert off, draw distance 1.4734375, AA 3).
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

template <typename T>
void Put(std::vector<std::uint8_t>& out, T value) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

std::vector<std::uint8_t> File() {
    std::vector<std::uint8_t> out;
    Put<std::uint32_t>(out, 6);
    for (int type = 0; type < 4; ++type) {
        for (std::uint32_t action = 0; action < 59; ++action) {
            Put(out, action);
            Put<std::uint64_t>(out, 0);
        }
    }
    const std::uint8_t tail[] = {
        0x0a, 0xd7, 0xa3, 0x39, 0x01, 0x00, 0x00, 0x1c, 0x00, 0x00, 0x01, 0x01, 0x00, 0x01, 0x00, 0x00,
        0x01, 0x00, 0x03, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x54, 0x9a, 0x99, 0xbc, 0x3f, 0x01,
        0x00, 0x00, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x1d,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5f};
    out.insert(out.end(), std::begin(tail), std::end(tail));
    return out;
}

}

int main() {
    const auto file = File();
    sa::MenuSettings settings;
    std::string error;
    Check(sa::LoadMenuSettings(file, settings, &error), "a real layout loads");
    Check(settings.mouseAccelHorizontal == 0.0003125f, "mouse sensitivity");
    Check(settings.invertMouseY, "invert flag (menu: invert off)");
    Check(settings.antialiasing == 3 && settings.fxQuality == 3, "antialiasing and effects quality");
    Check(settings.drawDistance == 1.4734375f, "draw distance");
    Check(settings.videoMode == 48 && settings.controlMethod == 0 && settings.hud, "video mode, controls, hud");

    auto broken = file;
    broken[4 + 4 * 59 * 12 + 26] = 'X';
    sa::MenuSettings untouched;
    Check(!sa::LoadMenuSettings(broken, untouched, &error) && untouched.mouseAccelHorizontal == 0.0025f,
        "a wrong marker keeps the defaults");
    auto oldVersion = file;
    oldVersion[0] = 5;
    Check(!sa::LoadMenuSettings(oldVersion, untouched, &error), "older versions are rejected");
    oldVersion[0] = 0xFF, oldVersion[1] = 0xFF, oldVersion[2] = 0xFF, oldVersion[3] = 0xFF;
    Check(!sa::LoadMenuSettings(oldVersion, untouched, &error), "a negative version is older");

    // SaveSettings (0x57C660) writes the same layout: unchanged settings give the same bytes.
    std::vector<std::uint8_t> saved;
    Check(sa::SaveMenuSettings(file, settings, saved, &error) && saved == file, "saving unchanged settings keeps the file");
    auto changed = file;
    changed[8] = 1;                        // a controller key byte is kept as loaded
    changed[4 + 4 * 59 * 12 + 55] = 7;     // the user track index comes from the settings
    auto edited = settings;
    edited.antialiasing = 4;
    edited.drawDistance = 1.8f;
    edited.hud = false;
    edited.mapLegend = true;
    edited.radioMode = 2;                  // m_RadioMode: sequential user tracks
    edited.userTrackIndex = 0x01020309;    // m_UserTrackIndex, a dword
    Check(sa::SaveMenuSettings(changed, edited, saved, &error), "saving over a valid file");
    sa::MenuSettings reloaded;
    Check(sa::LoadMenuSettings(saved, reloaded, &error) && reloaded.antialiasing == 4 && reloaded.drawDistance == 1.8f &&
              !reloaded.hud && reloaded.mapLegend && reloaded.mouseAccelHorizontal == 0.0003125f &&
              reloaded.radioMode == 2 && reloaded.userTrackIndex == 0x01020309,
          "saved settings load back");
    Check(saved.size() == changed.size() && saved[8] == 1 && saved[4 + 4 * 59 * 12 + 45] == 2 &&
              saved[4 + 4 * 59 * 12 + 55] == 9 && saved[4 + 4 * 59 * 12 + 58] == 1,
          "controls come from the previous file, the radio mode and user track index from the settings");
    Check(settings.radioMode == 0 && settings.userTrackIndex == 0, "the real layout's radio mode and user track index");
    sa::MenuSettings indexed;
    Check(sa::LoadMenuSettings(changed, indexed, &error) && indexed.userTrackIndex == 7,
          "the user track index is the dword after the map legend");
    Check(!sa::SaveMenuSettings(broken, edited, saved, &error), "no save over a file LoadSettings rejects");

    // An RTX 5070 under D3D9 accepts 2, 4 and 8 samples, as does Unreal's r.MSAACount.
    constexpr std::uint32_t kTwoFourEight = (1u << 2) | (1u << 4) | (1u << 8);
    Check(sa::MultiSampleCount(1, kTwoFourEight) == 1, "level 1 is off");
    Check(sa::MultiSampleCount(0, kTwoFourEight) == 1, "level 0 is off");
    Check(sa::MultiSampleCount(2, kTwoFourEight) == 2, "level 2 is two samples");
    Check(sa::MultiSampleCount(3, kTwoFourEight) == 2, "level 3 steps down to two samples");
    Check(sa::MultiSampleCount(4, kTwoFourEight) == 4, "level 4 is four samples");
    Check(sa::MultiSampleCount(3, kTwoFourEight | (1u << 3)) == 3, "level 3 where three samples exist");
    Check(sa::MultiSampleCount(-1, kTwoFourEight) == 8, "a negative level is a huge unsigned one");
    Check(sa::MultiSampleCount(4, 0) == 1, "no multisampling support");
    // SilentPatch's MSAAFixes: level n asks for 1 << (n - 1) samples, the level count is the
    // lowest set bit of the largest type plus one.
    Check(sa::SilentPatchMultiSampleType(1) == 1 && sa::SilentPatchMultiSampleType(2) == 2 &&
              sa::SilentPatchMultiSampleType(3) == 4 && sa::SilentPatchMultiSampleType(4) == 8 &&
              sa::SilentPatchMultiSampleType(5) == 16, "SilentPatch levels are powers of two");
    Check(sa::SilentPatchMultiSampleType(0) == 0x80000000u, "SilentPatch level 0 shifts by 31 as x86 does");
    Check(sa::MultiSampleCount(static_cast<std::int32_t>(sa::SilentPatchMultiSampleType(8)), kTwoFourEight) == 8,
          "a SilentPatch level past the device steps down to eight samples");
    Check(sa::MultiSampleCount(static_cast<std::int32_t>(sa::SilentPatchMultiSampleType(4)), kTwoFourEight) == 8,
          "SilentPatch level 4 is eight samples");
    Check(sa::SilentPatchMaxMultiSamplingLevels(8) == 4 && sa::SilentPatchMaxMultiSamplingLevels(16) == 5 &&
              sa::SilentPatchMaxMultiSamplingLevels(4) == 3 && sa::SilentPatchMaxMultiSamplingLevels(1) == 1 &&
              sa::SilentPatchMaxMultiSamplingLevels(6) == 2 && sa::SilentPatchMaxMultiSamplingLevels(0) == 1,
          "SilentPatch level counts from the largest type");
    return failures == 0 ? 0 : 1;
}
