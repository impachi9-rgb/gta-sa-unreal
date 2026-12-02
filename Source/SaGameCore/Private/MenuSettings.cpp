#include "MenuSettings.h"

#include <cstring>
#include <utility>

namespace sa {
namespace {

constexpr std::uint32_t kVersion = 6;     // SETTINGS_FILE_VERSION
constexpr std::size_t kControllerTypes = 4;
constexpr std::size_t kActions = 59;      // CONTROLLER_ACTION_COUNT

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}
    template <typename T>
    bool Read(T& out) {
        if (at_ + sizeof(T) > bytes_.size()) {
            return false;
        }
        std::memcpy(&out, bytes_.data() + at_, sizeof(T));
        at_ += sizeof(T);
        return true;
    }
    std::size_t at_{};

private:
    std::span<const std::uint8_t> bytes_;
};

bool Fail(std::string* error, const char* why) {
    if (error) {
        *error = why;
    }
    return false;
}

}

namespace {

// Where LoadSettings finds the parts SaveSettings writes back.
struct Layout {
    std::size_t menuStart{};    // after the controller key table
    std::size_t padStart{};     // after the 0x1D separator: m_bInvertPadX1 .. m_bSwapPadAxis2
    std::size_t tailStart{};    // after m_bMapLegend: m_UserTrackIndex, the subsystem, '_'
    std::size_t end{};          // after '_'
};

bool Parse(std::span<const std::uint8_t> file, MenuSettings& settings, Layout& layout, std::string* error) {
    Reader in(file);
    // CMenuManager::LoadSettings (0x57C981, JL) compares the version as a signed int: a negative one
    // is older.
    std::int32_t version{};
    if (!in.Read(version) || version < static_cast<std::int32_t>(kVersion)) {
        return Fail(error, "not a version 6 gta_sa.set");
    }
    // CControllerConfigManager::LoadSettings checks every action id in order.
    for (std::size_t type = 0; type < kControllerTypes; ++type) {
        for (std::uint32_t action = 0; action < kActions; ++action) {
            std::uint32_t id{};
            std::uint8_t keys[8];
            if (!in.Read(id) || id != action || !in.Read(keys)) {
                return Fail(error, "the controller key table does not match");
            }
        }
    }
    layout.menuStart = in.at_;
    MenuSettings s = settings;
    std::uint8_t t{}, separator{}, underscore{};
    std::uint8_t pad[6], userTrack{}, rwSubsystem{};
    bool ok = in.Read(s.mouseAccelHorizontal) && in.Read(s.invertMouseY) && in.Read(s.mouseSteering) &&
        in.Read(s.mouseFlying) && in.Read(s.sfxVolume) && in.Read(s.radioVolume) && in.Read(s.radioStation) &&
        in.Read(s.radioAutoSelect) && in.Read(s.radioEq) && in.Read(s.brightness) && in.Read(s.mipMapping) &&
        in.Read(s.tracksAutoScan) && in.Read(s.antialiasing) && in.Read(s.fxQuality) && in.Read(t) &&
        in.Read(s.drawDistance) && in.Read(s.subtitles) && in.Read(s.widescreen) && in.Read(s.frameLimiter) &&
        in.Read(s.videoMode) && in.Read(s.controlMethod) && in.Read(s.language) && in.Read(s.hud) &&
        in.Read(s.radarMode) && in.Read(s.radioMode) && in.Read(s.savePhotos) && in.Read(separator);
    layout.padStart = in.at_;
    ok = ok && in.Read(pad) && in.Read(s.mapLegend);
    layout.tailStart = in.at_;
    ok = ok && in.Read(userTrack) && in.Read(rwSubsystem);
    if (ok) {
        // The user track index and the RenderWare subsystem are wider than a byte in the file;
        // the '_' marker is the last byte.
        while (in.Read(underscore) && underscore != '_') {
        }
    }
    if (!ok || t != 'T' || separator != 0x1D || underscore != '_') {
        return Fail(error, "the menu settings markers do not match");
    }
    layout.end = in.at_;
    // m_UserTrackIndex is a dword at the start of the tail (CMenuManager::LoadSettings reads 4 bytes).
    for (std::size_t i = 0; i < s.padFlags.size(); ++i) {
        s.padFlags[i] = pad[i] != 0;
    }
    if (layout.tailStart + 4 < layout.end) {
        std::memcpy(&s.userTrackIndex, file.data() + layout.tailStart, 4);
    }
    settings = s;
    return true;
}

template <typename T>
void Put(std::vector<std::uint8_t>& out, const T& value) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

}

