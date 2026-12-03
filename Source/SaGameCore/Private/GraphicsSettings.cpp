// The port's graphics settings registry and profiles (GraphicsSettings.h). Not in the executable.
#include "GraphicsSettings.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace sa::gfx {
namespace {

char Lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

bool EqualNoCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (Lower(a[i]) != Lower(b[i])) {
            return false;
        }
    }
    return true;
}

std::string Without(std::string_view text, std::string_view drop) {
    std::string out;
    for (const char c : text) {
        if (drop.find(c) == std::string_view::npos) {
            out += c;
        }
    }
    return out;
}

std::string_view Trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.remove_suffix(1);
    }
    return text;
}

std::string LowerCopy(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = Lower(c);
    }
    return out;
}

bool IsIndex(std::string_view text) {
    return !text.empty() && text.size() < 9 &&
           std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
}

bool ValidIndex(const Setting& setting, std::int32_t value) {
    return value >= 0 && value < static_cast<std::int32_t>(setting.values.size());
}

// A value the modern profile may hold: in range and not Original's alone.
bool ValidModern(const Setting& setting, std::int32_t value) {
    return ValidIndex(setting, value) && !setting.values[static_cast<std::size_t>(value)].originalOnly;
}

}

const char* CategoryName(Category category) {
    switch (category) {
    case Category::Display: return "Display";
    case Category::Quality: return "Quality";
    case Category::Upscaling: return "Upscaling & frame generation";
    case Category::Effects: return "Effects";
    case Category::ViewDistance: return "View distance";
    case Category::Performance: return "Performance";
    }
    return "";
}

std::int32_t ChooseModernAa(bool dlaaAvailable) {
    return dlaaAvailable ? kAaDlaa : kModernAa;
}

bool IsTemporalAntiAliasing(std::int32_t engineMethod) {
    return engineMethod == 2 || engineMethod == 4;  // AAM_TemporalAA, AAM_TSR
}

WorldFade ChooseWorldFade(bool ditherSwitch, bool alphaSwitch, std::int32_t engineMethod) {
    if (ditherSwitch) {
        return WorldFade::Dither;
    }
    if (alphaSwitch) {
        return WorldFade::Blend;
    }
    return IsTemporalAntiAliasing(engineMethod) ? WorldFade::Dither : WorldFade::Blend;
}

const char* WorldFadeName(WorldFade fade) {
    return fade == WorldFade::Dither ? "dithered" : "blended";
}

const char* PresetName(Preset preset) {
    switch (preset) {
    case Preset::Low: return "Low";
    case Preset::Medium: return "Medium";
    case Preset::High: return "High";
    case Preset::Ultra: return "Ultra";
    case Preset::Custom: return "Custom";
    }
    return "";
}

bool Registry::Add(Setting setting, std::string* error) {
    const auto fail = [&](const std::string& why) {
        if (error) {
            *error = setting.id + ": " + why;
        }
        return false;
    };
    if (setting.id.empty() || setting.id.find_first_of(" \t=:,;[]") != std::string::npos) {
        return fail("the id is empty or has a space or one of =:,;[]");
    }
    if (setting.id == "mode" || setting.id == "preset") {
        return fail("the id is reserved");
    }
    if (Find(setting.id)) {
        return fail("the id is taken");
    }
    if (setting.values.empty()) {
        return fail("no values");
    }
    for (const Value& value : setting.values) {
        if (value.name.empty() || value.name.find_first_of("\r\n,") != std::string::npos) {
            return fail("a value name is empty or has a line break or a comma");
        }
    }
    if (!ValidIndex(setting, setting.original) || !ValidModern(setting, setting.modern)) {
        return fail("the original value is out of range, or the modern one is out of range or original-only");
    }
    for (const std::int32_t preset : setting.presets) {
        if (preset != -1 && !ValidModern(setting, preset)) {
            return fail("a preset value is out of range or original-only");
        }
    }
    for (const RetiredValue& retired : setting.retired) {
        if (retired.name.empty() || FindValue(setting, retired.name) >= 0) {
            return fail("a retired value's name is empty or still a value: " + retired.name);
        }
        if (retired.replacement != -1 && !ValidModern(setting, retired.replacement)) {
            return fail("a retired value's replacement is out of range or original-only: " + retired.name);
        }
    }
    settings_.push_back(std::move(setting));
    return true;
}

const Setting* Registry::Find(std::string_view id) const {
    for (const Setting& setting : settings_) {
        if (EqualNoCase(setting.id, id)) {
            return &setting;
        }
    }
    return nullptr;
}

bool Registry::SetModernDefault(std::string_view id, std::int32_t value) {
    for (Setting& setting : settings_) {
        if (EqualNoCase(setting.id, id)) {
            if (!ValidModern(setting, value)) {
                return false;
            }
            for (std::int32_t& preset : setting.presets) {
                if (preset == setting.modern) {
                    preset = value;
                }
            }
            setting.modern = value;
            return true;
        }
    }
    return false;
}

