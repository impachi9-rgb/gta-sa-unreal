#pragma once

#include "PlayerControl.h"
#include "SaCoreExport.h"

#include <cstdint>

// The camera view cycling of CCamera::CamControl (0x527FA0), ported from the gta_sa.exe 1.0 US
// disassembly: the "change camera view" button (V / Home, select in pad layout 0) steps
// CCamera::m_nPedZoom on foot and m_nCarZoom in a vehicle; the zoom picks the follow camera's
// distance (CCamera::m_fPedZoomBase / m_fCarZoomBase, smoothed by the follow camera, see
// FollowCamera::UpdatePedZoom and UpdateCarZoom), car zoom 0 the first-person view
// (MODE_1STPERSON) and car zoom 5 the cinematic camera (m_bObbeCinematicCarCamOn).
// docs/notes/controls.ru.md and docs/notes/follow-camera.ru.md.
namespace sa {

// What CamControl reads, besides the pad and the zoom, before it steps a zoom.
struct CameraZoomConditions {
    bool replayPlayback{};                // CReplay::Mode == MODE_PLAYBACK (0xA43088 == 1)
    bool wideScreenOn{};                  // CCamera::m_bWideScreenOn (+0x3D)
    bool failedCullZoneTest{};            // CCamera::m_bFailedCullZoneTestPreviously (+0x54)
    bool firstPersonBeingUsed{};          // CCamera::m_bFirstPersonBeingUsed (+0x1F), on foot only
    bool lookingAtPlayer{true};           // CCamera::m_bLookingAtPlayer (+0x2B)
    std::int32_t whoIsInControlOfTheCamera{}; // CCamera +0xB0 (2: the player may still cycle)
    bool coopGame{};                      // CGameLogic::IsCoopGameGoingOn (0x441390)
    bool disableFirstPersonInCar{};       // CCamera::m_bDisableFirstPersonInCar (+0x45)
};

// CCamera's cull zone check (CamControl 0x52802D..0x528075): every m_nCheckCullZoneThisNumFrames
// CamControl calls the "camera close in" cull zone flag of the player is sampled into
// m_bFailedCullZoneTestPreviously. Values after CCamera::Init (0x5BC520).
struct SA_CORE_API CameraCullZoneCheck {
    std::uint32_t checkCullZoneThisNumFrames{6}; // +0xA8
    std::uint32_t zoneCullFrameNumWereAt{};      // +0xAC
    bool cullZoneChecksOn{};                     // +0x1E
    bool failedCullZoneTestPreviously{};         // +0x54
    // One CamControl call. camCloseInForPlayer is CCullZones::CamCloseInForPlayer (0x72DD20),
    // read only on the frames the check is on.
    void Update(bool camCloseInForPlayer);
};

// CamControl 0x528160..0x528266 for a vehicle target that is not a train: the cycle buttons
// step m_nCarZoom through 0..5 (the up button down, the other up), skipping 4, and skipping 0
// while m_bDisableFirstPersonInCar is set. Returns the new zoom.
SA_CORE_API std::int32_t CycleCarZoom(const PadInput& pad, std::int32_t carZoom, const CameraZoomConditions& c);

// CamControl 0x528D19..0x528DBD for a ped target: m_nPedZoom steps through 1..3.
SA_CORE_API std::uint32_t CyclePedZoom(const PadInput& pad, std::uint32_t pedZoom, const CameraZoomConditions& c);

// The camera view button between the pad and CamControl (a port structure, no exe address):
// CPad::Update runs every simulation step, CamControl every drawn frame. Each step's CPad 0 is
// its own previous state and this step's state (CPad::OldState = NewState, 0x541DD0), whatever
// the player is doing; a step that sees a cycle edge keeps that pad until the next camera frame
// takes it once. So one press is one edge at any step rate and frame rate, on foot and in a
// vehicle alike (bug 174: the host took OldState from the on-foot pad, which a vehicle does not
// update, and saw an edge on every step the key was held).
struct SA_CORE_API CameraCycleLatch {
    ControllerState previous; // the previous step's CPad 0 state
    PadInput pending;         // CPad 0 on the step whose edge is pending
    bool hasPending{};

    // One step's CPad::Update: current is the step's state, mode and disablePlayerControls
    // CPad 0's.
    void Step(const ControllerState& current, std::int16_t mode, std::int16_t disablePlayerControls);
    // One CamControl: the pending pad, or a pad without an edge.
    PadInput Take();
};

// CVehicle::GetVehicleAppearance (0x6D1080) values.
namespace vehicle_appearance {
inline constexpr std::int32_t Automobile = 1, Bike = 2, Heli = 3, Boat = 4, Plane = 5;
}

// CCamera::GetArrPosForVehicleType (0x50AF00): the column of the per-vehicle camera tables.
// Returns false and leaves arrPos for other appearances (CamControl starts it at 0).
SA_CORE_API bool GetArrPosForVehicleType(std::int32_t appearance, std::int32_t& arrPos);

// The car zoom distances by array position (0x8CC3E0, 0x8CC3F4, 0x8CC408): zoom 1, 2, 3.
SA_CORE_API float CarZoomDistance(std::int32_t carZoom, std::int32_t arrPos);

}
