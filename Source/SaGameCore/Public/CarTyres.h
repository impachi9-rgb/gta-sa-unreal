#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>

// Shooting a car's tyres, as gta_sa.exe 1.0 US does it: the wheel spheres a bullet's line is
// tested against (CAutomobile::SetUpWheelColModel, 0x6A3060, and the tyre branch of
// CWorld::ProcessLineOfSightSectorList, 0x566EE0), CAutomobile::BurstTyre (0x6A32B0),
// CVehicle::FindTyreNearestPoint (0x6D7BC0), and what a burst tyre does to the handling
// (CAutomobile::DoBurstAndSoftGroundRatios 0x6A47F0, CVehicle::ProcessWheel 0x6D6C00) and to the
// drawn wheel (CAutomobile::UpdateWheelMatrix 0x6AA290). docs/notes/car-tyres.ru.md.
namespace sa {

class CrtRandom;
struct VehiclePhysicsState;

// eCarPiece of the wheels (the col point's piece of a wheel sphere).
namespace car_piece {
inline constexpr std::uint8_t WheelLf = 13, WheelRf = 14, WheelRl = 15, WheelRr = 16;
}

// CDamageManager wheel status.
namespace wheel_status {
inline constexpr std::uint8_t Ok = 0, Burst = 1, Missing = 2;
}

// What SetUpWheelColModel reads: the model, the wheel frames' positions in model space (the
// frame matrices CAutomobile::PreRender left: the dummy's x and y, z the wheel's
// wheelPosition) and CVehicleModelInfo's wheel sizes (+0x40 front, +0x44 rear).
struct WheelColSetup {
    std::int32_t modelId{-1};
    // m_aCarNodes CAR_WHEEL_LF, CAR_WHEEL_LB, CAR_WHEEL_RF, CAR_WHEEL_RB.
    Vector3 leftFront{}, leftBack{}, rightFront{}, rightBack{};
    // CAR_WHEEL_LM and CAR_WHEEL_RM, used only when both frames exist.
    bool hasMiddle{};
    Vector3 leftMiddle{}, rightMiddle{};
    float wheelSizeFront{1.0f}, wheelSizeRear{1.0f};
};

// CAutomobile::SetUpWheelColModel (0x6A3060): out gets the car's bounding box and sphere and
// one sphere per wheel (radius size / 2, material 0x43, piece 13..16, lighting 0xFF). False for
// the tractor, the combine and the kart (0x213, 0x214, 0x23B), whose wheels cannot be shot.
SA_CORE_API bool SetUpWheelColModel(const ColModel& carCollision, const WheelColSetup& setup, ColModel& out);

// One vehicle of CWorld::ProcessLineOfSightSectorList (0x566EE0) with bIncludeCarTyres in a
// vehicle list: the body (only for a vehicle that uses collision; the exe skips one that does
// not, wheels included) at the nearest touch so far, then the wheels from the touch the list
// had before this vehicle. A wheel hit nearer than the result wins; one further away still wins
// when the line crosses the body from one side to the wheel on the other and runs within 60
// degrees of the car's right axis (|dir . right| / |dir| > 0.5). wheels null: no tyre test
// (bIncludeCarTyres off, or SetUpWheelColModel false). Returns true when this vehicle became
// the hit; touch and point then hold it.
SA_CORE_API bool ProcessVehicleLineOfSight(const LineSegment& line, const Matrix& matrix, ColModel& body,
                                           bool usesCollision, ColModel* wheels, ColPoint& point, float& touch,
                                           bool shootThroughCheck, const SurfaceFilters* surfaces = nullptr);

// CVehicle::FindTyreNearestPoint (0x6D7BC0): the wheel (CAR_WHEEL_*) nearest to the world
// point (x, y) by the sides of the car's matrix; a bike answers 0 (front) or 1 (rear).
SA_CORE_API std::int32_t FindTyreNearestPoint(const Matrix& matrix, bool bike, float x, float y);

// What CAutomobile::BurstTyre asks of the other systems when a tyre bursts.
struct TyreBurst {
    bool burst{};                 // the result
    std::int32_t wheel{-1};       // the CAR_WHEEL_* index set to WHEEL_STATUS_BURST
    // CStats::IncrementStat(STAT_TIRES_POPPED_WITH_GUNFIRE 0x81, 1), and
    // m_vehicleAudio.AddAudioEvent(AE_TYRE_BURST 0x5A, 0) are due with every burst.
    bool switchToRealPhysics{};   // CCarCtrl::SwitchVehicleToRealPhysics: the car was STATUS_SIMPLE
};

// CAutomobile::BurstTyre (0x6A32B0) for the car piece (13..16; another piece is used as the
// wheel index itself, as the exe does). Not for the rhino (0x1B0), bTyresDontBurst
// (+0x42B bit 7) or bRenderScorched (+0x40 bit 29). With physicalEffect the car gets a random
// push along its right axis and a random turn (two rand() calls) and m_nFakePhysics = 0.
SA_CORE_API TyreBurst BurstTyre(VehiclePhysicsState& car, std::uint8_t piece, bool physicalEffect, CrtRandom& random);

// CAutomobile::DoBurstAndSoftGroundRatios (0x6A485F..0x6A48E2) for a burst wheel: with a chance
// that falls with the forward speed the suspension compression rises by a quarter of the
// spring's share of the line, up to 1 (one rand() call).
SA_CORE_API void BurstTyreCompression(float& compression, float lineLength, float springLength, float forwardSpeed,
                                      CrtRandom& random);

// CVehicle::ProcessWheel (0x6D6D15..0x6D6DA7) for a burst wheel: the side force right gets
// min(fwdSpeed, 0.3) * GetRandomNumberInRange(-0.13, 0.13) added (one rand() call).
SA_CORE_API float BurstTyreSideForce(float right, float fwdSpeed, CrtRandom& random);

// CAutomobile::UpdateWheelMatrix (0x6AA695..0x6AA6C0) for a burst wheel: the wheel's z angle
// wobbles by sin(x angle) * 0.3 on top of its steer.
SA_CORE_API float BurstTyreWheelAngle(float steerAngle, float xAngle);

}