std::int32_t Registry::FindValue(const Setting& setting, std::string_view name) {
    name = Trim(name);
    const std::int32_t count = static_cast<std::int32_t>(setting.values.size());
    for (std::int32_t i = 0; i < count; ++i) {
        if (EqualNoCase(setting.values[i].name, name)) {
            return i;
        }
    }
    const std::string compact = Without(name, " ");
    for (std::int32_t i = 0; i < count; ++i) {
        if (EqualNoCase(Without(setting.values[i].name, " "), compact)) {
            return i;
        }
    }
    const std::string bare = Without(name, " %");
    for (std::int32_t i = 0; i < count; ++i) {
        if (EqualNoCase(Without(setting.values[i].name, " %"), bare)) {
            return i;
        }
    }
    if (IsIndex(name)) {
        const std::int32_t index = std::atoi(std::string(name).c_str());
        return index < count ? index : -1;
    }
    return -1;
}

void Profile::SetMode(Mode mode) {
    mode_ = mode;
    runMode_.reset();
}

std::int32_t Profile::Resolve(const Setting& setting, const std::map<std::string, std::string, std::less<>>& values) const {
    const auto it = values.find(setting.id);
    if (it == values.end()) {
        return -1;
    }
    return Registry::FindValue(setting, it->second);
}

std::int32_t Profile::ModernValue(std::string_view id) const {
    const Setting* setting = registry_->Find(id);
    if (!setting) {
        return -1;
    }
    const std::int32_t value = Resolve(*setting, modern_);
    return ValidModern(*setting, value) ? value : setting->modern;
}

std::int32_t Profile::Value(std::string_view id) const {
    const Setting* setting = registry_->Find(id);
    if (!setting) {
        return -1;
    }
    const std::int32_t overridden = Resolve(*setting, overrides_);
    if (overridden >= 0) {
        return overridden;
    }
    if (GetMode() == Mode::Original && setting->scope == Scope::Look) {
        return setting->original;
    }
    return ModernValue(id);
}

bool ValueNeedsMet(const Profile& profile, const Setting& setting, std::int32_t value) {
    if (value < 0 || value >= static_cast<std::int32_t>(setting.values.size())) {
        return true;
    }
    const Value& entry = setting.values[static_cast<std::size_t>(value)];
    if (entry.needsSetting.empty() || !profile.GetRegistry().Find(entry.needsSetting)) {
        return true;
    }
    const std::int32_t other = profile.Value(entry.needsSetting);
    for (const std::int32_t allowed : entry.needsValues) {
        if (other == allowed) {
            return true;
        }
    }
    return false;
}

bool Profile::SetModernValue(std::string_view id, std::int32_t value) {
    const Setting* setting = registry_->Find(id);
    if (!setting || !ValidModern(*setting, value)) {
        return false;
    }
    modern_[setting->id] = setting->values[value].name;
    overrides_.erase(setting->id);
    return true;
}

void Profile::ApplyPreset(Preset preset) {
    if (preset == Preset::Custom) {
        return;
    }
    for (const Setting& setting : registry_->Settings()) {
        const std::int32_t value = setting.presets[static_cast<std::size_t>(preset)];
        if (value >= 0) {
            SetModernValue(setting.id, value);
        }
    }
}

Preset Profile::CurrentPreset() const {
    for (std::int32_t p = 0; p < kPresetCount; ++p) {
        bool matches = true;
        bool covers = false;
        for (const Setting& setting : registry_->Settings()) {
            const std::int32_t value = setting.presets[static_cast<std::size_t>(p)];
            if (value >= 0) {
                covers = true;
                if (ModernValue(setting.id) != value) {
                    matches = false;
                    break;
                }
            }
        }
        if (covers && matches) {
            return static_cast<Preset>(p);
        }
    }
    return Preset::Custom;
}

void Profile::ResetModern() {
    // Values of settings this build does not register are kept: they belong to another build.
    for (const Setting& setting : registry_->Settings()) {
        modern_.erase(setting.id);
        overrides_.erase(setting.id);
    }
}

std::string Profile::Write() const {
    std::string out = "; SA-Unreal graphics settings (the graphics menu, F10 in the game). Not part of the original game.\n";
    out += "; mode=original applies the original game's look; [modern] keeps the modern choices for mode=modern.\n";
    out += std::string("mode=") + (mode_ == Mode::Original ? "original" : "modern") + "\n";
    const auto section = [&](const char* name, Scope scope) {
        out += std::string("\n[") + name + "]\n";
        for (const Setting& setting : registry_->Settings()) {
            if (setting.scope == scope) {
                out += setting.id + "=" + setting.values[ModernValue(setting.id)].name + "\n";
            }
        }
    };
    section("shared", Scope::Shared);
    section("modern", Scope::Look);
    // Values this build does not know (another build's options) stay in the file.
    bool first = true;
    for (const auto& [id, name] : modern_) {
        if (!registry_->Find(id)) {
            if (first) {
                out += "\n[other]\n";
                first = false;
            }
            out += id + "=" + name + "\n";
        }
    }
    return out;
}

