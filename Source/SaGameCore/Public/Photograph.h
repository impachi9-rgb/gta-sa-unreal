#pragma once

#include "SaCoreExport.h"

#include <cstdint>
#include <functional>
#include <string>

// The camera weapon's photograph after CWeapon::TakePhotograph (0x73C1F0) in gta_sa.exe 1.0 US:
// the flags it raises, the frame CPostEffects::Render (0x7046E0, 0x7052B2..0x7053E3) saves to the
// gallery one drawn frame later, and the white flash with the frozen clock of
// CSpecialFX::Render2DFXs (0x721660, 0x721BFC..0x721D1C). docs/notes/photograph.ru.md.
namespace sa {

struct PhotoState {
    bool photographHasBeenTaken{}; // byte 0xC8A7C0, set with ms_bTakePhoto
    bool takePhoto{};              // CWeapon::ms_bTakePhoto (0xC8A7C1)
    bool savePhotoFromScript{};    // CPostEffects::m_bSavePhotoFromScript (0xC402D0)
    bool waitForOneFrame{};        // 0xC40321
    bool saveToGallery{};          // 0xC40320
    bool snapShotActive{};         // CSpecialFX::bSnapShotActive (0xC7C714)
    std::uint32_t snapShotFrames{}; // CSpecialFX::SnapShotFrames (0xC7C710)
};

// 0x73C252..0x73C259: TakePhotograph in MODE_CAMERA raises both bytes of 0xC8A7C0.
SA_CORE_API void TakePhotographFlags(PhotoState& state);

struct PhotoRenderInputs {
    bool isSaveDone{};            // FrontEndMenuManager +0x5F (0xBA67A7)
    bool savePhotos{};            // FrontEndMenuManager.m_bSavePhotos (0xBA6830), the menu's "store photos"
    bool activateMenuNextFrame{}; // FrontEndMenuManager +0x33 (0xBA677B)
};

struct PhotoRenderResult {
    // This drawn frame is written to the gallery (CTimer::Suspend, RenderWeaponPedsForPC,
    // JPegCompressScreenToFile of the camera's raster, CTimer::Resume).
    bool saveFrame{};
    // The frame was taken (saved or not): the timer was suspended around it.
    bool taken{};
};

// CPostEffects::Render's photograph part, once per drawn frame. The frame the flag is first
// seen only arms the wait; the next one takes the picture.
SA_CORE_API PhotoRenderResult PhotoRender(PhotoState& state, const PhotoRenderInputs& in);

struct SnapShotFrame {
    bool active{};       // bSnapShotActive on entry
    bool zeroCameraSpeeds{}; // the active CCam's m_fAlphaSpeed and m_fBetaSpeed set to 0
    bool freezeTime{};   // CTimer::ms_fTimeScale = 0 (0xB7CB64)
    bool resetTimeScale{}; // CTimer::ResetTimeScale: ms_fTimeScale = 1, the flash is over
    bool flash{};        // a full-screen quad with src ONE / dst ONE blending
    std::uint8_t shade{}; // its colour and alpha: 255 - 255 * frames / 10 (unsigned)
};

// CSpecialFX::Render2DFXs' snapshot part, once per frame of the executable.
SA_CORE_API SnapShotFrame SnapShotRender(PhotoState& state);

// The executable advances the flash once per drawn frame, at the frame limiter's 30 frames a
// second. The port runs it on that clock: the frames of the executable a drawn frame of
// deltaMs covers (0, 1 or more), carried in accumulatorMs.
SA_CORE_API std::int32_t SnapShotTicks(float& accumulatorMs, float deltaMs);

// "Gallery\gallery%d.jpg" under the user files: the first index from 1 whose file cannot be
// opened (0x70533B..0x70538E).
SA_CORE_API std::string GalleryFileName(std::int32_t index);
SA_CORE_API std::int32_t FirstFreeGalleryIndex(const std::function<bool(std::int32_t)>& exists);

} // namespace sa
