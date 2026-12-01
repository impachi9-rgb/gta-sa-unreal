#include "ScriptCarCommands.h"

#include "ScriptWorldOddJobs.h"

#include <bit>
#include <cmath>

namespace sa::scriptcar {

void SetForwardSpeed(VehiclePhysicsState& car, float speed) {
    // fld speed; fmul [0x859044]; fstp dword (the CVector operator* argument), then 0x40FEC0.
    const float scaled = speed * std::bit_cast<float>(0x3C888889u);
    const Vector3& f = car.matrix.forward;
    car.moveSpeed = {f.x * scaled, f.y * scaled, f.z * scaled};
    if (car.kind == VehicleKind::Heli) {
        car.heli.rotorSpeed = std::bit_cast<float>(0x3E6147AEu); // 0.22
    }
}

bool FreezePosition(VehiclePhysicsState& car, bool on, bool missionScript) {
    constexpr std::uint32_t kFrozen = VehiclePhysicalFlag::kDontApplySpeed | VehiclePhysicalFlag::kDisableCollisionForce;
    if (on) {
        car.physicalFlags |= kFrozen;
        return missionScript;
    }
    car.physicalFlags &= ~kFrozen;
    car.fakePhysics = 0;
    return false;
}

namespace {

// CVector::Normalise (0x59C910): a zero vector becomes (1, y, z).
void Normalise(Vector3& v) {
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(squared > 0.0f)) {
        v.x = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    v = {inverse * v.x, inverse * v.y, inverse * v.z};
}

// One end: the up line, then the down line (0x6AF4CC..0x6AF5F2 for the front).
bool GroundUnder(const VerticalLine& line, Vector3& point, std::uint8_t& lighting) {
    constexpr float kReach = 5.0f; // 0x858C80
    float hitZ = 0.0f, colZ = 0.0f;
    std::uint8_t light = 0;
    bool found = false;
    if (line(point, point.z + kReach, hitZ, light)) {
        colZ = hitZ;
        found = true;
    }
    if (line(point, point.z - kReach, hitZ, light)) {
        // fabs(z - new) < fabs(z - col), compared on the x87 stack.
        if (!found || std::fabs(point.z - hitZ) < std::fabs(point.z - colZ)) {
            colZ = hitZ;
        }
        found = true;
    }
    if (found) {
        // The lighting byte stored is the last line's colpoint (both lines write the same one).
        lighting = light;
        point.z = colZ;
    }
    return found;
}

} // namespace

float TurnToFaceCoordHeading(const Vector3& position, float x, float y) {
    const float dx = position.x - x;
    const float dy = position.y - y;
    float heading = scm::GetATanOfXY(dx, dy) + std::bit_cast<float>(0x3FC90FDBu);
    const float twoPi = std::bit_cast<float>(0x40C90FDBu);
    if (heading > twoPi) {
        heading = heading - twoPi;
    }
    return heading;
}

void TeleportAutomobile(VehiclePhysicsState& car, const Vector3& destination) {
    car.matrix.position = destination;
    car.moveSpeed = {};
    car.turnSpeed = {};
    for (std::size_t i = 0; i < 4; ++i) {
        car.wheelsSuspensionCompression[i] = 1.0f;
        car.wheelCounts[i] = 0.0f;
        car.wheelRotation[i] = 0.0f;
        car.wheelStates[i] = 0;
    }
}

PlaceOnRoadResult PlaceAutomobileOnRoadProperly(VehiclePhysicsState& car, const VerticalLine& line) {
    PlaceOnRoadResult result;
    const auto& lines = car.collision.lines;
    if (lines.size() < 4) {
        return result;
    }
    const float startY = lines[0].start.y;  // [EAX+4] of m_pLines
    const float endY = -lines[3].start.y;   // FLD [EAX+0x64]; FCHS
    const Vector3 forward = car.matrix.forward;
    const Vector3 position = car.matrix.position;
    Vector3 rear{position.x - forward.x * endY, position.y - forward.y * endY, position.z};
    Vector3 front{forward.x * startY + position.x, forward.y * startY + position.y, position.z};
    result.frontFound = GroundUnder(line, front, result.frontLighting);
    result.rearFound = GroundUnder(line, rear, result.rearLighting);
    // vtable +0xD4, CAutomobile::GetHeightAboveRoad: m_fFrontHeightAboveRoad.
    front.z = car.frontHeightAboveRoad + front.z;
    rear.z = car.rearHeightAboveRoad + rear.z;
    const float length = endY + startY;
    Matrix& m = car.matrix;
    m.right = {(front.y - rear.y) / length, -((front.x - rear.x) / length), 0.0f};
    Vector3 along{front.x - rear.x, front.y - rear.y, front.z - rear.z};
    Normalise(along);
    m.forward = along;
    // CVector::CrossProduct (0x59C730) of right and forward.
    m.up = {m.right.y * m.forward.z - m.right.z * m.forward.y, m.right.z * m.forward.x - m.right.x * m.forward.z,
            m.right.x * m.forward.y - m.right.y * m.forward.x};
    const float x = front.x * endY + rear.x * startY;
    const float y = front.y * endY + rear.y * startY;
    const float z = front.z * endY + rear.z * startY;
    const float inverse = 1.0f / length; // 0x858624 / length
    m.position = {x * inverse, y * inverse, z * inverse};
    return result;
}

} // namespace sa::scriptcar