bool LoadMenuSettings(std::span<const std::uint8_t> file, MenuSettings& settings, std::string* error) {
    Layout layout;
    return Parse(file, settings, layout, error);
}

bool SaveMenuSettings(std::span<const std::uint8_t> previous, const MenuSettings& settings,
                      std::vector<std::uint8_t>& out, std::string* error) {
    MenuSettings loaded;
    Layout layout;
    if (!Parse(previous, loaded, layout, error)) {
        return false;
    }
    std::vector<std::uint8_t> file;
    Put(file, kVersion);
    // ControlsManager.SaveSettings: the bindings as loaded (redefinition is not ported).
    file.insert(file.end(), previous.begin() + 4, previous.begin() + static_cast<std::ptrdiff_t>(layout.menuStart));
    const auto byte = [&file](bool value) { file.push_back(value ? 1 : 0); };
    Put(file, settings.mouseAccelHorizontal);
    byte(settings.invertMouseY);
    byte(settings.mouseSteering);
    byte(settings.mouseFlying);
    Put(file, settings.sfxVolume);
    Put(file, settings.radioVolume);
    Put(file, settings.radioStation);
    byte(settings.radioAutoSelect);
    byte(settings.radioEq);
    Put(file, settings.brightness);
    byte(settings.mipMapping);
    byte(settings.tracksAutoScan);
    Put(file, settings.antialiasing);     // m_nPrefsAntialiasing
    Put(file, settings.fxQuality);
    file.push_back('T');
    Put(file, settings.drawDistance);
    byte(settings.subtitles);
    byte(settings.widescreen);
    byte(settings.frameLimiter);
    Put(file, settings.videoMode);
    Put(file, settings.controlMethod);
    Put(file, settings.language);
    byte(settings.hud);
    Put(file, settings.radarMode);
    Put(file, settings.radioMode);
    byte(settings.savePhotos);
    file.push_back(0x1D);
    file.insert(file.end(), previous.begin() + static_cast<std::ptrdiff_t>(layout.padStart),
                previous.begin() + static_cast<std::ptrdiff_t>(layout.padStart + 6));
    byte(settings.mapLegend);
    const std::size_t tail = file.size();
    file.insert(file.end(), previous.begin() + static_cast<std::ptrdiff_t>(layout.tailStart),
                previous.begin() + static_cast<std::ptrdiff_t>(layout.end));
    if (layout.tailStart + 4 < layout.end) {
        std::memcpy(file.data() + tail, &settings.userTrackIndex, 4);
    }
    out = std::move(file);
    return true;
}

std::uint32_t MultiSampleCount(std::int32_t level, std::uint32_t supportedCounts) {
    // The start-up enumeration tries types 2..16, so a larger level is first clamped to the
    // most the device supports; either way the result is the largest supported count <= level.
    std::uint32_t samples = static_cast<std::uint32_t>(level);
    if (samples > 16) {
        samples = 16;
    }
    for (; samples >= 2; --samples) {
        if (supportedCounts & (1u << samples)) {
            return samples;
        }
    }
    return 1;
}

std::uint32_t SilentPatchMultiSampleType(std::int32_t level) {
    return 1u << ((static_cast<std::uint32_t>(level) - 1u) & 31u);
}

std::uint32_t SilentPatchMaxMultiSamplingLevels(std::uint32_t maxType) {
    if (maxType == 0) {
        return 1;
    }
    std::uint32_t option = 0;
    while ((maxType & (1u << option)) == 0) {
        ++option;
    }
    return option + 1;
}

}
