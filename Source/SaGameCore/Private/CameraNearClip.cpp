#include "CameraNearClip.h"

#include "CollisionWorld.h"
#include "FollowCamera.h"

#include <bit>
#include <cmath>
#include <cstdint>

// Ported from the gta_sa.exe 1.0 US disassembly (x87 with PC=24: every product, sum and square
// root rounds to a float; fsin does not). Each comparison keeps the branch the original takes,
// including its result for NaN.
namespace sa {
namespace {

constexpr float Bits(std::uint32_t bits) { return std::bit_cast<float>(bits); }

// |a - b| as the original sums it: (dz*dz + dy*dy) + dx*dx.
float Distance(const Vector3& a, const Vector3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dz * dz + dy * dy + dx * dx);
}

constexpr float kFarDistance = 10.f;                 // 0x8CCD08
constexpr float kFarNearClipScale = 1.f;             // 0x8CCD04
constexpr float kFlyingMinDistForCam = Bits(0x3E99999A); // 0x8CCD00: 0.3
constexpr float kFlyingMinHeight = 10.f;             // 0x8CCCFC
constexpr float kFlyingNearClipScale = 5.f;          // 0x8CCCF8
constexpr float kFlyingDistanceScale = Bits(0x3DCCCCCD); // 0x8CCCF4: 0.1
constexpr float kHeliLowNearClip = Bits(0x3DCCCCCD); // 0x8CCCF0: 0.1
constexpr float kWaterNearDistance = Bits(0x3E99999A);   // 0x8CCCEC: 0.3
constexpr float kWaterNearClip = Bits(0x3DCCCCCD);   // 0x8CCCE8: 0.1
constexpr float kSwimZoomNearClip = Bits(0x3DCCCCCD);    // 0x8CCCE4: 0.1
constexpr float kAirDistForCamScale = 2.f;           // 0x8CCCE0
constexpr float kAirDistanceScale = Bits(0x3E99999A);    // 0x8CCCDC: 0.3
constexpr float kHeadRadiusScale = 1.f;              // 0x8CCCD8
constexpr float kPedNearClipMin = Bits(0x3CA3D70A);  // 0x8CCCD4: 0.02
constexpr float kPedNearClipMax = Bits(0x3E99999A);  // 0x8CCCD0: 0.3
constexpr float kDegToRad = Bits(0x3C8EFA35);        // 0x8595EC
constexpr float kPedFarPlane = 1000000.f;            // 0x497423F0
constexpr std::uint8_t kPedPieceHead = 9;            // PED_PIECE_HEAD
constexpr float kGroundCacheDistance = 20.f;         // 0x858BA4
constexpr float kGroundWideModel = 120.f;            // 0x858BB0

}

float CalculateGroundHeight(CameraGroundHeightState& state, CollisionWorld& world, const Vector3& cameraPosition,
                            std::int32_t type) {
    if (!state.positionSet) {
        state.positionSet = true;
        state.position = {};
    }
    // 0x514BDF: a new line once the camera has moved more than 20 m on an axis.
    const bool moved = std::fabs(state.position.x - cameraPosition.x) > kGroundCacheDistance ||
        std::fabs(state.position.y - cameraPosition.y) > kGroundCacheDistance ||
        std::fabs(state.position.z - cameraPosition.z) > kGroundCacheDistance;
    if (moved) {
        CollisionWorld::Query query;
        query.buildings = true;
        query.dummies = true;
        ColPoint point;
        std::int32_t entity = -1;
        if (world.ProcessVerticalLine({cameraPosition.x, cameraPosition.y, 1000.f}, -1000.f, point, entity, query)) {
            state.hit = point.point.z;
            const CollisionWorld::Building& hit = world.BuildingAt(entity);
            const ColModel& model = world.Model(hit.model);
            state.roof = model.boxMax.z + hit.matrix.position.z;
            // 0x514C9B: under a model wider or longer than 120 m the ground is the hit itself.
            if (model.boxMax.x - model.boxMin.x > kGroundWideModel ||
                model.boxMax.y - model.boxMin.y > kGroundWideModel) {
                state.ground = point.point.z;
            } else {
                state.ground = hit.matrix.position.z + model.boxMin.z;
            }
            if (state.ground < 0.f) {
                state.ground = 0.f;
            }
        }
        state.position = cameraPosition;
    }
    if (type == 2) {
        return state.roof;
    }
    if (type == 1) {
        return state.hit;
    }
    return state.ground;
}

