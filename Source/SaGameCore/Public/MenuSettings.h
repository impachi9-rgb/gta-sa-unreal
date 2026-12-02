#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace sa {

// The player's settings as CMenuManager::LoadSettings (0x57C8F0) reads gta_sa.set from
// "GTA San Andreas User Files": version 6, CControllerConfigManager::LoadSettings' key table
// (4 controller types x 59 actions x 12 bytes), then the menu fields, checked by the 'T',
// 0x1D and '_' markers. The defaults are those LoadSettings starts from.
struct MenuSettings {
    float mouseAccelHorizontal{0.0025f}; // CCamera::m_fMouseAccelHorzntl
    bool invertMouseY{true};             // bInvertMouseY; true is "Invert mouse vertically: off"
    bool mouseSteering{};                // CVehicle::m_bEnableMouseSteering
    bool mouseFlying{};                  // CVehicle::m_bEnableMouseFlying
    std::uint8_t sfxVolume{}, radioVolume{}, radioStation{};
    bool radioAutoSelect{}, radioEq{};
    std::int32_t brightness{};           // m_PrefsBrightness
    bool mipMapping{}, tracksAutoScan{};
    std::int32_t antialiasing{1};        // m_nDisplayAntialiasing (1: off)
    std::int32_t fxQuality{};
    float drawDistance{1.2f};            // m_fDrawDistance -> CRenderer::ms_lodDistScale
    bool subtitles{}, widescreen{}, frameLimiter{};
    std::int32_t videoMode{};            // m_nDisplayVideoMode
    std::uint8_t controlMethod{};        // 0: mouse + keys (CCamera::m_bUseMouse3rdPerson)
    std::uint8_t language{};
    bool hud{true};
    std::int32_t radarMode{};
    bool savePhotos{};
    bool mapLegend{};                    // m_bMapLegend
    // m_bPrefsInvertPadX1, InvertPadY1, InvertPadX2, InvertPadY2, SwapPadAxis1, SwapPadAxis2: read
    // from the file (the pad itself does not use them yet).
    std::array<bool, 6> padFlags{};
    std::int8_t radioMode{};             // m_RadioMode (0xBA67F8): user tracks radio / random / sequential
    std::uint32_t userTrackIndex{};      // m_UserTrackIndex (0xBA67F4): the user track played last
};

// Fills settings from the file's bytes; false (settings untouched) for a file LoadSettings
// would reject (wrong version, key table or markers).
SA_CORE_API bool LoadMenuSettings(std::span<const std::uint8_t> file, MenuSettings& settings, std::string* error = nullptr);

// CMenuManager::SaveSettings (0x57C660) writes gta_sa.set in full: version 6, the controller key
// table, the menu fields, then the pad inversion flags, m_bMapLegend, the user track index and the
// RenderWare subsystem. Controls, pad flags and the subsystem are not ported, so they come from
// `previous`, a file LoadMenuSettings accepts; false
// (out untouched) when it does not.
SA_CORE_API bool SaveMenuSettings(std::span<const std::uint8_t> previous, const MenuSettings& settings,
                                  std::vector<std::uint8_t>& out, std::string* error = nullptr);

// The samples per pixel the menu's antialiasing level gives, as RwD3D9ChangeMultiSamplingLevels
// (0x7F8A90) and RwD3D9EngineSetMultiSamplingLevels (0x7F84F0) apply it: the level is the
// D3DMULTISAMPLE_TYPE itself (1: off, n: n samples), compared unsigned. A level the device does not
// support steps down until CheckDeviceMultiSampleType accepts one; below 2 there is no
// multisampling. supportedCounts has bit n set when n samples (2..16) are supported.
SA_CORE_API std::uint32_t MultiSampleCount(std::int32_t level, std::uint32_t supportedCounts);

// SilentPatch's antialiasing levels (SilentPatchSA/SilentPatchSA.cpp, namespace MSAAFixes,
// SilentPatch 74976544adc196fa664831ddc59778e684cf6af0), not the executable's. Its hook on the
// four RwD3D9ChangeMultiSamplingLevels calls (0x5744FD, 0x57D162, 0x57D2A6, 0x746350) asks for
// 1 << (level - 1) samples, so the menu levels 2, 3, 4, 5 are 2, 4, 8, 16 samples. The shift
// count is masked to five bits as x86 `shl` does. MultiSampleCount then applies the result.
SA_CORE_API std::uint32_t SilentPatchMultiSampleType(std::int32_t level);

// SilentPatch's hook on the two RwD3D9EngineGetMaxMultiSamplingLevels calls of the menu (0x57D0EA,
// 0x57D136): the number of levels for the largest supported D3DMULTISAMPLE_TYPE is the index of
// its lowest set bit plus one (_BitScanForward), so 8 samples give four levels (off, 2x, 4x, 8x).
// 0, which the executable never stores, gives one level.
SA_CORE_API std::uint32_t SilentPatchMaxMultiSamplingLevels(std::uint32_t maxType);

}
