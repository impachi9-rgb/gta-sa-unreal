// The graphics settings registry, its profiles, the Original/Modern switch, the ini file, -SaGfx=
// and the modern screen's Apply/Revert (GraphicsSettings.h, docs/notes/graphics-settings.ru.md).
// Nothing here is in the executable: these are the port's own options.
#include "GraphicsSettings.h"

#include <algorithm>
#include <iostream>
#include <set>
#include <string>
#include <utility>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

using namespace sa::gfx;

bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

void RegistryRejectsBadSettings() {
    Registry registry;
    Setting good;
    good.id = "good";
    good.values = {{"Off"}, {"On"}};
    Check(registry.Add(good), "a valid setting is added");
    std::string error;
    Check(!registry.Add(good, &error) && Contains(error, "taken"), "a taken id is refused");
    Setting bad = good;
    bad.id = "two words";
    Check(!registry.Add(bad), "an id with a space is refused");
    bad.id = "mode";
    Check(!registry.Add(bad), "the reserved id mode is refused");
    bad.id = "empty";
    bad.values.clear();
    Check(!registry.Add(bad), "a setting without values is refused");
    bad.values = {{"Off"}, {"On"}};
    bad.modern = 2;
    Check(!registry.Add(bad), "a modern default out of range is refused");
    bad.modern = 0;
    bad.presets = {0, 0, 5, 0};
    Check(!registry.Add(bad), "a preset value out of range is refused");
    bad.presets = {-1, -1, -1, -1};
    bad.values = {{"A,B"}};
    Check(!registry.Add(bad), "a value name with a comma is refused");
    Check(registry.Settings().size() == 1, "only the valid setting is registered");
    Check(registry.Find("GOOD") != nullptr, "ids are found case-insensitively");
}

void ValueNames() {
    Setting scale;
    scale.id = "scale";
    scale.values = {{"100 %"}, {"85 %"}, {"67 %"}, {"Auto 60 FPS"}};
    Check(Registry::FindValue(scale, "85 %") == 1, "a value by its exact name");
    Check(Registry::FindValue(scale, "auto60fps") == 3, "a value without spaces, any case");
    Check(Registry::FindValue(scale, "67") == 2, "a percentage without its sign");
    Check(Registry::FindValue(scale, "3") == 3, "a value by its index");
    Check(Registry::FindValue(scale, "4") == -1, "an index out of range");
    Check(Registry::FindValue(scale, "huge") == -1, "an unknown name");
}

Registry Builtin() {
    Registry registry;
    AddBuiltinSettings(registry);
    return registry;
}

void CatalogIsComplete() {
    const Registry registry = Builtin();
    // Every option the F10 menu and the render-scale work had, and the visual deviations.
    for (const char* id : {"aa", "bloom", "lensflares", "motionblur", "sharpen", "tonecurve", "vivid", "vignette",
                           "filmgrain", "fringe", "scale", "upscaler", "framegen", "framelimit", "vsync", "lowlatency", "viewdist",
                           "lodfade", "carfade", "grass", "skysmooth", "deband", "lightsmooth", "weaponalpha", "wireaa",
                           "hdtextures", "hlod", "farpose", "light", "shadowstack", "reflections", "softshadows",
                           "shadowtone", "gi", "ao"}) {
        Check(registry.Find(id) != nullptr, std::string("the catalog registers ") + id);
    }
    std::set<int> categories;
    for (const Setting& setting : registry.Settings()) {
        categories.insert(static_cast<int>(setting.category));
        Check(!setting.label.empty() && !setting.description.empty(), setting.id + " has a label and a description");
        bool hasSwitches = false;
        for (const Value& value : setting.values) {
            hasSwitches |= !value.switches.empty();
        }
        Check(!hasSwitches || setting.applies == Applies::Restart, setting.id + ": switches are read at start, so it needs a restart");
    }
    Check(categories.size() == static_cast<std::size_t>(kCategoryCount), "every category has options");
}

void SunRayTracedShadows() {
    // ADR 0180: "Sun RT" is the sun with ray-traced shadows; Original and the modern default stay off,
    // Ultra keeps the cascaded sun.
    const Registry registry = Builtin();
    const Setting* light = registry.Find("light");
    Check(light != nullptr && light->values.size() == 3, "light has Off, Sun, Sun RT");
    if (!light || light->values.size() != 3) {
        return;
    }
    Check(light->values[2].name == "Sun RT", "value 2 is Sun RT");
    Check(light->values[2].switches == "-SaSunLight -SaSunRayTraced", "Sun RT turns the sun on and traces its shadows");
    Check(light->values[1].switches == "-SaSunLight", "Sun keeps the cascades");
    Check(Registry::FindValue(*light, "sunrt") == 2 && Registry::FindValue(*light, "sun") == 1, "-SaGfx=light:sunrt finds it");
    Check(light->original == 0 && light->modern == 0, "Original and the modern default stay off");
    Check(light->presets[3] == 1, "Ultra keeps the cascaded sun");
    Check(light->applies == Applies::Restart, "read at start");
    Check(light->values[2].note.find("Direct3D 12") != std::string::npos, "Sun RT says what it needs");
}