ImproveNearClipResult ImproveNearClip(const ImproveNearClipInputs& in, NearClipEnvironment& env) {
    ImproveNearClipResult out;
    out.nearClip = in.nearClip;
    const auto set = [&out](float value) {
        out.nearClip = value;
        out.set = true;
    };
    // 0x516B5D: a distant camera pulls the plane out to gCurDistForCam.
    if (Distance(in.source, in.target) > kFarDistance) {
        const float plane = kFarNearClipScale * in.curDistForCam;
        if (plane > out.nearClip) {
            set(plane);
        }
    }
    if (in.hasVehicle) {
        // 0x516BAB: planes and helicopters.
        if (in.vehicleSubType == 4 || in.vehicleSubType == 3) {
            if (in.curDistForCam > kFlyingMinDistForCam) {
                const float height = in.source.z - env.GroundHeight();
                if (height > kFlyingMinHeight) {
                    float plane = kFlyingNearClipScale * in.curDistForCam;
                    const float byDistance = Distance(in.source, in.target) * kFlyingDistanceScale;
                    if (byDistance < plane) {
                        plane = byDistance;
                    }
                    if (plane > out.nearClip) {
                        set(plane);
                    }
                }
            } else if (in.vehicleSubType == 3) {
                set(kHeliLowNearClip);
            }
        }
        return out;
    }
    if (!in.ped) {
        return out;
    }
    const FollowCameraPed& ped = *in.ped;
    if (!ped.isStanding) {
        if (ped.swimming) {
            // 0x516CE6: at the water's surface the plane comes in to 0.1.
            const bool swimStateFour = ped.swimState == 4;
            float level = 0.f;
            const bool water = env.WaterLevel(in.source, level);
            const bool atSurface = std::fabs(level - in.source.z) < kWaterNearDistance;
            if (water && atSurface) {
                set(kWaterNearClip);
            } else if (swimStateFour && in.pedZoom == 1) {
                set(kSwimZoomNearClip);
            }
            return out;
        }
        if (!ped.usingParachute && !ped.jetPack) {
            return out;
        }
        // 0x516D82: high in the air on a parachute or a jet pack.
        const float rough = in.source.z - env.GroundHeight(); // GetRoughDistanceToGround 0x516B00
        if (!(rough > kFlyingMinHeight)) {
            return out;
        }
        const float byDistForCam = kAirDistForCamScale * in.curDistForCam;
        const Vector3 d{in.source.x - in.target.x, in.source.y - in.target.y, in.source.z - in.target.z};
        const float byDistance = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) * kAirDistanceScale; // CVector::Magnitude
        const float plane = byDistance < byDistForCam ? byDistance : byDistForCam; // 0x404330
        if (plane > out.nearClip) {
            set(plane);
        }
        return out;
    }
    // 0x516DFD: standing, the plane stays in front of the ped's own spheres.
    const float halfFov = (90.f - in.fov * 0.5f) * kDegToRad;
    const float sideReach =
        static_cast<float>(std::sin(static_cast<double>(halfFov)) * static_cast<double>(in.lastCollisionRadius));
    ColModel model;
    if (!env.PedHitModel(model) || model.spheres.size() < 12) {
        out.pedHitModelMissing = true;
        return out;
    }
    const Vector3& f = in.front;
    const Vector3& s = in.source;
    const float cameraPlane = (f.z * s.z + f.y * s.y) + s.x * f.x;
    float nearest = kPedFarPlane;
    for (std::size_t i = 0; i < 12; ++i) {
        const ColSphere& sphere = model.spheres[i];
        const Vector3& c = sphere.centre;
        float distance = (c.z * f.z + c.x * f.x) + c.y * f.y - cameraPlane - sphere.radius;
        if (sphere.surface.flag == kPedPieceHead) {
            distance = distance - kHeadRadiusScale * sphere.radius;
        }
        if (distance < nearest) {
            nearest = distance;
        }
    }
    if (nearest > sideReach) {
        nearest = sideReach; // 0x517092: the lower clamp is skipped
    } else if (nearest < kPedNearClipMin) {
        nearest = kPedNearClipMin;
    }
    if (nearest > kPedNearClipMax) {
        nearest = kPedNearClipMax;
    }
    // 0x5170C4: to whole centimetres, truncated.
    const auto centimetres = static_cast<std::int32_t>(nearest * 100.f);
    set(static_cast<float>(centimetres) * Bits(0x3C23D70A));
    return out;
}

}
