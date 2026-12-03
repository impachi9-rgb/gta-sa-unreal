// Every graphics option of the port, registered once (GraphicsSettings.h). Nothing here is in the
// executable. Look settings take their "Original" value under the Original mode: the original
// game's picture, which every visual deviation keeps behind its launch switch. Bug fixes from
// SilentPatch and widescreen are not graphics options here and stay as they are.
//
// To add an option: one Setting below. A Live option is applied by the host by its id
// (FSaGraphicsOptions::Apply, SaGraphicsOptions.cpp); a Restart option gives each value the
// switches the host reads through SaCommandLine() at start. Costs are GPU ms measured by
// -SaGfxBench (docs/notes/ue-graphics.ru.md); "" when not measured.
#include "GraphicsSettings.h"

#include <cstdio>

namespace sa::gfx {
namespace {

Setting Make(const char* id, const char* label, Category category, std::vector<Value> values, const char* description) {
    Setting setting;
    setting.id = id;
    setting.label = label;
    setting.category = category;
    setting.values = std::move(values);
    setting.description = description;
    return setting;
}

void Add(Registry& registry, Setting setting) {
    std::string error;
    if (!registry.Add(std::move(setting), &error)) {
        // A catalog mistake: the tests (tests/graphics_settings_behavior.cpp) register the
        // catalog and fail on it; a build without them still runs without the option.
        std::fprintf(stderr, "graphics settings: %s\n", error.c_str());
    }
}

}

void AddBuiltinSettings(Registry& registry) {
    // Display. Frame pacing is the player's own (bug 280, docs/notes/frame-evenness.ru.md).
    {
        Setting s = Make("framelimit", "Frame limit", Category::Display,
                         {{"Off"}, {"60"}, {"120"}, {"144"}, {"165"}, {"240"}},
                         "Caps the frame rate on an even grid of frame starts. The simulation keeps its own fixed step "
                         "at any frame rate.");
        s.scope = Scope::Shared;
        s.reference = "docs/notes/frame-evenness.ru.md";
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("vsync", "VSync", Category::Display, {{"Off"}, {"On"}},
                         "Waits for the display's refresh: no tearing, a little more latency.");
        s.scope = Scope::Shared;
        Add(registry, std::move(s));
    }
    {
        // ADR 0171: the vendor's frame pacing (NVIDIA Reflex, Unreal's own plugin): the driver
        // starts the frame late enough that the GPU queue stays empty. The host enables it only
        // where a vendor handler reports itself available.
        Setting s = Make("lowlatency", "Low latency", Category::Display, {{"Off"}, {"On"}, {"On + boost"}},
                         "NVIDIA Reflex: starts each frame just in time for the GPU, so input reaches the screen "
                         "sooner. Needs an NVIDIA graphics card; boost also keeps its clocks up.");
        s.scope = Scope::Shared;
        s.reference = "docs/adr/0171-input-latency.ru.md";
        Add(registry, std::move(s));
    }

    // Quality.
    {
        // In the order of sa::gfx::AntiAliasing (GraphicsSettings.h). Original is Game menu: the
        // executable draws each frame on its own, sharp, aliased with the menu's antialiasing off
        // (its default) and multisampled with a level; deferred has no MSAA, and SMAA is the method
        // that, like it, smooths edges within one frame without a history (no blur, no ghosting).
        // The modern menu offers DLAA, TSR, TAA, SMAA and Off (ADR 0209): FXAA and Game menu left
        // it; an older ini's FXAA loads as SMAA (the other method without a history), its Game
        // menu as the default. No costs on the values: the owner wants none shown next to them.
        // The default is TSR here; the host makes it DLAA where the plugin and the card run it.
        Setting s = Make("aa", "Anti-aliasing", Category::Quality,
                         {{"DLAA"}, {"TSR"}, {"TAA"}, {"SMAA"}, {"Off"}, {"Game menu"}},
                         "DLAA is NVIDIA's (needs its plugin and an RTX card), TSR the sharpest of Unreal's own, "
                         "TAA softer. SMAA smooths each frame on its own: no ghosting, more shimmer in motion.");
        s.values[kAaGameMenu].originalOnly = true;
        s.retired = {{"FXAA", kAaSmaa}};
        s.original = kAaGameMenu;
        s.modern = kModernAa;
        s.presets = {kAaTaa, kModernAa, kModernAa, kModernAa};
        s.reference = "docs/adr/0159-deferred-only.ru.md";
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("sharpen", "Sharpen", Category::Quality, {{"Off"}, {"On", "~0 ms"}},
                         "Unreal's tonemapper sharpening. Useful with TSR or a reduced render scale.");
        s.reference = "docs/notes/ue-graphics.ru.md";
        Add(registry, std::move(s));
    }
    {
        // Read at start (-SaSunLight): turning it on in a running game leaves the cars made before
        // it unlit until they are made again (docs/notes/sun-light.ru.md).
        // "Sun RT" (ADR 0180, docs/notes/ray-tracing.ru.md stage 1): the same sun with hardware
        // ray-traced shadows instead of the cascades. The host offers it only where the run can
        // trace rays (FSaGraphicsOptions::IsValueAvailable); elsewhere -SaSunRayTraced falls back
        // to the cascades and logs it.
        Setting s = Make("light", "Sun and shadows", Category::Quality,
                         {{"Off", "", ""},
                          {"Sun", "+0.3 ms GPU", "-SaSunLight"},
                          {"Sun RT", "ray-traced; RTX/DXR card, Direct3D 12", "-SaSunLight -SaSunRayTraced"}},
                         "A sun from the time cycle with real shadows on the world, peds and cars. Replaces the "
                         "game's own shadows of cars, poles, trees and peds. Sun RT traces the shadows: soft edges "
                         "from the sun's size and no cut-off at 120 m; it needs a ray tracing card (NVIDIA RTX, AMD "
                         "RX 6000 or newer) and Direct3D 12.");
        s.presets = {0, 0, 0, 1};
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0155-sun-light.ru.md";
        Add(registry, std::move(s));
    }
    {
        // ADR 0184 (docs/notes/ray-tracing.ru.md stage 2): Lumen's hardware ray-traced reflections
        // without Lumen GI, on the sun's lit materials only (an unlit material takes none), so the
        // value needs "light" Sun or Sun RT. The host offers it only where the run can trace rays
        // (FSaGraphicsOptions::IsValueAvailable); elsewhere, or without the sun, -SaReflections
        // falls back to none and logs it. Not in the presets: their machines may not trace rays.
        Value traced{"RT", "ray-traced; RTX/DXR card, Direct3D 12, needs Sun", "-SaReflections"};
        traced.needsSetting = "light";
        traced.needsValues = {1, 2};
        Setting s = Make("reflections", "Reflections", Category::Quality, {{"Off", "", ""}, std::move(traced)},
                         "Ray-traced reflections on wet roads, car bodies, car glass and the sea, instead of the "
                         "cars' painted reflection. Needs Sun or Sun RT, a ray tracing card (NVIDIA RTX, AMD RX 6000 "
                         "or newer) and Direct3D 12.");
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0184-ray-traced-reflections.ru.md";
        Add(registry, std::move(s));
    }
    {
        // ADR 0196 (docs/notes/ray-tracing.ru.md stage 3a): Lumen hardware ray-traced global
        // illumination on the sun's lit materials, balanced against the executable's prelight
        // (sa::gi::Balance), so it needs "light" Sun or Sun RT like the reflections; offered only
        // where the run can trace rays. Not in the presets.
        Value traced{"RT", "ray-traced; RTX/DXR card, Direct3D 12, needs Sun", "-SaGlobalIllumination"};
        traced.needsSetting = "light";
        traced.needsValues = {1, 2};
        Setting s = Make("gi", "Global illumination", Category::Quality, {{"Off", "", ""}, std::move(traced)},
                         "Ray-traced bounced light: sunlight bouncing off the ground and walls into shadows, "
                         "colour bleeding, darker corners. Needs Sun or Sun RT, a ray tracing card (NVIDIA RTX, AMD "
                         "RX 6000 or newer) and Direct3D 12.");
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0196-ray-traced-gi-ao.ru.md";
        Add(registry, std::move(s));
    }
    {
        // ADR 0196: ray-traced ambient occlusion (Unreal's RTAO on the whole colour without GI,
        // Lumen's short-range AO on the bounced light with GI; sa::gi::Choose).
        Value traced{"RT", "ray-traced; RTX/DXR card, Direct3D 12, needs Sun", "-SaAmbientOcclusion"};
        traced.needsSetting = "light";
        traced.needsValues = {1, 2};
        Setting s = Make("ao", "Ambient occlusion", Category::Quality, {{"Off", "", ""}, std::move(traced)},
                         "Ray-traced contact shadows in corners, under cars and where objects meet. With global "
                         "illumination on it darkens the bounced light only. Needs Sun or Sun RT, a ray tracing card "
                         "and Direct3D 12.");
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0196-ray-traced-gi-ao.ru.md";
        Add(registry, std::move(s));
    }
    {
        // ADR 0197 (docs/notes/ray-tracing.ru.md stage 3b): the step's CPointLights (lamps,
        // headlights, fires) as Unreal local lights with hardware ray-traced shadows, at most
        // -SaLocalShadowsMax lights within -SaLocalShadowsRadius of the camera. They light the
        // sun's lit materials, so the value needs "light" Sun or Sun RT; offered only where the run
        // can trace rays (FSaGraphicsOptions::IsValueAvailable). Not in the presets.
        Value traced{"RT", "ray-traced; RTX/DXR card, Direct3D 12, needs Sun", "-SaLocalShadows"};
        traced.needsSetting = "light";
        traced.needsValues = {1, 2};
        Setting s = Make("localshadows", "Street lamp and headlight shadows", Category::Quality,
                         {{"Off", "", ""}, std::move(traced)},
                         "Street lamps, headlights and fires light the world around them and cast ray-traced "
                         "shadows (the nearest 8 within 60 m). The original lights only peds and cars and casts "
                         "nothing. Needs Sun or Sun RT, a ray tracing card and Direct3D 12.");
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0197-rt-glass-water-local-shadows.ru.md";
        Add(registry, std::move(s));
    }
    {
        // Bug 248: RenderStoredShadows (0x70A960) and RenderStencilShadows (0x7113B0) each darken
        // the frame on their own, so a ped's shadow inside a car's stencil shadow darkens twice.
        Setting s = Make("shadowstack", "Overlapping shadows", Category::Quality,
                         {{"Single", "", ""}, {"Original", "", "-SaShadowsStack"}},
                         "Where a ped's shadow falls inside a car's or an object's shadow, Single darkens it like the "
                         "darker one alone. Original darkens it twice, as the game does.");
        s.original = 1;
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0168-shadow-overlap.ru.md";
        Add(registry, std::move(s));
    }
    {
        // Bug 322, ADR 0179: CStencilShadows::RenderStencilShadows (0x7113B0) darkens wherever the
        // stencil counts a volume, with a hard edge. Soft blurs that screen by a penumbra that
        // widens with the distance from the shadow's caster (a post process material).
        Setting s = Make("softshadows", "Soft shadows", Category::Quality,
                         {{"On", "", ""}, {"Off", "", "-SaStencilShadowsHard"}},
                         "Softens the edges of the shadows of cars, bikes, poles and objects, wider the farther the "
                         "shadow falls from what casts it. Off keeps the game's hard edges.");
        s.original = 1;
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0179-soft-stencil-shadows.ru.md";
        Add(registry, std::move(s));
    }
    {
        // Bug 322, ADR 0179: at the same timecycle strength the executable darkens a ped's
        // real-time shadow up to intensity * 128 / 255 (DrawBlurryRaster2's gradient) and the stencil
        // shadows by (strength * 50) >> 8: the player's shadow about 2.6 times darker.
        Setting s = Make("shadowtone", "Shadow darkness", Category::Quality,
                         {{"Even", "", ""}, {"Original", "", "-SaPedShadowExeDarkness"}},
                         "Even darkens CJ's own shadow no more than the shadows of cars and objects next to it. "
                         "Original keeps the game's darker shadow of the player.");
        s.original = 1;
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0179-soft-stencil-shadows.ru.md";
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("skysmooth", "Smooth sky gradients", Category::Quality,
                         {{"On", "", ""}, {"Original", "", "-SaNoOutputDither -SaSkyLinear"}},
                         "Removes banding from the sky and the colour filter: a half-float post chain, a final dither "
                         "and smooth sky ramps. Original keeps the executable's 8-bit steps and linear ramps.");
        s.original = 1;
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0015-sky-no-banding.ru.md";
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("deband", "Texture debanding", Category::Quality,
                         {{"On", "", ""}, {"Original", "", "-SaExeTextureSteps"}},
                         "Smooths the 8-bit steps in the clouds', particles' and shadows' textures.");
        s.original = 1;
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0016-texture-deband.ru.md";
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("lightsmooth", "Smooth lights", Category::Quality,
                         {{"On", "", ""}, {"Original", "", "-SaNeonExe -SaLightsStepped"}},
                         "Street lights and neon fade between the game's steps instead of switching in 30 FPS steps.");
        s.original = 1;
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0018-lights-smooth-neon.ru.md";
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("weaponalpha", "Weapon edges", Category::Quality,
                         {{"Smooth", "", ""}, {"Original", "", "-SaWeaponAlphaBlend"}},
                         "Draws the cut-out parts of a weapon in the hand as an alpha test with depth and the ped's "
                         "light; the anti-aliasing smooths their edges. Original blends them without depth.");
        s.original = 1;
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0133-weapon-alpha-coverage.ru.md";
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("wireaa", "Thin wires", Category::Quality,
                         {{"Smooth", "", ""}, {"Original", "", "-SaWireAAExe"}},
                         "Keeps power and phone wires one pixel wide and unbroken at any distance and with any "
                         "anti-aliasing, at an opacity of their true width. Original draws the wire texel at each "
                         "pixel's centre, which breaks a distant wire into dashes.");
        s.original = 1;
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0203-wire-aa.ru.md";
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("hdtextures", "HD interface textures", Category::Quality,
                         {{"From mods", "", ""}, {"Off", "", "-SaNoHd"}},
                         "Uses the HD interface textures of the mods installed in your game folder, when there are any.");
        s.original = 1;
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0017-hd-asset-overrides.ru.md";
        Add(registry, std::move(s));
    }

    // Upscaling & frame generation (docs/adr/0153-render-scale.ru.md).
    {
        Setting s = Make("scale", "Render scale", Category::Upscaling,
                         {{"100 %"}, {"85 %"}, {"77 %"}, {"67 %"}, {"58 %"}, {"50 %"}, {"Auto 60 FPS"}, {"Auto 120 FPS"}},
                         "Renders the scene at a share of the output resolution and upscales it; the HUD and menus stay "
                         "sharp. Auto lowers the share to hold the frame rate.");
        s.presets = {3, 1, 0, 0};
        s.reference = "docs/adr/0153-render-scale.ru.md";
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("upscaler", "Upscaler", Category::Upscaling,
                         {{"Auto"}, {"Spatial"}, {"TSR"}, {"DLSS"}, {"FSR"}, {"XeSS"}},
                         "How a reduced render scale reaches the screen. Auto keeps the upscale of a temporal "
                         "anti-aliasing (TSR, TAA, DLAA) and uses TSR for the others below 100 %. Spatial stretches "
                         "the frame after TAA (TSR and DLAA become TAA). DLSS, FSR and XeSS need their vendor plugin "
                         "installed.");
        s.reference = "docs/adr/0153-render-scale.ru.md";
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("framegen", "Frame generation", Category::Upscaling, {{"Off"}, {"DLSS"}, {"FSR"}, {"XeSS"}},
                         "Inserts generated frames between rendered ones. Needs a vendor plugin and Direct3D 12; the "
                         "simulation is not affected.");
        s.reference = "docs/adr/0153-render-scale.ru.md";
        Add(registry, std::move(s));
    }

    // Effects: Unreal post effects the executable does not have (docs/notes/ue-graphics.ru.md).
    {
        Setting s = Make("bloom", "Bloom", Category::Effects, {{"Off"}, {"Soft", "+0.10 ms"}, {"Strong", "+0.05 ms"}},
                         "A glow around bright areas.");
        s.presets = {0, 0, 0, 1};
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("lensflares", "Lens flares", Category::Effects, {{"Off"}, {"On", "~0 ms"}},
                         "Flares from the sun and bright lights.");
        s.presets = {0, 0, 0, 1};
        Add(registry, std::move(s));
    }
    Add(registry, Make("motionblur", "Motion blur", Category::Effects, {{"Off"}, {"On", "+0.11 ms"}, {"Strong", "+0.11 ms"}},
                       "Blurs fast movement of the camera and of objects."));
    Add(registry, Make("tonecurve", "Filmic tone curve", Category::Effects, {{"Off"}, {"On", "~0 ms"}},
                       "Unreal's filmic tone curve: deeper shadows, softer highlights."));
    Add(registry, Make("vivid", "Vivid colours", Category::Effects, {{"Off"}, {"On", "~0 ms"}},
                       "More saturation and contrast."));
    Add(registry, Make("vignette", "Vignette", Category::Effects, {{"Off"}, {"On", "+0.10 ms"}},
                       "Darkens the corners of the picture."));
    Add(registry, Make("filmgrain", "Film grain", Category::Effects, {{"Off"}, {"On", "~0 ms"}}, "Adds a fine film grain."));
    Add(registry, Make("fringe", "Chromatic aberration", Category::Effects, {{"Off"}, {"On", "~0 ms"}},
                       "Colour fringes towards the edges of the picture."));

    // View distance.
    {
        Setting s = Make("viewdist", "Detail distance", Category::ViewDistance,
                         {{"Original", "", "-SaStreamExe"}, {"500 m", "", "-SaHdDistance=500"}, {"800 m", "", ""}},
                         "How far detailed models replace the low-detail ones, with more memory for streaming. Original "
                         "keeps the executable's distances (300 m) and streaming budget. The menu's Draw Distance "
                         "slider still scales all of them.");
        s.modern = 2;
        s.presets = {1, 1, 2, 2};
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0011-generous-streaming-hd-800.ru.md";
        Add(registry, std::move(s));
    }
    {
        // Two deviations in one option: the fade per entity (ADR 0013) and, under a temporal
        // anti-aliasing, drawn dithered instead of blended (ADR 0162; the dither follows the "aa"
        // option live, sa::gfx::ChooseWorldFade). Value names are saved, so the order is free;
        // "Original" stays the second for the ini files and -SaGfx=lodfade:1 written before.
        Setting s = Make("lodfade", "Level-of-detail fade", Category::ViewDistance,
                         {{"Per object", "", ""}, {"Original", "", "-SaLodFadeExe -SaFadeAlpha"},
                          {"Per object blended", "", "-SaFadeAlpha"}},
                         "Each object fades between its detailed and low-detail model by itself, dithered under a "
                         "temporal anti-aliasing (TSR, TAA, DLAA) so it stays lit and shadowed while it fades. "
                         "Blended fades it alpha-blended as the executable does. Original fades a whole model type "
                         "at once, blended, as the executable does.");
        s.original = 1;
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0162-lod-fade-dither-temporal.ru.md";
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("carfade", "Traffic fade-in", Category::ViewDistance,
                         {{"Smooth", "", ""}, {"Original", "", "-SaCarFadeExe"}},
                         "Traffic cars fade in at any distance instead of appearing at once.");
        s.original = 1;
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0027-car-fade.ru.md";
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("grass", "Grass distance", Category::ViewDistance,
                         {{"Far", "", ""}, {"Original", "", "-SaPlantsExe"}},
                         "Grass and plants reach 150 m instead of the executable's 60 m and thin out without a hard edge.");
        s.original = 1;
        s.presets = {1, 0, 0, 0};
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0026-plants-farther.ru.md";
        Add(registry, std::move(s));
    }

    // Performance: optimisations that do not mean to change the picture; the player's in both modes.
    {
        Setting s = Make("hlod", "Far city proxies", Category::Performance,
                         {{"On", "", ""}, {"Off", "", "-SaNoHlod"}},
                         "Draws the far city from merged proxies beyond 400 m: far fewer draw calls for the same models.");
        s.scope = Scope::Shared;
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0043-hlod-proxies.ru.md";
        Add(registry, std::move(s));
    }
    {
        Setting s = Make("farpose", "Far ped animation rate", Category::Performance,
                         {{"Every frame", "", ""}, {"Every 2nd frame", "", "-SaPedFarPoseRate=2"},
                          {"Every 4th frame", "", "-SaPedFarPoseRate=4"}},
                         "Poses the bones of peds farther than 50 m less often. Their movement and the game are not "
                         "affected.");
        s.scope = Scope::Shared;
        s.applies = Applies::Restart;
        s.reference = "docs/adr/0025-far-ped-pose-rate.ru.md";
        Add(registry, std::move(s));
    }
}

}
