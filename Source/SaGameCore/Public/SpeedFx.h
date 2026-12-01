#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

// The radial blur of a fast car, as gta_sa.exe 1.0 US draws it: CPostEffects::Render's speed
// part (0x704D7B..0x704F1F) chooses the speed, CPostEffects::SpeedFX (0x7030A0) draws copies
// of the frame (the copy CPostEffects::Render takes first), each slightly zoomed in, over the
// frame. docs/notes/speed-fx.ru.md has the details.
namespace sa {

// What CPostEffects::Render reads for SpeedFX.
struct SpeedFxGate {
    bool speedFx{true};                  // m_bSpeedFX (0x8D5100)
    bool userFlag{true};                 // m_bSpeedFXUserFlag (0x8D5108)
    bool userFlagCurrentFrame{true};     // m_bSpeedFXUserFlagCurrentFrame (0x8D5109)
    float manualSpeed{};                 // m_fSpeedFXManualSpeedCurrentFrame (0xC402C8)
    bool inVehicle{};                    // FindPlayerVehicle()
    std::int32_t vehicleType{};          // CVehicle::m_nVehicleSubType (+0x594): 3..6 have none
    bool nosInstalled{};                 // handling flag NOS_INST (+0x38C bit 0x80000)
    float nitro{};                       // CAutomobile +0x8A4: below 0 while the nitro burns
    Vector3 moveSpeed{};                 // m_vecMoveSpeed
    Vector3 forward{};                   // the matrix's forward row
    float gasPedal{};                    // m_fGasPedal (+0x49C)
    bool cutsceneRunning{};              // CCutsceneMgr::ms_running (0xB5F851)
    Vector3 playerSpeed{};               // FindPlayerSpeed(): the vehicle's move speed
};

// Whether SpeedFX runs this frame and its argument.
struct SpeedFxCall {
    bool call{};
    float speed{};
};
SA_CORE_API SpeedFxCall SpeedFxForFrame(const SpeedFxGate& in);

// One copy of the frame: the texture coordinates of the quad's corners (top left, top right,
// bottom left, bottom right). DrawQuad (0x700EC0) draws it as a strip, triangles (0, 1, 2) and
// (1, 2, 3), white with alpha 36 (0x8D5104) over the frame, source alpha over inverse.
struct SpeedFxPass {
    std::array<float, 8> uv{};           // u0 v0 u1 v1 u2 v2 u3 v3
};

// CPostEffects::SpeedFX (0x7030A0). lookDirection is the active camera's m_nDirectionWasLooking
// (Cams[].+0x28; 1 and 2 blur from one side only); uvRect is ms_imf's front buffer rectangle
// (U1, V1, U2, V2: 0xC40164..0xC40170); rand is the CRT rand (called only with wobble).
SA_CORE_API std::vector<SpeedFxPass> SpeedFxPasses(float speed, std::int32_t lookDirection,
                                                   const std::array<float, 4>& uvRect,
                                                   const std::function<std::int32_t()>& rand);

constexpr std::uint8_t kSpeedFxAlpha = 36;  // 0x8D5104

}
