#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The port's graphics settings (docs/notes/graphics-settings.ru.md, docs/adr/0154-graphics-settings.ru.md).
// Nothing here is in the executable: these are the port's own options. The registry
// describes every graphics option once: its id, category, values, the value "Original" gives
// it, its default under "Modern", its preset values, and whether it applies at once or at the
// next start. A profile holds the player's choice: the mode (Original or Modern), the modern
// values, and the run's overrides from -SaGfx=. The ini file, -SaGfx= and the menus all go
// through it, so an option appears everywhere by being registered.
namespace sa::gfx {

enum class Category : std::uint8_t { Display, Quality, Upscaling, Effects, ViewDistance, Performance };
inline constexpr std::int32_t kCategoryCount = 6;
SA_CORE_API const char* CategoryName(Category category);

// Live: the host applies the value at once. Restart: the value's switches are read when the game
// starts, so a change takes effect at the next start.
enum class Applies : std::uint8_t { Live, Restart };

// Look: part of the picture; "Original" sets it to its original value. Shared: the player's own
// setting in both modes (a frame limit, a performance option that does not change the look).
enum class Scope : std::uint8_t { Look, Shared };

enum class Mode : std::uint8_t { Original, Modern };

enum class Preset : std::uint8_t { Low, Medium, High, Ultra, Custom };
inline constexpr std::int32_t kPresetCount = 4;
SA_CORE_API const char* PresetName(Preset preset);

// The values of the "aa" setting in the catalog's order (GraphicsSettingsCatalog.cpp; the host
// maps them to r.AntiAliasingMethod, SaGraphicsOptions.cpp). The renderer is deferred only
// (docs/adr/0159-deferred-only.ru.md): there is no MSAA. The modern menu offers DLAA, TSR, TAA,
// SMAA and Off (docs/adr/0207-aa-menu-tsr-history.ru.md); GameMenu is Original's value only: it
// follows the original Display menu's antialiasing level, off draws none, any level SMAA.
// Indices are never saved (the ini keeps value names), so the order may change.
enum AntiAliasing : std::int32_t { kAaDlaa, kAaTsr, kAaTaa, kAaSmaa, kAaOff, kAaGameMenu };
// The modern default where DLAA cannot run, and the catalog's registered default: TSR at 100 %
// is the sharpest of Unreal's own temporal methods on thin alpha-tested detail (wires, fences,
// foliage). The host makes DLAA the default where NVIDIA's plugin is installed and the card runs
// it (ChooseModernAa, SetModernDefault; ADR 0207).
inline constexpr std::int32_t kModernAa = kAaTsr;
// The modern anti-aliasing for this machine: DLAA where it is available, else kModernAa.
SA_CORE_API std::int32_t ChooseModernAa(bool dlaaAvailable);

// How a fading world model is drawn (docs/adr/0162-lod-fade-dither-temporal.ru.md). The executable
// alpha-blends it (CVisibilityPlugins::RenderEntity 0x732B40, CalculateFadingAtomicAlpha 0x732500):
// the port moves it into a blended set. Dither keeps it in its own opaque material, which discards
// pixels by a noise that moves with the temporal jitter, so a temporal method resolves a fade and
// the model stays in the G-buffer (lit, shadowed) while it fades. Without a history (SMAA, FXAA,
// none) the same noise is a fixed pattern of holes (bug 39), so the fade blends there.
enum class WorldFade : std::uint8_t { Blend, Dither };
// r.AntiAliasingMethod (EAntiAliasingMethod) keeps a history: TAA 2 and TSR 4. DLAA and the vendor
// upscalers replace TSR's pass and keep its method (SaGraphicsOptions.cpp); None 0, FXAA 1 and
// SMAA 5 draw each frame on its own.
SA_CORE_API bool IsTemporalAntiAliasing(std::int32_t engineMethod);
// The run's choice: -SaFadeDither dithers with any method (a diagnostic, it wins over the other),
// -SaFadeAlpha blends (lodfade's "Original" and "Per object blended" add it), else the fade
// dithers exactly when the engine's method is temporal.
SA_CORE_API WorldFade ChooseWorldFade(bool ditherSwitch, bool alphaSwitch, std::int32_t engineMethod);
SA_CORE_API const char* WorldFadeName(WorldFade fade);

struct SA_CORE_API Value {
    std::string name;      // shown in the menus and written to the ini
    std::string note;      // a short cost or remark, may be empty
    std::string switches;  // command-line switches this value adds at start ("-SaLodFadeExe"), may be empty
    // The value works only while another setting has one of these values (ray-traced reflections
    // need the sun's lit materials: "light" Sun or Sun RT). Empty: no condition. The menus skip it
    // while the condition does not hold; a value chosen anyway (an ini, -SaGfx=) reaches the host,
    // which falls back and says so.
    std::string needsSetting;
    std::vector<std::int32_t> needsValues;
    // Only the Original mode has this value (the "aa" option's Game menu): the modern menus skip
    // it, SetModernValue refuses it, and an ini's modern value naming it loads as the default with
    // a warning. A run's -SaGfx= override may still choose it (a diagnostic).
    bool originalOnly = false;
};

// A value a setting no longer has, which an older ini may still name: it loads as 'replacement'
// (an index into the values; -1: the setting's modern default), with a warning.
struct SA_CORE_API RetiredValue {
    std::string name;
    std::int32_t replacement = -1;
};

struct SA_CORE_API Setting {
    std::string id;           // the ini key and the -SaGfx= key: lower case, no spaces
    std::string label;
    std::string description;  // one or two sentences for the modern screen
    Category category = Category::Effects;
    std::vector<Value> values;
    Scope scope = Scope::Look;
    std::int32_t original = 0;  // the value of Mode::Original (Scope::Look)
    std::int32_t modern = 0;    // the default of Mode::Modern
    // The value of each preset (Low, Medium, High, Ultra); -1: the presets leave it alone.
    std::array<std::int32_t, kPresetCount> presets{-1, -1, -1, -1};
    Applies applies = Applies::Live;
    // An ADR or a note that describes the deviation, shown in the description's tail.
    std::string reference;
    // Values removed from the setting that older files may still name (Profile::Read).
    std::vector<RetiredValue> retired;
};

class SA_CORE_API Registry {
public:
    // Adds a setting; false (with the reason) when its id is empty, taken or has spaces, it has
    // no values, or a default or preset value is out of range.
    bool Add(Setting setting, std::string* error = nullptr);
    const Setting* Find(std::string_view id) const;
    // Changes a setting's modern default once the host knows the machine (the "aa" option's DLAA,
    // ChooseModernAa). Presets that took the old default take the new one, so a fresh profile
    // stays on its preset. False when the id is not registered or the value is out of range or
    // original-only.
    bool SetModernDefault(std::string_view id, std::int32_t value);
    const std::vector<Setting>& Settings() const { return settings_; }
    // A value by its name, case-insensitive; then without spaces; then without spaces and '%'
    // ("67" is "67 %"); then a number as the value's index. -1 when none matches.
    static std::int32_t FindValue(const Setting& setting, std::string_view name);

private:
    std::vector<Setting> settings_;
};

// Every option the port has: the Unreal post effects of F10, render scale and upscaling, and the
// visual deviations from the executable that are otherwise launch switches.
SA_CORE_API void AddBuiltinSettings(Registry& registry);

class Profile;
// Whether a value's condition (Value::needsSetting) holds in this profile; true without one, and
// for an index out of range or a condition on a setting that is not registered.
SA_CORE_API bool ValueNeedsMet(const Profile& profile, const Setting& setting, std::int32_t value);

// The player's graphics choice. Values are kept by id and value name, so a value of an option not
// (yet) registered survives a load and a save.
class SA_CORE_API Profile {
public:
    explicit Profile(const Registry& registry) : registry_(&registry) {}