void RayTracedLocalShadows() {
    // ADR 0197: Off / RT, off in Original, the modern default and every preset; RT needs the sun.
    const Registry registry = Builtin();
    const Setting* local = registry.Find("localshadows");
    Check(local != nullptr && local->values.size() == 2, "localshadows has Off and RT");
    if (!local || local->values.size() != 2) {
        return;
    }
    Check(local->values[1].switches == "-SaLocalShadows" && local->values[0].switches.empty(),
          "RT adds -SaLocalShadows, Off nothing");
    Check(local->original == 0 && local->modern == 0, "Original and the modern default stay off");
    for (const std::int32_t preset : local->presets) {
        Check(preset == -1, "the presets leave local shadows alone");
    }
    Check(local->applies == Applies::Restart, "read at start");
    Check(local->values[1].needsSetting == "light" && local->values[1].needsValues == std::vector<std::int32_t>{1, 2},
          "RT needs Sun or Sun RT");
    Check(local->values[1].note.find("Direct3D 12") != std::string::npos, "RT says what it needs");
    Profile profile(registry);
    Check(!ValueNeedsMet(profile, *local, 1), "no sun: RT's condition does not hold");
    profile.SetModernValue("light", 2);
    Check(ValueNeedsMet(profile, *local, 1), "Sun RT: RT can be chosen");
    Profile original(registry);
    original.SetModernValue("light", 1);
    original.SetModernValue("localshadows", 1);
    original.SetMode(Mode::Original);
    Check(!Contains(original.Switches(), "-SaLocalShadows"), "Original asks for no local shadows");
    Profile forced(registry);
    forced.ApplyOverrides("localshadows:rt");
    Check(forced.Value("localshadows") == 1 && Contains(forced.Switches(), "-SaLocalShadows"),
          "-SaGfx=localshadows:rt asks; the host decides");
}

void RayTracedReflections() {
    // ADR 0184: Off / RT, off in Original, the modern default and every preset; RT needs the sun.
    const Registry registry = Builtin();
    const Setting* reflections = registry.Find("reflections");
    Check(reflections != nullptr && reflections->values.size() == 2, "reflections has Off and RT");
    if (!reflections || reflections->values.size() != 2) {
        return;
    }
    Check(reflections->values[1].switches == "-SaReflections" && reflections->values[0].switches.empty(),
          "RT adds -SaReflections, Off nothing");
    Check(reflections->original == 0 && reflections->modern == 0, "Original and the modern default stay off");
    for (const std::int32_t preset : reflections->presets) {
        Check(preset == -1, "the presets leave reflections alone");
    }
    Check(reflections->applies == Applies::Restart, "read at start");
    Check(reflections->values[1].needsSetting == "light" && reflections->values[1].needsValues == std::vector<std::int32_t>{1, 2},
          "RT needs Sun or Sun RT");
    Check(reflections->values[1].note.find("Direct3D 12") != std::string::npos, "RT says what it needs");

    Profile profile(registry);
    Check(!ValueNeedsMet(profile, *reflections, 1), "no sun: RT's condition does not hold");
    Check(ValueNeedsMet(profile, *reflections, 0), "Off has no condition");
    Check(ValueNeedsMet(profile, *reflections, 7) && ValueNeedsMet(profile, *reflections, -1), "an index out of range has none");
    profile.SetModernValue("light", 1);
    Check(ValueNeedsMet(profile, *reflections, 1), "Sun: RT can be chosen");
    profile.SetModernValue("light", 2);
    Check(ValueNeedsMet(profile, *reflections, 1), "Sun RT: RT can be chosen");
    profile.ApplyOverrides("light:off");
    Check(!ValueNeedsMet(profile, *reflections, 1), "the run's override counts");
    Profile original(registry);
    original.SetModernValue("light", 1);
    original.SetMode(Mode::Original);
    Check(!ValueNeedsMet(original, *reflections, 1), "Original has no sun, so no RT");
    // A value chosen anyway stays chosen (the host falls back and logs it).
    Profile forced(registry);
    forced.ApplyOverrides("reflections:rt");
    Check(forced.Value("reflections") == 1 && Contains(forced.Switches(), "-SaReflections"),
          "-SaGfx=reflections:rt without the sun still asks; the host decides");

    // The screen skips RT while the edited profile has no sun, and offers it once it has.
    Profile live(registry);
    ScreenModel screen(registry);
    screen.Open(live);
    while (screen.TabCategory() != Category::Quality) {
        screen.Press(ScreenKey::NextTab, live);
    }
    const auto row = [&screen](const char* id) {
        const auto rows = screen.Rows();
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].setting && rows[i].setting->id == id) {
                return static_cast<std::int32_t>(i);
            }
        }
        return -1;
    };
    screen.SelectRow(row("reflections"));
    screen.Press(ScreenKey::Right, live);
    Check(screen.Edited().Value("reflections") == 0, "without the sun RT is skipped");
    screen.SelectRow(row("light"));
    screen.Press(ScreenKey::Right, live);
    Check(screen.Edited().Value("light") == 1, "the sun on");
    screen.SelectRow(row("reflections"));
    screen.Press(ScreenKey::Right, live);
    Check(screen.Edited().Value("reflections") == 1, "with the sun RT can be chosen");
    screen.SetAvailability([](const Setting& setting, std::int32_t value) { return setting.id != "reflections" || value == 0; });
    screen.Press(ScreenKey::Right, live);
    screen.Press(ScreenKey::Right, live);
    Check(screen.Edited().Value("reflections") == 0, "no ray tracing in the run: RT is skipped");
}

