// The game menu's settings: each page's defaults (SetDefaultPreferences), the redefine screen's
// rows and the texts of the bindings from gta_sa.exe 1.0 US, and the port's settings file
// (GameMenu.h, docs/notes/game-menu.ru.md).
#include "GameMenu.h"

#include <charconv>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <type_traits>

namespace sa::menu {

void SetDefaultPreferences(MenuSettings& s, std::int32_t page) {
    // CMenuManager::SetDefaultPreferences (0x573AE0). The executable also sets the audio
    // engine's volumes and switches (the host applies MenuSettings every frame), the gamma
    // (CGamma::SetGamma(0.5): brightness 256 is the same gamma), CRenderer::ms_lodDistScale
    // (= drawDistance), m_nDisplayVideoMode, the map legend's blip filters (+0x45..+0x49, not
    // ported) and m_nPrefsAntiAliasingDisp with the level.
    switch (page) {
    case 3:
        s.sfxVolume = 64;          // +0x4F
        s.radioVolume = 64;        // +0x50
        s.radioStation = 1;        // +0x4E
        s.radioEq = true;          // +0x51
        s.radioAutoSelect = true;  // +0x4D
        s.tracksAutoScan = false;  // +0xC5
        s.radioMode = 0;           // +0xB0
        return;
    case 4:
    case 27:
        s.fxQuality = 2;           // Fx_c::SetFxQuality(2)
        s.brightness = 256;        // +0x3C
        s.drawDistance = 1.2f;     // +0x40, 0x3F99999A
        s.frameLimiter = true;     // +0x4C
        s.hud = true;              // +0x21
        s.savePhotos = true;       // +0xE8
        s.mipMapping = true;       // +0xC4
        s.antialiasing = 1;        // +0xC8 / +0xCC
        s.widescreen = false;      // +0x4B
        s.mapLegend = false;       // +0x4A
        s.radarMode = 0;           // +0x24
        s.subtitles = false;       // +0x44
        return;
    case 36:
        s.controlMethod = 0;               // +0xD0
        s.invertMouseY = false;            // 0xBA6745
        s.mouseSteering = false;           // CVehicle::m_bEnableMouseSteering (0xC1CC02)
        s.mouseAccelHorizontal = 0.0025f;  // CCamera::m_fMouseAccelHorzntl (0xB6EC1C), 0x3B23D70A
        s.mouseFlying = true;              // CVehicle::m_bEnableMouseFlying (0xC1CC03)
        s.padFlags = {};                   // +0xB1..+0xB6
        return;
    default:
        return;
    }
}

std::vector<BindingRow> BindingRows(bool inVehicle, bool joypad) {
    // The row names of DrawControllerSetupScreen (0x57F300) by their index in its array, and the
    // rows' name indices (0x865598 on foot, 0x865608 in a vehicle). Index 10 is FEC_COY on foot
    // and FEC_TSK in a vehicle, 4 and 5 FEC_FOR / FEC_BAC or FEC_ACC / FEC_BRA.
    static const char* const kNames[43] = {
        "FEC_FIR", "FEC_FIA", "FEC_NWE", "FEC_PWE", "FEC_FOR", "FEC_BAC", "FEC_LEF", "FEC_RIG", "FEC_PLU", "FEC_PLD",
        "FEC_COY", "FEC_CON", "FEC_GPF", "FEC_GPB", "FEC_ZIN", "FEC_ZOT", "FEC_EEX", "FEC_RSC", "FEC_RSP", "FEC_RTS",
        "FEC_HRN", "FEC_SUB", "FEC_CMR", "FEC_JMP", "FEC_SPN", "FEC_HND", "FEC_TAR", "FEC_CRO", "FEC_ANS", "FEC_PDW",
        "FEC_TFL", "FEC_TFR", "FEC_TFU", "FEC_TFD", "FEC_LBA", "FEC_VML", "FEC_LOL", "FEC_LOR", "FEC_LDU", "FEC_LUD",
        nullptr, nullptr, "FEC_CEN"};
    static const std::int32_t kFoot[28] = {0, 2, 3, 12, 13, 11, 10, 4, 5, 6, 7, 14, 15, 16, 22, 23, 24, 26, 27, 28, 29,
                                           34, 36, 37, 38, 39, 42, 1};
    static const std::int32_t kCar[25] = {0, 1, 4, 5, 6, 7, 8, 9, 16, 10, 17, 18, 19, 20, 21, 22, 25, 34, 35, 36, 37,
                                          30, 31, 32, 33};
    std::vector<BindingRow> rows;
    if (!inVehicle) {
        // DrawControllerBound's action of each name on foot; 36 and 37 (first-person look left
        // and right) only with a pad.
        const std::int32_t count = joypad ? 28 : 22;
        for (std::int32_t i = 0; i < count; ++i) {
            const std::int32_t name = kFoot[i];
            std::int32_t action = -1;
            switch (name) {
            case 0: case 1: case 2: case 3: case 4: case 5: case 6: case 7: action = name; break;
            case 10: action = 47; break;
            case 11: action = 48; break;
            case 12: action = 49; break;
            case 13: action = 50; break;
            case 14: action = 8; break;
            case 15: action = 9; break;
            case 16: action = 10; break;
            case 22: action = 11; break;
            case 23: action = 12; break;
            case 24: action = 13; break;
            case 26: action = 45; break;
            case 27: action = 15; break;
            case 28: action = 16; break;
            case 29: action = 17; break;
            case 34: action = 14; break;
            case 36: action = joypad ? 32 : -1; break;
            case 37: action = joypad ? 33 : -1; break;
            case 38: action = 51; break;
            case 39: action = 52; break;
            case 42: action = 44; break;
            default: break;
            }
            rows.push_back({kNames[name], action});
        }
        return rows;
    }
    for (const std::int32_t name : kCar) {
        std::int32_t action = -1;
        switch (name) {
        case 0: action = 18; break;
        case 1: action = 19; break;
        case 4: action = 24; break;
        case 5: action = 25; break;
        case 6: action = 20; break;
        case 7: action = 21; break;
        case 8: action = 22; break;
        case 9: action = 23; break;
        case 10: action = 47; break;
        case 16: action = 10; break;
        case 17: action = 26; break;
        case 18: action = 27; break;
        case 19: action = 28; break;
        case 20: action = 29; break;
        case 21: action = 30; break;
        case 22: action = 11; break;
        case 25: action = 31; break;
        case 30: action = 38; break;
        case 31: action = 39; break;
        case 32: action = 41; break;
        case 33: action = 40; break;
        case 34: action = 36; break;
        case 35: action = 37; break;
        case 36: action = 34; break;
        case 37: action = 35; break;
        default: break;
        }
        const char* key = name == 4 ? "FEC_ACC" : name == 5 ? "FEC_BRA" : name == 10 ? "FEC_TSK" : kNames[name];
        rows.push_back({key, action});
    }
    return rows;
}

Text KeyboardBindingText(std::int32_t keyCode, std::uint8_t language) {
    // GetControllerSettingTextKeyBoard (0x52FE10).
    using namespace rs_key;
    if (keyCode == Null) {
        return {};
    }
    if (keyCode >= 0 && keyCode < 0x100) {
        if (keyCode == '*') return Gxt("FEC_AST");
        if (keyCode == ' ') return Gxt("FEC_SPC");
        if (keyCode == '^' && language == 2) return English("|");
        if (keyCode == 0xB2 && language == 1) return English("2");
        // The font's character for the code (0x719360 maps codes above 0x7F through the font's
        // table, not ported: they read as '#', which the executable shows for a code it has no
        // character for).
        const char c = keyCode >= 0x20 && keyCode < 0x7F ? static_cast<char>(keyCode) : '#';
        return English(std::string(1, c));
    }
    if (keyCode >= F1 && keyCode <= F12) {
        Text text = Gxt("FEC_FNC");
        text.number = keyCode - 1000;
        return text;
    }
    const auto numpad = [](std::int32_t number) {
        Text text = Gxt("FEC_NMN");
        text.number = number;
        return text;
    };
    switch (keyCode) {
    case Ins: return Gxt("FEC_IRT");
    case Del: return Gxt("FEC_DLL");
    case Home: return Gxt("FEC_HME");
    case End: return Gxt("FEC_END");
    case PgUp: return Gxt("FEC_PGU");
    case PgDn: return Gxt("FEC_PGD");
    case Up: return Gxt("FEC_UPA");
    case Down: return Gxt("FEC_DWA");
    case Left: return Gxt("FEC_LFA");
    case Right: return Gxt("FEC_RFA");
    case Divide: return Gxt("FEC_FWS");
    case Times: return Gxt("FECSTAR");
    case Plus: return Gxt("FEC_PLS");
    case Minus: return Gxt("FEC_MIN");
    case PadDel: return Gxt("FEC_DOT");
    case PadEnd: return numpad(1);
    case PadDown: return numpad(2);
    case PadPgDn: return numpad(3);
    case PadLeft: return numpad(4);
    case Pad5: return numpad(5);
    case NumLock: return Gxt("FEC_NLK");
    case PadRight: return numpad(6);
    case PadHome: return numpad(7);
    case PadUp: return numpad(8);
    case PadPgUp: return numpad(9);
    case PadIns: return numpad(0);
    case PadEnter: return Gxt("FEC_ETR");
    case Scroll: return Gxt("FEC_SLK");
    case Pause: return Gxt("FEC_PSB");
    case BackSp: return Gxt("FEC_BSP");
    case rs_key::Tab: return Gxt("FEC_TAB");
    case CapsLk: return Gxt("FEC_CLK");
    case Enter: return Gxt("FEC_RTN");
    case LShift: return Gxt("FEC_LSF");
    case RShift: return Gxt("FEC_RSF");
    case Shift: return Gxt("FEC_SFT");
    case LCtrl: return Gxt("FEC_LCT");
    case RCtrl: return Gxt("FEC_RCT");
    case LAlt: return Gxt("FEC_LAL");
    case RAlt: return Gxt("FEC_RAL");
    case LWin: return Gxt("FEC_LWD");
    case RWin: return Gxt("FEC_RWD");
    case Apps: return Gxt("FEC_WRC");
    default: return {};
    }
}

Text MouseBindingText(std::int32_t button) {
    // GetControllerSettingTextMouse (0x52F390).
    static const char* const keys[8] = {nullptr, "FEC_MSL", "FEC_MSM", "FEC_MSR", "FEC_MWF", "FEC_MWB", "FEC_MXO", "FEC_MXT"};
    return button >= 1 && button <= 7 ? Gxt(keys[button]) : Text{};
}

// ---- The settings file ------------------------------------------------------------------------

namespace {

std::string Float(float value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.9g", static_cast<double>(value));
    return buffer;
}

bool ParseInt(std::string_view text, std::int64_t& out) {
    const char* end = text.data() + text.size();
    const auto [ptr, error] = std::from_chars(text.data(), end, out);
    return error == std::errc() && ptr == end;
}

bool ParseFloat(std::string_view text, float& out) {
    std::string copy(text);
    char* end = nullptr;
    out = std::strtof(copy.c_str(), &end);
    return end && *end == '\0' && !copy.empty();
}

std::string_view Trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.remove_suffix(1);
    return text;
}

}