    Mode GetMode() const { return runMode_ ? *runMode_ : mode_; }
    // The player's mode; also ends a mode the run's overrides set.
    void SetMode(Mode mode);

    // The value in effect: a run override, else Original's value for a Look setting in Original
    // mode, else the modern value. -1 for an id that is not registered.
    std::int32_t Value(std::string_view id) const;
    // The modern profile's value (the shared settings' too), default when never set.
    std::int32_t ModernValue(std::string_view id) const;
    // Sets a modern (or shared) value and drops the run's override of it; false when the id or
    // the index is not valid.
    bool SetModernValue(std::string_view id, std::int32_t value);
    // Sets the preset's values of every setting it covers; Custom does nothing.
    void ApplyPreset(Preset preset);
    // The preset whose values every covered setting has, else Custom.
    Preset CurrentPreset() const;
    // The modern profile back to its defaults (the shared settings too).
    void ResetModern();

    // The ini file: "mode=" and the modern values by id, in [shared] and [modern].
    std::string Write() const;
    // Reads Write()'s text, and the flat "key=value" file of the F10 menu before the registry
    // (its keys become modern values). Returns warnings for lines it could not use.
    std::vector<std::string> Read(std::string_view text);

    // -SaGfx=<id>:<value>,...: run overrides, never saved. "mode:original" or "mode:modern" sets
    // the run's mode, "preset:<name>" applies a preset to the modern values first. An item
    // without ':' means value 1. Returns the items it did not understand.
    std::vector<std::string> ApplyOverrides(std::string_view list);
    bool HasOverrides() const { return runMode_.has_value() || !overrides_.empty(); }