void RayTracedGiAndAo() {
    // ADR 0196: gi and ao are Off / RT like the reflections: off in Original, the modern default and
    // every preset; RT needs the sun, a restart, and asks through its own switch.
    const Registry registry = Builtin();
    const std::pair<const char*, const char*> options[] = {{"gi", "-SaGlobalIllumination"}, {"ao", "-SaAmbientOcclusion"}};
    for (const auto& [id, switches] : options) {
        const std::string name(id);
        const Setting* setting = registry.Find(id);
        Check(setting != nullptr && setting->values.size() == 2, name + " has Off and RT");
        if (!setting || setting->values.size() != 2) {
            continue;
        }
        Check(setting->values[1].switches == switches && setting->values[0].switches.empty(), name + ": RT adds its switch, Off nothing");
        Check(Registry::FindValue(*setting, "rt") == 1, "-SaGfx=" + name + ":rt finds RT");
        Check(setting->original == 0 && setting->modern == 0, name + ": Original and the modern default stay off");
        for (const std::int32_t preset : setting->presets) {
            Check(preset == -1, name + ": the presets leave it alone");
        }
        Check(setting->applies == Applies::Restart, name + " is read at start");
        Check(setting->category == Category::Quality, name + " is a quality option");
        Check(setting->values[1].needsSetting == "light" && setting->values[1].needsValues == std::vector<std::int32_t>{1, 2},
              name + ": RT needs Sun or Sun RT");
        Check(setting->values[1].note.find("Direct3D 12") != std::string::npos, name + ": RT says what it needs");
        Profile profile(registry);
        Check(!ValueNeedsMet(profile, *setting, 1), name + ": no sun, no RT");
        profile.SetModernValue("light", 2);
        Check(ValueNeedsMet(profile, *setting, 1), name + ": Sun RT allows RT");
        Profile original(registry);
        original.SetModernValue("light", 1);
        original.SetModernValue(id, 1);
        original.SetMode(Mode::Original);
        Check(!Contains(original.Switches(), switches), name + ": Original never asks for it");
    }
    Profile both(registry);
    both.ApplyOverrides("light:sunrt,gi:rt,ao:rt,reflections:rt");
    const std::string switches = both.Switches();
    Check(Contains(switches, "-SaGlobalIllumination") && Contains(switches, "-SaAmbientOcclusion") &&
              Contains(switches, "-SaReflections") && Contains(switches, "-SaSunRayTraced"),
          "-SaGfx=light:sunrt,gi:rt,ao:rt,reflections:rt asks for all four");
}

void AntiAliasingIsDeferredOnly() {
    // ADR 0159: no MSAA value; the enum the host maps to r.AntiAliasingMethod names the catalog's order.
    const Registry registry = Builtin();
    const Setting* aa = registry.Find("aa");
    Check(aa != nullptr && aa->values.size() == 6, "six anti-aliasing values");
    if (!aa || aa->values.size() != 6) {
        return;
    }
    const std::pair<std::int32_t, const char*> names[] = {{kAaDlaa, "DLAA"}, {kAaTsr, "TSR"}, {kAaTaa, "TAA"},
                                                          {kAaSmaa, "SMAA"}, {kAaOff, "Off"}, {kAaGameMenu, "Game menu"}};
    for (const auto& [index, name] : names) {
        Check(aa->values[index].name == name, std::string("value ") + std::to_string(index) + " is " + name);
        Check(Registry::FindValue(*aa, name) == index, std::string("-SaGfx=aa:") + name + " finds it");
    }
    for (const Value& value : aa->values) {
        Check(value.name.find("MSAA") == std::string::npos, "no value names MSAA: " + value.name);
        Check(value.switches.empty(), "a live option: no start switch on " + value.name);
        // ADR 0207: the owner wants no price next to an anti-aliasing value.
        Check(value.note.empty(), "no cost shown next to " + value.name);
    }
    Check(aa->original == kAaGameMenu, "Original follows the original Display menu");
    Check(aa->modern == kModernAa, "the modern default is the header's one line");
    Check(aa->presets[0] == kAaTaa && aa->presets[1] == kModernAa && aa->presets[2] == kModernAa && aa->presets[3] == kModernAa,
          "Low TAA (its own cheaper upscale at Low's scale), Medium, High and Ultra the default");
    // An ini of the forward era keeps its other choices; its MSAA value is reported and dropped.
    Profile old(registry);
    const auto warnings = old.Read("mode=modern\n[modern]\naa=Game menu (MSAA)\nbloom=Soft\n");
    Check(warnings.size() == 1 && old.Value("aa") == kModernAa && old.Value("bloom") == 1,
          "aa=Game menu (MSAA) falls back to the modern default with one warning");
    Profile original(registry);
    original.SetMode(Mode::Original);
    Check(original.Value("aa") == kAaGameMenu, "the Original mode draws as the game menu says");
}