std::string WriteSettingsIni(const MenuSettings& s, const ControllerConfig& controls) {
    std::ostringstream out;
    out << "; SA-Unreal settings: the original menu's options (gta_sa.set's fields) and the key table.\n"
           "; Written by the game menu (docs/notes/game-menu.ru.md).\n"
           "[menu]\n";
    out << "mouse_accel=" << Float(s.mouseAccelHorizontal) << '\n';
    out << "invert_mouse_y=" << int(s.invertMouseY) << '\n';
    out << "mouse_steering=" << int(s.mouseSteering) << '\n';
    out << "mouse_flying=" << int(s.mouseFlying) << '\n';
    out << "sfx_volume=" << int(s.sfxVolume) << '\n';
    out << "radio_volume=" << int(s.radioVolume) << '\n';
    out << "radio_station=" << int(s.radioStation) << '\n';
    out << "radio_auto_select=" << int(s.radioAutoSelect) << '\n';
    out << "radio_eq=" << int(s.radioEq) << '\n';
    out << "brightness=" << s.brightness << '\n';
    out << "mip_mapping=" << int(s.mipMapping) << '\n';
    out << "tracks_auto_scan=" << int(s.tracksAutoScan) << '\n';
    out << "antialiasing=" << s.antialiasing << '\n';
    out << "fx_quality=" << s.fxQuality << '\n';
    out << "draw_distance=" << Float(s.drawDistance) << '\n';
    out << "subtitles=" << int(s.subtitles) << '\n';
    out << "widescreen=" << int(s.widescreen) << '\n';
    out << "frame_limiter=" << int(s.frameLimiter) << '\n';
    out << "video_mode=" << s.videoMode << '\n';
    out << "control_method=" << int(s.controlMethod) << '\n';
    out << "language=" << int(s.language) << '\n';
    out << "hud=" << int(s.hud) << '\n';
    out << "radar_mode=" << s.radarMode << '\n';
    out << "save_photos=" << int(s.savePhotos) << '\n';
    out << "map_legend=" << int(s.mapLegend) << '\n';
    out << "radio_mode=" << int(s.radioMode) << '\n';
    out << "user_track_index=" << s.userTrackIndex << '\n';
    for (std::size_t i = 0; i < s.padFlags.size(); ++i) {
        out << "pad_flag" << i << '=' << int(s.padFlags[i]) << '\n';
    }
    // CControllerConfigManager's table: per action, the key code and order of each type
    // (keyboard, extra key, mouse, joystick).
    out << "[controls]\n";
    for (std::size_t action = 0; action < controls.actions.size(); ++action) {
        out << "action" << action << '=';
        for (std::size_t type = 0; type < controls.actions[action].size(); ++type) {
            const ControllerKey& key = controls.actions[action][type];
            out << (type ? "," : "") << key.keyCode << '/' << key.order;
        }
        out << '\n';
    }
    return out.str();
}

