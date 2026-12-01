#pragma once

#include "Collision.h"
#include "SaCoreExport.h"
#include "VehiclePhysics.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// What a vehicle model needs besides the physics: its collision as the Resource System loader
// compiles it from vehicles/<name>.glb, the wheel frames of CAutomobile::UpdateWheelMatrix
// (0x6AA290) and the paint colours of carcols.dat. docs/notes/vehicle-ingame.ru.md.
namespace sa {

// One collision sphere of the data, in model space (GTA axes): ColSurface material, piece
// (the CColSurface flag byte), lighting (day | night << 4) and light.
struct VehicleCollisionSphere {
    Vector3 centre{};
    float radius{};
    ColSurface surface{};
};

// One collision face of the data: its corners in model space and surface.
struct VehicleCollisionFace {
    std::array<Vector3, 3> corners{};
    std::uint8_t material{};
    std::uint8_t lighting{};
};

// The compile of format.md section 11 for a vehicle: spheres in data order; mesh corners
// take the nearest 1/128 m step (half away from zero after the float product) and corners on
// one step share a vertex, in first-use order; the faces in the order given (the data's
// faceOrder); the box and sphere are the root's collisionBounds. No lines: MakeAutomobile
// builds the suspension lines. Fails above 80 faces (face groups are not compiled).
SA_CORE_API bool BuildVehicleCollision(const Vector3& boxMin, const Vector3& boxMax, const Vector3& sphereCentre,
                                       float sphereRadius, const std::vector<VehicleCollisionSphere>& spheres,
                                       const std::vector<VehicleCollisionFace>& faces, ColModel& out,
                                       std::string* error = nullptr);

// The wheel indices of the physics (CAR_WHEEL_*) and their frames (eCarNodes).
enum class VehicleWheel : int { FrontLeft = 0, RearLeft = 1, FrontRight = 2, RearRight = 3 };

// CAutomobile::UpdateWheelMatrix (0x6AA290) for an automobile with intact tyres and no wheel
// upgrade: the wheel frame in model space from its dummy position (x, y; z is
// wheelPosition), Rotate(side * wheelRotation, 0, steer) after Scale(width, radius, radius).
// wheelScale is CVehicle +0x458 (1 without upgrades). A burst tyre wobbles (BurstTyreWheelAngle). The hydraulics
// and the special models (0x201, 0x214, 0x23B) are not handled.
SA_CORE_API Matrix VehicleWheelMatrix(const VehiclePhysicsState& vehicle, VehicleWheel wheel, const Vector3& dummy,
                                      float wheelScale = 1.0f);

// The wheel's z angle alone (the steer and side part of UpdateWheelMatrix, 0x6AA307..0x6AA486).
SA_CORE_API float VehicleWheelSteerAngle(const VehiclePhysicsState& vehicle, VehicleWheel wheel);

// CMatrix::SetRotate(x, y, z) (0x59AFA0 form, as gta-reversed writes it), position zero.
SA_CORE_API Matrix MatrixFromRotation(float x, float y, float z);

// carcols.dat: the "col" palette (CVehicleModelInfo::ms_vehicleColourTable, 0x5B6890).
struct CarColour {
    std::uint8_t red{}, green{}, blue{};
};
SA_CORE_API std::vector<CarColour> LoadCarColourPalette(std::string_view carcols);

}