void ModernAntiAliasingMenu() {
    // ADR 0207: the modern menu offers DLAA, TSR, TAA, SMAA and Off; Game menu is Original's alone.
    const Registry registry = Builtin();
    const Setting* aa = registry.Find("aa");
    if (!aa) {
        Check(false, "aa is registered");
        return;
    }
    Check(aa->values[kAaGameMenu].originalOnly, "Game menu is Original's alone");
    for (const std::int32_t value : {kAaDlaa, kAaTsr, kAaTaa, kAaSmaa, kAaOff}) {
        Check(!aa->values[value].originalOnly, "a modern choice: " + aa->values[value].name);
    }
    Check(Registry::FindValue(*aa, "FXAA") < 0, "FXAA is gone");

    // The modern menu steps through the five, skipping Game menu, from Off back to DLAA.
    ScreenModel screen(registry);
    Profile live(registry);
    screen.Open(live);
    std::int32_t row = -1;
    for (std::int32_t tab = 0; tab < kCategoryCount && row < 0; ++tab) {
        while (screen.Tab() != tab) {
            screen.Press(ScreenKey::NextTab, live);
        }
        const auto rows = screen.Rows();
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].kind == RowKind::Setting && rows[i].setting == aa) {
                row = static_cast<std::int32_t>(i);
            }
        }
    }
    Check(row >= 0, "the screen has the anti-aliasing row");
    if (row >= 0) {
        screen.SelectRow(row);
        std::vector<std::int32_t> seen;
        for (int i = 0; i < 6; ++i) {
            screen.Press(ScreenKey::Right, live);
            seen.push_back(screen.Edited().Value("aa"));
        }
        const std::vector<std::int32_t> expected = {kAaTaa, kAaSmaa, kAaOff, kAaDlaa, kAaTsr, kAaTaa};
        Check(seen == expected, "right from TSR: TAA, SMAA, Off, DLAA, TSR, never Game menu");
        // Without NVIDIA's plugin (the host's availability), DLAA is skipped too.
        screen.SetAvailability([](const Setting& setting, std::int32_t value) { return !(setting.id == "aa" && value == kAaDlaa); });
        screen.Press(ScreenKey::Left, live);  // TAA -> TSR
        screen.Press(ScreenKey::Left, live);  // past DLAA (and Game menu) to Off
        Check(screen.Edited().Value("aa") == kAaOff, "without the plugin left from TSR skips DLAA to Off");
    }

    Profile profile(registry);
    Check(!profile.SetModernValue("aa", kAaGameMenu) && profile.Value("aa") == kModernAa, "Game menu is no modern value");
    Check(profile.SetModernValue("aa", kAaOff) && profile.Value("aa") == kAaOff && Contains(profile.Write(), "aa=Off"), "Off is saved by name");

    // Older files: FXAA loads as SMAA, Game menu in [modern] as the default, each with one warning;
    // the next write names the new value.
    Profile fxaa(registry);
    auto warnings = fxaa.Read("mode=modern\n[modern]\naa=FXAA\n");
    Check(warnings.size() == 1 && fxaa.Value("aa") == kAaSmaa && Contains(fxaa.Write(), "aa=SMAA"), "aa=FXAA loads as SMAA with a warning");
    Check(!warnings.empty() && Contains(warnings[0], "FXAA") && Contains(warnings[0], "SMAA"), "the warning names both");
    Profile gameMenu(registry);
    warnings = gameMenu.Read("mode=modern\n[modern]\naa=Game menu\nbloom=Soft\n");
    Check(warnings.size() == 1 && gameMenu.Value("aa") == kModernAa && gameMenu.Value("bloom") == 1,
          "aa=Game menu in [modern] loads as the default with a warning, the rest stays");
    gameMenu.SetMode(Mode::Original);
    Check(gameMenu.Value("aa") == kAaGameMenu, "Original still follows the game menu");
    // A run may still ask for it (ADR 0159's -SaGfx=aa:gamemenu).
    Profile run(registry);
    Check(run.ApplyOverrides("aa:gamemenu").empty() && run.Value("aa") == kAaGameMenu, "-SaGfx=aa:gamemenu still works");
}