    // The switches of the values in effect, in registry order, separated by spaces.
    std::string Switches() const;
    // The ids of restart settings whose value in effect differs from 'running''s.
    std::vector<std::string> PendingRestart(const Profile& running) const;

    const Registry& GetRegistry() const { return *registry_; }

private:
    std::int32_t Resolve(const Setting& setting, const std::map<std::string, std::string, std::less<>>& values) const;

    const Registry* registry_;
    Mode mode_ = Mode::Modern;
    std::optional<Mode> runMode_;
    std::map<std::string, std::string, std::less<>> modern_;     // id -> value name
    std::map<std::string, std::string, std::less<>> overrides_;  // id -> value name, this run only
};

// The modern graphics screen's state (SaGraphicsScreen.cpp draws it): category tabs, rows, an
// edited copy of the profile that Apply copies to the player's and Revert drops, and the question
// when it is closed with changes not applied. Input is a key per press, so the keyboard and the
// pad drive it alike, at any frame rate.
enum class ScreenKey : std::uint8_t { Up, Down, Left, Right, Accept, Back, NextTab, PrevTab, Apply, Revert };

enum class RowKind : std::uint8_t { Mode, Preset, Setting, Footer };
enum class FooterButton : std::uint8_t { Apply, Revert, Defaults, Close };
inline constexpr std::int32_t kFooterButtonCount = 4;
enum class ConfirmChoice : std::uint8_t { Apply, Discard, Cancel };
inline constexpr std::int32_t kConfirmChoiceCount = 3;

struct SA_CORE_API ScreenRow {
    RowKind kind = RowKind::Setting;
    const Setting* setting = nullptr;  // RowKind::Setting
};

struct SA_CORE_API ScreenResult {
    bool applied = false;  // the player's profile changed: apply it and save
    bool closed = false;
};

class SA_CORE_API ScreenModel {
public:
    // Whether a value can be chosen (a vendor upscaler without its plugin cannot); all by default.
    using Availability = std::function<bool(const Setting&, std::int32_t)>;

    explicit ScreenModel(const Registry& registry) : edited_(registry) {}

    void SetAvailability(Availability available) { available_ = std::move(available); }
    void Open(const Profile& live);
    bool IsOpen() const { return open_; }
    void Close() { open_ = false; confirming_ = false; }
    ScreenResult Press(ScreenKey key, Profile& live);

    std::int32_t Tab() const { return tab_; }
    Category TabCategory() const { return static_cast<Category>(tab_); }
    std::int32_t Selected() const { return selected_; }
    FooterButton Footer() const { return footer_; }
    bool Confirming() const { return confirming_; }
    ConfirmChoice Confirm() const { return confirm_; }
    std::vector<ScreenRow> Rows() const;
    // The mouse of the port's game menu: a row, a tab or a footer button chosen directly, a row
    // stepped, and the confirm question's answer.
    void SelectRow(std::int32_t row);
    void SelectTab(std::int32_t tab);
    void SelectFooter(FooterButton button) { footer_ = button; }
    void SelectConfirm(ConfirmChoice choice) { confirm_ = choice; }
    const Profile& Edited() const { return edited_; }
    // A Look setting cannot be changed under the Original mode.
    bool Enabled(const ScreenRow& row) const;
    bool Dirty(const Profile& live) const;

private:
    void Step(const ScreenRow& row, std::int32_t direction);
    void ApplyTo(Profile& live);

    Profile edited_;
    Availability available_;
    bool open_ = false;
    bool confirming_ = false;
    std::int32_t tab_ = 0;
    std::int32_t selected_ = 0;
    FooterButton footer_ = FooterButton::Apply;
    ConfirmChoice confirm_ = ConfirmChoice::Apply;
};

}
