#pragma once

#include "Garages.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <span>

// The garage camera of CCamera::CamControl (0x527FA0) for a vehicle target, ported from the
// gta_sa.exe 1.0 US disassembly (gta-reversed has CamControl unreversed): while the player's car
// is in a garage camera zone and CGarages::bCamShouldBeOutside is set (a Pay'n'Spray, a bomb shop
// or a mod garage with its door shut), the camera takes MODE_FIXED at a point outside the door
// and looks at the car; when the flag clears it goes back to MODE_CAM_ON_A_STRING with
// m_bJustCameOutOfGarage. docs/notes/garages.ru.md.
namespace sa::garages {

// CGarage::FindDoorsWithGarage (0x449FF0): of the door objects of a garage (object pool order,
// walked from the end), the one nearest to the garage's centre and the next one; -1 for none.
SA_CORE_API std::array<std::int32_t, 2> FindDoorsWithGarage(const Garage& g, std::span<const Vector3> doorPositions);

// A door object FindDoorsWithGarage found: its own position and its CDummyObject's
// (CObject::m_pDummyObject +0x170: the closed door's placement and its matrix's right vector).
struct GarageCameraDoor {
    Vector3 position{};
    Vector3 dummyPosition{};
    Vector3 dummyRight{1.f, 0.f, 0.f};
};

// The CCamera fields of the garage camera.
struct GarageCameraState {
    bool garageFixedCamPositionSet{}; // m_bGarageFixedCamPositionSet (+0x4E)
    bool playerIsInGarage{};          // m_bPlayerIsInGarage (+0x26)
    bool justCameOutOfGarage{};       // m_bJustCameOutOfGarage (+0x28), cleared by every CamControl
    Vector3 fixedModeSource{};        // m_vecFixedModeSource (SetCamPositionForFixedMode 0x50BEC0)
    Vector3 fixedModeUpOffset{};      // m_vecFixedModeUpOffSet
};

struct GarageCameraInputs {
    Vector3 targetPosition{};         // m_pTargetEntity's position (the player's vehicle)
    bool inCameraZone{};              // CGarages::IsPointInAGarageCameraZone(targetPosition)
    const Garage* garageWeAreIn{};    // TheCamera.m_pToGarageWeAreIn, null for none
    const GarageCameraDoor* door1{};  // FindDoorsWithGarage's doors of that garage
    const GarageCameraDoor* door2{};
    bool camShouldBeOutside{};        // CGarages::bCamShouldBeOutside (0x96BFE4)
    bool lookingAtPlayer{true};       // m_bLookingAtPlayer (+0x2B)
    std::int16_t whoIsInControl{};    // m_nWhoIsInControlOfTheCamera (+0xB0), 2 the cinematic camera
};

struct GarageCameraResult {
    // The mode CamControl asks for: MODE_FIXED (15) or MODE_CAM_ON_A_STRING (18).
    std::int16_t mode{18};
    bool positionSet{};               // SetCamPositionForFixedMode ran this frame
};

// CamControl 0x5282F7..0x528ABF for a vehicle that is not a train, a boat or a bike on stairs (the
// CCullZones stairs camera of the same code is the caller's). Clears justCameOutOfGarage first, as
// CamControl does at its start (0x527FD6).
SA_CORE_API GarageCameraResult ProcessGarageCamera(GarageCameraState& state, const GarageCameraInputs& in);

// The fixed source CamControl gives a garage (0x528696..0x528A57); exposed for the tests.
SA_CORE_API Vector3 GarageFixedCameraSource(const Garage& g, const GarageCameraDoor* door1,
                                            const GarageCameraDoor* door2, const Vector3& target);

}