void ModernAntiAliasingFollowsTheMachine() {
    // ADR 0207: DLAA by default where the plugin and the card run it, else TSR.
    Check(ChooseModernAa(true) == kAaDlaa && ChooseModernAa(false) == kAaTsr, "DLAA where available, else TSR");
    Registry registry = Builtin();
    Profile fresh(registry);
    Check(registry.SetModernDefault("aa", ChooseModernAa(true)), "the host sets the default");
    Check(fresh.Value("aa") == kAaDlaa, "a profile that never chose follows the new default");
    Check(fresh.CurrentPreset() == Preset::High, "and is still the High preset");
    Profile low(registry);
    low.ApplyPreset(Preset::Low);
    Check(low.Value("aa") == kAaTaa, "Low keeps TAA");
    low.ApplyPreset(Preset::Ultra);
    Check(low.Value("aa") == kAaDlaa, "Ultra takes the machine's default");
    Profile chosen(registry);
    chosen.Read("mode=modern\n[modern]\naa=TSR\n");
    Check(chosen.Value("aa") == kAaTsr, "a saved choice is kept");
    Check(!registry.SetModernDefault("aa", kAaGameMenu) && !registry.SetModernDefault("aa", 99) &&
              !registry.SetModernDefault("nothing", 0),
          "no original-only, out-of-range or unknown default");
    Check(fresh.Value("aa") == kAaDlaa, "a refused default changes nothing");
}

void ModernDefaultsAreThePortsDefaults() {
    // No ini and no -SaGfx: exactly the port as it ran before the registry (no switch, no effect).
    const Registry registry = Builtin();
    const Profile profile(registry);
    Check(profile.GetMode() == Mode::Modern, "a new profile is Modern");
    Check(profile.Switches().empty(), "the modern defaults add no switch: " + profile.Switches());
    for (const char* id : {"bloom", "lensflares", "motionblur", "sharpen", "tonecurve", "vivid", "vignette",
                           "filmgrain", "fringe", "scale", "upscaler", "framegen", "framelimit", "vsync", "lowlatency"}) {
        Check(profile.Value(id) == 0, std::string("the modern default of ") + id + " is as the game is");
    }
    // The anti-aliasing has no "as the game is" in deferred (ADR 0159): its default is kModernAa.
    Check(profile.Value("aa") == kModernAa && kModernAa == kAaTsr, "the registered modern anti-aliasing is TSR");
    Check(profile.CurrentPreset() == Preset::High, "the defaults are the High preset");
}

void OriginalIsTheExecutablesLook() {
    const Registry registry = Builtin();
    Profile profile(registry);
    profile.SetModernValue("bloom", 2);
    profile.SetModernValue("aa", 3);
    profile.SetModernValue("framelimit", 2);
    profile.SetModernValue("hlod", 1);
    profile.SetMode(Mode::Original);
    for (const Setting& setting : registry.Settings()) {
        if (setting.scope == Scope::Look) {
            Check(profile.Value(setting.id) == setting.original, setting.id + " takes its original value");
        }
        if (setting.category == Category::Effects) {
            Check(profile.Value(setting.id) == 0, setting.id + ": no Unreal post effect under Original");
        }
    }
    Check(profile.Value("scale") == 0 && profile.Value("framegen") == 0, "Original renders at 100 % without generated frames");
    Check(profile.Value("framelimit") == 2, "the frame limit is the player's in both modes");
    Check(profile.Value("hlod") == 1, "a performance option is the player's in both modes");
    const std::string switches = profile.Switches();
    for (const char* key : {"-SaStreamExe", "-SaLodFadeExe", "-SaCarFadeExe", "-SaPlantsExe", "-SaNoOutputDither",
                            "-SaSkyLinear", "-SaExeTextureSteps", "-SaNeonExe", "-SaLightsStepped", "-SaWeaponAlphaBlend",
                            "-SaWireAAExe", "-SaNoHd", "-SaNoHlod"}) {
        Check(Contains(switches, key), std::string("Original's switches have ") + key + ": " + switches);
    }
    // Not graphics: SilentPatch fixes and widescreen keep their own switches.
    for (const char* key : {"-SaExeDirectionalLight", "-SaSunSizeExe", "-SaCoronaZTestExe", "-SaMoonNoPhases", "-SaOvalHud"}) {
        Check(!Contains(switches, key), std::string("Original leaves the bug fix alone: ") + key);
    }
    // And back: nothing of the modern profile was lost.
    profile.SetMode(Mode::Modern);
    Check(profile.Value("bloom") == 2 && profile.Value("aa") == 3, "Modern again has the modern choices");
    Check(!Contains(profile.Switches(), "-SaLodFadeExe"), "Modern again has no exe switches");
}