std::vector<std::string> Profile::Read(std::string_view text) {
    std::vector<std::string> warnings;
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        std::string_view line = Trim(text.substr(0, end));
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        if (line.empty() || line.front() == ';' || line.front() == '#' || line.front() == '[') {
            continue;
        }
        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos) {
            warnings.push_back("not key=value: " + std::string(line));
            continue;
        }
        const std::string key = LowerCopy(Trim(line.substr(0, equals)));
        const std::string_view value = Trim(line.substr(equals + 1));
        if (key == "mode") {
            if (EqualNoCase(value, "original")) {
                mode_ = Mode::Original;
            } else if (EqualNoCase(value, "modern")) {
                mode_ = Mode::Modern;
            } else {
                warnings.push_back("mode is neither original nor modern: " + std::string(value));
            }
            continue;
        }
        if (key.empty()) {
            warnings.push_back("no key: " + std::string(line));
            continue;
        }
        if (const Setting* setting = registry_->Find(key)) {
            std::int32_t index = Registry::FindValue(*setting, value);
            if (index < 0) {
                const auto retired = std::find_if(setting->retired.begin(), setting->retired.end(),
                                                  [&](const RetiredValue& r) { return EqualNoCase(r.name, value); });
                if (retired == setting->retired.end()) {
                    warnings.push_back(key + " has no value " + std::string(value));
                    continue;
                }
                index = retired->replacement >= 0 ? retired->replacement : setting->modern;
                warnings.push_back(key + "=" + std::string(value) + " is no longer offered; " +
                                   (retired->replacement >= 0 ? setting->values[index].name : std::string("the default")) +
                                   " instead");
                if (retired->replacement < 0) {
                    // The default follows the machine (SetModernDefault): left unset, not written down.
                    modern_.erase(setting->id);
                    continue;
                }
            } else if (setting->values[static_cast<std::size_t>(index)].originalOnly) {
                warnings.push_back(key + "=" + std::string(value) + " is the Original mode's alone; the default instead");
                modern_.erase(setting->id);
                continue;
            }
            modern_[setting->id] = setting->values[index].name;
        } else {
            // Kept as it is: an option of another build, or one registered later.
            modern_[key] = std::string(value);
        }
    }
    return warnings;
}

std::vector<std::string> Profile::ApplyOverrides(std::string_view list) {
    std::vector<std::string> unknown;
    while (!list.empty()) {
        const std::size_t comma = list.find(',');
        const std::string_view item = Trim(list.substr(0, comma));
        list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
        if (item.empty()) {
            continue;
        }
        const std::size_t colon = item.find(':');
        const std::string_view key = Trim(item.substr(0, colon));
        const std::string_view value = colon == std::string_view::npos ? std::string_view("1") : Trim(item.substr(colon + 1));
        if (EqualNoCase(key, "mode")) {
            if (EqualNoCase(value, "original")) {
                runMode_ = Mode::Original;
            } else if (EqualNoCase(value, "modern")) {
                runMode_ = Mode::Modern;
            } else {
                unknown.emplace_back(item);
            }
            continue;
        }
        if (EqualNoCase(key, "preset")) {
            bool found = false;
            for (std::int32_t p = 0; p < kPresetCount; ++p) {
                if (EqualNoCase(value, PresetName(static_cast<Preset>(p)))) {
                    // On a copy of the modern values: a run's preset is not saved either.
                    for (const Setting& setting : registry_->Settings()) {
                        const std::int32_t v = setting.presets[static_cast<std::size_t>(p)];
                        if (v >= 0) {
                            overrides_[setting.id] = setting.values[v].name;
                        }
                    }
                    found = true;
                }
            }
            if (!found) {
                unknown.emplace_back(item);
            }
            continue;
        }
        const Setting* setting = registry_->Find(key);
        const std::int32_t index = setting ? Registry::FindValue(*setting, value) : -1;
        if (index < 0) {
            unknown.emplace_back(item);
            continue;
        }
        overrides_[setting->id] = setting->values[index].name;
    }
    return unknown;
}

std::string Profile::Switches() const {
    std::string out;
    for (const Setting& setting : registry_->Settings()) {
        const std::string& switches = setting.values[Value(setting.id)].switches;
        if (!switches.empty()) {
            if (!out.empty()) {
                out += ' ';
            }
            out += switches;
        }
    }
    return out;
}

std::vector<std::string> Profile::PendingRestart(const Profile& running) const {
    std::vector<std::string> ids;
    for (const Setting& setting : registry_->Settings()) {
        if (setting.applies == Applies::Restart && Value(setting.id) != running.Value(setting.id)) {
            ids.push_back(setting.id);
        }
    }
    return ids;
}

}