std::vector<std::string> ReadSettingsIni(std::string_view text, MenuSettings& s, ControllerConfig& controls) {
    std::vector<std::string> warnings;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = std::min(text.find('\n', start), text.size());
        const std::string_view line = Trim(text.substr(start, end - start));
        start = end + 1;
        if (line.empty() || line.front() == ';' || line.front() == '[') {
            if (end >= text.size()) break;
            continue;
        }
        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos) {
            warnings.emplace_back(line);
            continue;
        }
        const std::string key(Trim(line.substr(0, equals)));
        const std::string_view value = Trim(line.substr(equals + 1));
        std::int64_t number = 0;
        float real = 0.0f;
        bool ok = true;
        const auto integer = [&](auto& field, std::int64_t low, std::int64_t high) {
            if (ParseInt(value, number) && number >= low && number <= high) {
                field = static_cast<std::remove_reference_t<decltype(field)>>(number);
            } else {
                ok = false;
            }
        };
        const auto flag = [&](bool& field) {
            if (ParseInt(value, number) && (number == 0 || number == 1)) {
                field = number != 0;
            } else {
                ok = false;
            }
        };
        if (key == "mouse_accel") { ok = ParseFloat(value, real) && real > 0.0f && real < 1.0f; if (ok) s.mouseAccelHorizontal = real; }
        else if (key == "invert_mouse_y") flag(s.invertMouseY);
        else if (key == "mouse_steering") flag(s.mouseSteering);
        else if (key == "mouse_flying") flag(s.mouseFlying);
        else if (key == "sfx_volume") integer(s.sfxVolume, 0, 64);
        else if (key == "radio_volume") integer(s.radioVolume, 0, 64);
        else if (key == "radio_station") integer(s.radioStation, 0, 255);
        else if (key == "radio_auto_select") flag(s.radioAutoSelect);
        else if (key == "radio_eq") flag(s.radioEq);
        else if (key == "brightness") integer(s.brightness, 0, 384);
        else if (key == "mip_mapping") flag(s.mipMapping);
        else if (key == "tracks_auto_scan") flag(s.tracksAutoScan);
        else if (key == "antialiasing") integer(s.antialiasing, 1, 16);
        else if (key == "fx_quality") integer(s.fxQuality, 0, 3);
        else if (key == "draw_distance") { ok = ParseFloat(value, real) && real >= 0.0f && real < 10.0f; if (ok) s.drawDistance = real; }
        else if (key == "subtitles") flag(s.subtitles);
        else if (key == "widescreen") flag(s.widescreen);
        else if (key == "frame_limiter") flag(s.frameLimiter);
        else if (key == "video_mode") integer(s.videoMode, INT32_MIN, INT32_MAX);
        else if (key == "control_method") integer(s.controlMethod, 0, 1);
        else if (key == "language") integer(s.language, 0, 4);
        else if (key == "hud") flag(s.hud);
        else if (key == "radar_mode") integer(s.radarMode, 0, 2);
        else if (key == "save_photos") flag(s.savePhotos);
        else if (key == "map_legend") flag(s.mapLegend);
        else if (key == "radio_mode") integer(s.radioMode, 0, 2);
        else if (key == "user_track_index") integer(s.userTrackIndex, 0, UINT32_MAX);
        else if (key.rfind("pad_flag", 0) == 0 && key.size() == 9 && key[8] >= '0' && key[8] < '6') flag(s.padFlags[static_cast<std::size_t>(key[8] - '0')]);
        else if (key.rfind("action", 0) == 0) {
            std::int64_t action = -1;
            ok = ParseInt(std::string_view(key).substr(6), action) && action >= 0 &&
                 action < static_cast<std::int64_t>(controls.actions.size());
            std::array<ControllerKey, controller_type::Count> keys{};
            std::size_t type = 0;
            std::string_view rest = value;
            while (ok && type < keys.size()) {
                const std::size_t comma = rest.find(',');
                const std::string_view part = rest.substr(0, comma);
                const std::size_t slash = part.find('/');
                std::int64_t code = 0, order = 0;
                ok = slash != std::string_view::npos && ParseInt(part.substr(0, slash), code) &&
                     ParseInt(part.substr(slash + 1), order) && order >= 0 && order <= 4;
                keys[type] = {static_cast<std::int32_t>(code), static_cast<std::int32_t>(order)};
                ++type;
                if (comma == std::string_view::npos) break;
                rest.remove_prefix(comma + 1);
            }
            ok = ok && type == keys.size();
            if (ok) {
                controls.actions[static_cast<std::size_t>(action)] = keys;
            }
        } else {
            ok = false;
        }
        if (!ok) {
            warnings.emplace_back(line);
        }
        if (end >= text.size()) break;
    }
    return warnings;
}

}