void WorldFadeFollowsTheAntiAliasing() {
    // ADR 0162: dither under a temporal method, the executable's blending otherwise and under Original.
    const std::pair<std::int32_t, bool> methods[] = {{0, false}, {1, false}, {2, true}, {3, false}, {4, true}, {5, false}};
    for (const auto& [method, temporal] : methods) {
        Check(IsTemporalAntiAliasing(method) == temporal, "r.AntiAliasingMethod " + std::to_string(method) +
              (temporal ? " keeps a history" : " has no history"));
        Check(ChooseWorldFade(false, false, method) == (temporal ? WorldFade::Dither : WorldFade::Blend),
              "no switch: the fade follows method " + std::to_string(method));
        Check(ChooseWorldFade(false, true, method) == WorldFade::Blend, "-SaFadeAlpha blends under method " + std::to_string(method));
        Check(ChooseWorldFade(true, false, method) == WorldFade::Dither, "-SaFadeDither dithers under method " + std::to_string(method));
        Check(ChooseWorldFade(true, true, method) == WorldFade::Dither, "-SaFadeDither wins over -SaFadeAlpha");
    }
    Check(std::string(WorldFadeName(WorldFade::Dither)) == "dithered" && std::string(WorldFadeName(WorldFade::Blend)) == "blended",
          "the log's names");

    const Registry registry = Builtin();
    const Setting* lodfade = registry.Find("lodfade");
    Check(lodfade != nullptr && lodfade->values.size() == 3, "lodfade: per object, Original, per object blended");
    if (!lodfade || lodfade->values.size() != 3) {
        return;
    }
    Check(Registry::FindValue(*lodfade, "1") == 1 && lodfade->values[1].name == "Original",
          "Original keeps index 1 (-SaGfx=lodfade:1 written before)");
    Check(Registry::FindValue(*lodfade, "Per object blended") == 2, "the blended value is found by its name");
    Profile profile(registry);
    Check(!Contains(profile.Switches(), "-SaFadeAlpha"), "Modern's default leaves the fade to the anti-aliasing");
    Check(profile.SetModernValue("lodfade", 2) && Contains(profile.Switches(), "-SaFadeAlpha") &&
          !Contains(profile.Switches(), "-SaLodFadeExe"), "Per object blended: blending, still per entity");
    profile.SetMode(Mode::Original);
    Check(Contains(profile.Switches(), "-SaFadeAlpha") && Contains(profile.Switches(), "-SaLodFadeExe"),
          "Original blends per model, as the executable does");
    // Original's anti-aliasing has no history anyway (the game menu's SMAA or none), and the
    // switch keeps blending even if a run overrides it to a temporal method.
    Check(profile.Value("aa") == kAaGameMenu, "Original draws with the game menu's anti-aliasing");
    Profile overridden(registry);
    overridden.ApplyOverrides("mode:original,aa:TSR");
    Check(overridden.Value("aa") == kAaTsr && Contains(overridden.Switches(), "-SaFadeAlpha"),
          "Original with TSR still blends (its switch)");
}

void Presets() {
    const Registry registry = Builtin();
    Profile profile(registry);
    profile.ApplyPreset(Preset::Low);
    Check(profile.CurrentPreset() == Preset::Low, "Low is recognised after it is applied");
    Check(profile.Value("scale") == 3 && profile.Value("grass") == 1, "Low lowers the render scale and the grass");
    profile.ApplyPreset(Preset::Ultra);
    Check(profile.CurrentPreset() == Preset::Ultra, "Ultra is recognised");
    Check(profile.Value("aa") == kAaTsr && profile.Value("bloom") == 1, "Ultra has TSR and bloom");
    profile.SetModernValue("vignette", 1);
    Check(profile.CurrentPreset() == Preset::Ultra, "an option the presets leave alone keeps the preset");
    profile.SetModernValue("bloom", 2);
    Check(profile.CurrentPreset() == Preset::Custom, "a covered option changed: Custom");
    profile.ApplyPreset(Preset::Custom);
    Check(profile.Value("bloom") == 2, "Custom changes nothing");
    profile.ResetModern();
    Check(profile.CurrentPreset() == Preset::High && profile.Value("vignette") == 0, "the defaults again");
}

