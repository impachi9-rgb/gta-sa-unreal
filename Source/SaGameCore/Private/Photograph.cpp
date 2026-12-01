#include "Photograph.h"

#include <cstdio>

namespace sa {

void TakePhotographFlags(PhotoState& state) {
    state.photographHasBeenTaken = true; // 0x73C252
    state.takePhoto = true;              // 0x73C259
}

// CPostEffects::Render, 0x7052B2..0x7053E3.
PhotoRenderResult PhotoRender(PhotoState& state, const PhotoRenderInputs& in) {
    PhotoRenderResult out;
    // 0x7052B2: a save in progress drops the photograph. AL keeps the flag as read, or 0.
    if (state.takePhoto && in.isSaveDone) {
        state.takePhoto = false;
        state.savePhotoFromScript = false;
    }
    const bool take = state.takePhoto;
    if (!state.waitForOneFrame) {
        // 0x7052DB: the first frame arms the wait and decides whether to keep the picture.
        if (take) {
            if (in.savePhotos) {
                state.saveToGallery = true;
            }
            state.waitForOneFrame = true;
        }
        return out;
    }
    if (!take) {
        return out; // 0x705303: the wait stays armed for the next photograph
    }
    // 0x705309.
    state.waitForOneFrame = false;
    out.taken = true;
    out.saveFrame = state.saveToGallery;
    // 0x7053B4: no flash when the menu opens on the next frame.
    if (!in.activateMenuNextFrame) {
        state.snapShotActive = true;
        state.snapShotFrames = 0;
    }
    state.saveToGallery = false;
    state.takePhoto = false;
    state.savePhotoFromScript = false;
    return out;
}

// CSpecialFX::Render2DFXs, 0x721BFC..0x721D1C.
SnapShotFrame SnapShotRender(PhotoState& state) {
    SnapShotFrame out;
    if (!state.snapShotActive) {
        return out;
    }
    out.active = true;
    out.zeroCameraSpeeds = true;
    const std::uint32_t frames = state.snapShotFrames + 1;
    state.snapShotFrames = frames;
    if (frames > 20) { // 0x721C34: JBE 20
        state.snapShotActive = false;
        out.resetTimeScale = true;
        return out;
    }
    out.freezeTime = true;
    if (frames < 10) {
        // 0x721C72: frames * 255 / 10 by the multiply-shift, unsigned.
        out.flash = true;
        out.shade = static_cast<std::uint8_t>(255u - (frames * 255u) / 10u);
    }
    return out;
}

std::int32_t SnapShotTicks(float& accumulatorMs, float deltaMs) {
    constexpr float kFrameMs = 1000.0f / 30.0f;
    accumulatorMs += deltaMs;
    std::int32_t ticks = 0;
    while (accumulatorMs >= kFrameMs) {
        accumulatorMs -= kFrameMs;
        ++ticks;
    }
    return ticks;
}

std::string GalleryFileName(std::int32_t index) {
    char name[32];
    std::snprintf(name, sizeof(name), "Gallery/gallery%d.jpg", static_cast<int>(index));
    return name;
}

std::int32_t FirstFreeGalleryIndex(const std::function<bool(std::int32_t)>& exists) {
    std::int32_t index = 1;
    while (exists(index)) {
        ++index;
    }
    return index;
}

} // namespace sa