void Persistence() {
    const Registry registry = Builtin();
    Profile saved(registry);
    saved.SetModernValue("bloom", 1);
    saved.SetModernValue("scale", 3);
    saved.SetModernValue("framelimit", 4);
    saved.SetModernValue("lodfade", 1);
    saved.SetMode(Mode::Original);
    const std::string text = saved.Write();
    Check(Contains(text, "mode=original") && Contains(text, "[modern]") && Contains(text, "[shared]"), "the file has the mode and both sections");
    Profile loaded(registry);
    const auto warnings = loaded.Read(text);
    Check(warnings.empty(), "the written file reads without warnings");
    Check(loaded.GetMode() == Mode::Original, "the mode is kept");
    Check(loaded.ModernValue("bloom") == 1 && loaded.ModernValue("scale") == 3 && loaded.ModernValue("lodfade") == 1,
          "the modern choices are kept under Original");
    Check(loaded.Value("framelimit") == 4, "the shared value is kept");
    Check(loaded.Write() == text, "a second write is the same file");

    // The F10 menu's file before the registry: flat key=value lines, values by name.
    Profile legacy(registry);
    const auto legacyWarnings = legacy.Read("; SA-Unreal: Unreal post effects (F10 in the game).\naa=TSR\nbloom=Strong\nvsync=On\nscale=67 %\n");
    Check(legacyWarnings.empty(), "the old file reads without warnings");
    Check(legacy.GetMode() == Mode::Modern && legacy.Value("aa") == kAaTsr && legacy.Value("bloom") == 2 && legacy.Value("vsync") == 1 &&
              legacy.Value("scale") == 3,
          "the old file's choices become the modern profile");

    // Options of another build survive a load and a save; a bad value is reported and skipped.
    Profile other(registry);
    const auto otherWarnings = other.Read("mode=modern\n[modern]\nfuturefx=Max\nbloom=Huge\ngarbage\n");
    Check(otherWarnings.size() == 2, "a bad value and a line without '=' are reported");
    Check(other.Value("bloom") == 0, "a bad value keeps the default");
    Check(Contains(other.Write(), "futurefx=Max"), "an unknown option is written back");
}

void CommandLineOverrides() {
    const Registry registry = Builtin();
    Profile profile(registry);
    profile.SetModernValue("bloom", 1);
    auto unknown = profile.ApplyOverrides("aa:smaa, scale:67,vsync,mode:original,nothing:1,bloom:huge");
    Check(unknown.size() == 2, "two items are not understood");
    Check(profile.HasOverrides(), "the run has overrides");
    Check(profile.GetMode() == Mode::Original, "mode:original sets the run's mode");
    Check(profile.Value("aa") == kAaSmaa && profile.Value("scale") == 2 + 1 && profile.Value("vsync") == 1,
          "an override wins over Original and the profile; an item without ':' means 1");
    Check(profile.Value("bloom") == 0, "a Look option not overridden takes Original's value");
    Check(Contains(profile.Write(), "mode=modern") && Contains(profile.Write(), "bloom=Soft") && !Contains(profile.Write(), "aa=SMAA"),
          "the run's overrides are never written");
    Profile preset(registry);
    preset.ApplyOverrides("preset:low");
    Check(preset.Value("scale") == 3 && preset.ModernValue("scale") == 0, "preset:low overrides the run only");
    profile.SetMode(Mode::Modern);
    Check(profile.GetMode() == Mode::Modern, "the menu's mode replaces the run's");
    Check(profile.Value("aa") == kAaSmaa, "the run's override stays until the option is changed");
    profile.SetModernValue("aa", kAaOff);
    Check(profile.Value("aa") == kAaOff, "the menu's choice replaces the run's override");
}

void RestartOptions() {
    const Registry registry = Builtin();
    const Profile running(registry);
    Profile profile = running;
    Check(profile.PendingRestart(running).empty(), "nothing pending at start");
    profile.SetModernValue("bloom", 1);
    Check(profile.PendingRestart(running).empty(), "a live option needs no restart");
    profile.SetMode(Mode::Original);
    const auto pending = profile.PendingRestart(running);
    Check(std::find(pending.begin(), pending.end(), "lodfade") != pending.end() &&
              std::find(pending.begin(), pending.end(), "hlod") == pending.end(),
          "Original changes the restart Look options, not the shared ones");
}

void Screen() {
    const Registry registry = Builtin();
    Profile live(registry);
    ScreenModel screen(registry);
    screen.SetAvailability([](const Setting& setting, std::int32_t value) {
        // No vendor plugin installed: DLSS, FSR and XeSS cannot be chosen.
        return setting.id != "upscaler" || value < 3;
    });
    screen.Open(live);
    Check(screen.IsOpen() && screen.Tab() == 0 && screen.Selected() == 0, "the screen opens on its first row");
    auto rows = screen.Rows();
    Check(rows.front().kind == RowKind::Mode && rows[1].kind == RowKind::Preset && rows.back().kind == RowKind::Footer,
          "mode and preset first, the buttons last");

    // Effects: bloom on, not applied yet.
    while (screen.TabCategory() != Category::Effects) {
        screen.Press(ScreenKey::NextTab, live);
    }
    screen.Press(ScreenKey::Down, live);
    screen.Press(ScreenKey::Down, live);
    rows = screen.Rows();
    Check(rows[static_cast<std::size_t>(screen.Selected())].setting && rows[static_cast<std::size_t>(screen.Selected())].setting->id == "bloom",
          "two rows down is the tab's first option");
    screen.Press(ScreenKey::Right, live);
    Check(screen.Edited().Value("bloom") == 1 && live.Value("bloom") == 0, "a change waits for Apply");
    Check(screen.Dirty(live), "the screen has a change");
    screen.Press(ScreenKey::Revert, live);
    Check(screen.Edited().Value("bloom") == 0 && !screen.Dirty(live), "Revert drops it");
    screen.Press(ScreenKey::Left, live);
    Check(screen.Edited().Value("bloom") == 2, "left wraps to the last value");
    auto result = screen.Press(ScreenKey::Apply, live);
    Check(result.applied && live.Value("bloom") == 2 && !screen.Dirty(live), "Apply copies it to the player's profile");

    // Original: Look options cannot be changed, shared ones can.
    screen.Press(ScreenKey::Up, live);
    screen.Press(ScreenKey::Up, live);
    screen.Press(ScreenKey::Accept, live); // the mode row
    Check(screen.Edited().GetMode() == Mode::Original, "Accept on the mode row switches to Original");
    screen.Press(ScreenKey::Down, live);
    screen.Press(ScreenKey::Down, live);
    screen.Press(ScreenKey::Right, live);
    Check(screen.Edited().Value("bloom") == 0 && screen.Edited().ModernValue("bloom") == 2, "bloom stays off and keeps its modern value");
    Check(!screen.Enabled(screen.Rows()[static_cast<std::size_t>(screen.Selected())]), "the row shows as disabled");

    // Closing with a change asks; Discard keeps the player's profile.
    result = screen.Press(ScreenKey::Back, live);
    Check(screen.Confirming() && !result.closed, "Back with a change asks first");
    screen.Press(ScreenKey::Right, live);
    Check(screen.Confirm() == ConfirmChoice::Discard, "right moves to Discard");
    result = screen.Press(ScreenKey::Accept, live);
    Check(result.closed && !result.applied && live.GetMode() == Mode::Modern, "Discard closes without applying");

    // The preset row is a modern profile; the upscaler skips values not installed.
    screen.Open(live);
    screen.Press(ScreenKey::Accept, live);
    screen.Press(ScreenKey::Down, live);
    screen.Press(ScreenKey::Right, live);
    Check(screen.Edited().GetMode() == Mode::Modern, "a preset chosen under Original switches to Modern");
    Check(screen.Edited().CurrentPreset() == Preset::Low, "from Custom (bloom Strong), right is Low");
    while (screen.TabCategory() != Category::Upscaling) {
        screen.Press(ScreenKey::NextTab, live);
    }
    screen.Press(ScreenKey::Down, live); // scale
    screen.Press(ScreenKey::Down, live); // upscaler
    for (int i = 0; i < 3; ++i) {
        screen.Press(ScreenKey::Right, live);
    }
    Check(screen.Edited().Value("upscaler") == 0, "three steps right past TSR wrap to Auto: no vendor plugin");
    screen.Press(ScreenKey::Back, live);
    result = screen.Press(ScreenKey::Accept, live);
    Check(result.closed && result.applied && live.CurrentPreset() == Preset::Low, "Back, then Apply: applied and closed");

    // The footer.
    screen.Open(live);
    screen.Press(ScreenKey::Up, live);
    Check(screen.Rows()[static_cast<std::size_t>(screen.Selected())].kind == RowKind::Footer, "up from the top is the buttons");
    screen.Press(ScreenKey::Right, live);
    screen.Press(ScreenKey::Right, live);
    Check(screen.Footer() == FooterButton::Defaults, "right moves along the buttons");
    screen.Press(ScreenKey::Accept, live);
    Check(screen.Edited().CurrentPreset() == Preset::High, "Defaults resets the edited profile");
    screen.Press(ScreenKey::Right, live);
    result = screen.Press(ScreenKey::Accept, live);
    Check(screen.Confirming() && !result.closed, "Close with a change asks");
    screen.Press(ScreenKey::Back, live);
    Check(!screen.Confirming() && screen.IsOpen(), "Back answers Cancel");
    screen.Press(ScreenKey::Revert, live);
    result = screen.Press(ScreenKey::Back, live);
    Check(result.closed, "Back without a change closes");
}

}

int main() {
    RegistryRejectsBadSettings();
    ValueNames();
    CatalogIsComplete();
    AntiAliasingIsDeferredOnly();
    ModernAntiAliasingMenu();
    ModernAntiAliasingFollowsTheMachine();
    SunRayTracedShadows();
    RayTracedReflections();
    RayTracedLocalShadows();
    RayTracedGiAndAo();
    ModernDefaultsAreThePortsDefaults();
    OriginalIsTheExecutablesLook();
    WorldFadeFollowsTheAntiAliasing();
    Presets();
    Persistence();
    CommandLineOverrides();
    RestartOptions();
    Screen();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "graphics settings: all checks passed\n";
    return 0;
}
