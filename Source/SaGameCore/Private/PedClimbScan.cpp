// CTaskSimpleClimb's ledge search from the gta_sa.exe 1.0 US disassembly: TestForClimb
// (0x6803A0), ScanToGrab (0x67FD30), ScanToGrabSectorList (0x67DE10) and the sphere models of
// CreateColModel (0x67A890). The x87 unit runs at single precision, so every operation rounds
// to float in the order written here.
#include "PedClimbInternal.h"

#include "PedClimbMath.h"
#include "PedPhysicsInternal.h"

#include <bit>
#include <cmath>

namespace sa::jumptask {
namespace {

struct SphereRow {
    float y, z;
};

ColModel SphereModel(const SphereRow* rows, int count, float radius, float boundRadius, Vector3 boundCentre,
                     Vector3 boxMin, Vector3 boxMax) {
    ColModel m;
    m.boxMin = boxMin;
    m.boxMax = boxMax;
    m.sphereCentre = boundCentre;
    m.sphereRadius = boundRadius;
    for (int i = 0; i < count; ++i) {
        ColSphere s;
        s.centre = {0.0f, rows[i].y, rows[i].z};
        s.radius = radius;
        // CColSphere::Set (0x40FD10): material and piece are the index, lighting 0xFF.
        s.surface.material = static_cast<std::uint8_t>(i);
        s.surface.flag = static_cast<std::uint8_t>(i);
        s.surface.brightness = 0xFF;
        m.spheres.push_back(s);
    }
    return m;
}

ClimbColModels& Models(Task& task) {
    Complex* top = task.parent;
    while (top->parent) {
        top = top->parent;
    }
    auto& root = *top;
    if (!root.climbModels) {
        root.climbModels = std::make_unique<ClimbColModels>();
        root.climbModels->climb = MakeClimbColModel(0);
        root.climbModels->standUp = MakeClimbColModel(1);
        root.climbModels->vault = MakeClimbColModel(2);
        root.climbModels->findEdge = MakeClimbColModel(3);
    }
    return *root.climbModels;
}

bool Flat(const Vector3& n) {
    // 0x67E1F2: |x| and |y| at most 0.05 (a NaN counts as flat).
    return !(n.x > 0.05f) && !(n.x < -0.05f) && !(n.y > 0.05f) && !(n.y < -0.05f);
}

bool InList(std::uint8_t piece, std::initializer_list<int> pieces) {
    for (const int p : pieces) {
        if (piece == p) {
            return true;
        }
    }
    return false;
}

struct Scan {
    Context& c;
    ClimbColModels& models;
    Vector3& outPos;
    float& outAngle;
    std::uint8_t& outSurface;
    bool launch, standUp, vault;

    // 0x67E272: a wall contact faces the ped when its normal, turned towards it, points more
    // than 0.3 along the ped's forward; then it is the ledge with that heading.
    bool Wall(const ColPoint& p, std::int32_t entity, std::int32_t& collided) {
        const PedPhysicsState& ped = c.ped;
        float nx = p.normal.x, ny = p.normal.y, nz = p.normal.z;
        const Vector3 v{p.point.x - ped.matrix.position.x, p.point.y - ped.matrix.position.y,
                        p.point.z - ped.matrix.position.z};
        const float dot2 = (v.y * ny + v.x * nx) + nz * 0.0f;
        if (dot2 < 0.0f) {
            nx = nx * -1.0f;
            ny = ny * -1.0f;
            nz = nz * -1.0f;
        }
        const Vector3& f = ped.matrix.forward;
        const float dot = (ny * f.y + nz * f.z) + nx * f.x;
        if (!(dot > 0.3f)) {
            return false;
        }
        outPos = p.point;
        outAngle = static_cast<float>(std::atan2(-static_cast<double>(nx), static_cast<double>(ny)));
        outSurface = p.surfaceB;
        collided = entity;
        return true;
    }

    // ScanToGrabSectorList (0x67DE10) over one list, head first.
    std::int32_t List(const std::vector<std::int32_t>& list) {
        PedPhysicsWorld& physics = c.physics;
        CollisionWorld& world = physics.World();
        PedPhysicsState& ped = c.ped;
        ColModel& cm = vault ? models.vault : standUp ? models.standUp : models.climb;
        const std::int32_t fat = c.in.hasPlayerData ? c.in.climb.fatModifier : 0; // no swim task
        const Vector3 centre = TransformPoint(ped.matrix, cm.sphereCentre);
        std::int32_t collided = -1;
        std::array<ColPoint, 32> points{};
        for (auto it = list.rbegin(); it != list.rend(); ++it) {
            const std::int32_t e = *it;
            if (pedphys::ScanCodeCurrent(physics, e)) {
                continue;
            }
            pedphys::SetScanCode(physics, e);
            const auto& entity = world.BuildingAt(e);
            if (!entity.usesCollision) {
                continue;
            }
            if (world.KindAt(e) == CollisionWorld::EntityKind::Object) {
                // A static object (or one that does not move when hit), without infinite mass.
                const PedPhysicsObject& o = physics.Object(e);
                const bool still = (o.entityFlags & (PedEntityFlag::kIsStatic | PedEntityFlag::kIsStaticWaitingForCollision)) != 0 ||
                    (o.physicalFlags & PedPhysicalFlag::kDisableCollisionForce) != 0;
                if (!still || (o.physicalFlags & PedPhysicalFlag::kInfiniteMass) != 0) {
                    continue;
                }
            } else if (world.KindAt(e) != CollisionWorld::EntityKind::Building) {
                continue;
            }
            ColModel& model = world.Model(entity.model);
            const Vector3 b = pedphys::BuildingBoundCentre(world, e);
            const float dx = centre.x - b.x, dy = centre.y - b.y, dz = centre.z - b.z;
            const float distance = std::sqrt((dx * dx + dz * dz) + dy * dy);
            if (!(model.sphereRadius + cm.sphereRadius > distance)) {
                continue;
            }
            if (ProcessColModels(ped.matrix, cm, entity.matrix, model, points, nullptr, nullptr, false) <= 0) {
                continue;
            }
            if (standUp || vault) {
                return e;
            }
            const ColPoint& p = points[0];
            const std::uint8_t piece = p.pieceA;
            bool skip = InList(piece, {0, 1, 2, 3});
            if (!skip && !(p.point.z > outPos.z) && !std::isnan(p.point.z) && !std::isnan(outPos.z)) {
                // At or below the best so far: only a point behind the ped is taken.
                const Vector3& f = ped.matrix.forward;
                const float rx = p.point.x - outPos.x, ry = p.point.y - outPos.y, rz = p.point.z - outPos.z;
                const float dot = (rz * f.z + ry * f.y) + rx * f.x;
                skip = !(dot < 0.0f);
            }
            if (!skip) {
                skip = !physics.Surfaces().CanClimb(p.surfaceB) || InList(piece, {4, 10, 16});
            }
            if (!skip && (!launch || fat >= 1)) {
                skip = InList(piece, {5, 11, 17});
                if (!skip && fat >= 1 && (!launch || fat >= 2)) {
                    skip = InList(piece, {6, 12, 18});
                }
            }
            if (skip) {
                // 0x67E53E: a sphere at the body or the head row touching means no ledge.
                if (InList(piece, {0, 1, 2, 3, 4, 10})) {
                    return kClimbBlocked;
                }
                continue;
            }
            if (Flat(p.normal)) {
                outPos = p.point;
                outAngle = ped.currentRotation;
                outSurface = p.surfaceB;
                collided = e;
            } else {
                Wall(p, e, collided);
            }
            // 0x67E362: the edge model at the contact finds the top of the ledge.
            Matrix edge = ped.matrix;
            edge.position = p.point;
            if (ProcessColModels(edge, models.findEdge, entity.matrix, model, points, nullptr, nullptr, false) > 0) {
                const ColPoint& q = points[0];
                if (Flat(q.normal)) {
                    outPos = q.point;
                    outSurface = q.surfaceB;
                } else {
                    Wall(q, e, collided);
                }
            }
        }
        return collided;
    }
};

}

// CTaskSimpleClimb::ScanToGrab (0x67FD30).
std::int32_t ScanToGrab(Context& c, Task& task, Vector3& outPos, float& outAngle, std::uint8_t& outSurface,
                        bool launch, bool standUp, bool vault, const Vector3* pedPosition) {
    ClimbColModels& models = Models(task);
    PedPhysicsState& ped = c.ped;
    PedPhysicsWorld& physics = c.physics;
    CollisionWorld& world = physics.World();
    const Vector3 original = ped.matrix.position;
    if (pedPosition) {
        ped.matrix.position = *pedPosition;
    }
    const Vector3& f = ped.matrix.forward;
    const Vector3& p = ped.matrix.position;
    outPos = {f.x * 10.0f + p.x, f.y * 10.0f + p.y, f.z * 10.0f + p.z};
    const Vector3 bound = TransformPoint(ped.matrix, models.climb.sphereCentre);
    const float r = models.climb.sphereRadius;
    const std::int32_t x0 = CollisionWorld::SectorX(bound.x - r), y0 = CollisionWorld::SectorY(bound.y - r);
    const std::int32_t x1 = CollisionWorld::SectorX(r + bound.x), y1 = CollisionWorld::SectorY(r + bound.y);
    pedphys::AdvanceScanCode(physics);
    Scan scan{c, models, outPos, outAngle, outSurface, launch, standUp, vault};
    std::int32_t collided = -1;
    for (std::int32_t y = y0; y <= y1; ++y) {
        for (std::int32_t x = x0; x <= x1; ++x) {
            const std::int32_t buildings = scan.List(world.SectorBuildings(x, y));
            const std::int32_t objects = scan.List(world.RepeatSectorObjects(x, y)); // no vehicles
            if (buildings == kClimbBlocked || objects == kClimbBlocked) {
                return -1; // 0x6800ED: the ped is not put back
            }
            const std::int32_t found = objects >= 0 ? objects : buildings;
            if (found >= 0) {
                if (standUp || vault) {
                    if (pedPosition) {
                        ped.matrix.position = original;
                    }
                    return found;
                }
                collided = found;
            }
        }
    }
    if (pedPosition) {
        ped.matrix.position = original;
    }
    if (collided >= 0 && world.KindAt(collided) == CollisionWorld::EntityKind::Object) {
        // 0x680111: a physical keeps the handhold in its own space.
        const Matrix& m = world.BuildingAt(collided).matrix;
        outPos = TransformPoint(Invert(m), outPos);
        outAngle = static_cast<float>(static_cast<double>(outAngle) - climbmath::Heading(m));
    }
    return collided;
}

std::int32_t TestForClimb(Context& c, Task& task, Vector3& pos, float& angle, std::uint8_t& surface, bool launch) {
    const std::int32_t entity = ScanToGrab(c, task, pos, angle, surface, launch, false, false, nullptr);
    if (entity < 0) {
        return -1;
    }
    Vector3 hand = pos;
    float a = angle;
    climbmath::Handhold(c.physics.World(), entity, hand, a);
    const Vector3 at = climbmath::Offset(hand, a, climbmath::kAtEdgeHorz, climbmath::kAtEdgeVert);
    Vector3 grabPos{};
    float grabAngle = angle;
    std::uint8_t grabSurface{};
    if (ScanToGrab(c, task, grabPos, grabAngle, grabSurface, false, true, false, &at) < 0) {
        return entity;
    }
    angle = std::bit_cast<float>(0xC61C3F9Au); // -9999.9: no room to stand at the edge
    return -1;
}

}

namespace sa {

std::int32_t ClimbFatModifier(float fat) {
    if (fat > 800.0f) {
        return 2;
    }
    if (fat > 400.0f) {
        return 1;
    }
    return 0;
}

float ClimbSpeedModifier(float fat, float muscle) {
    const float x = (fat - 200.0f) / (1000.0f - 200.0f);
    const float clamped = 0.0f > x ? 0.0f : x; // 0x420800 with 0 and x
    float result = clamped * -0.4f + 1.0f;
    result = result + (muscle - 50.0f) * 0.2f / (1000.0f - 50.0f);
    return result < 0.7f ? 0.7f : result;
}

ColModel MakeClimbColModel(int which) {
    using jumptask::SphereRow;
    switch (which) {
    case 0: {
        static constexpr SphereRow rows[] = {
            {-0.06f, 1.2f}, {-0.06f, 1.7f}, {-0.06f, 2.2f}, {-0.06f, 2.5f}, {0.5f, 2.9f}, {0.5f, 2.4f},
            {0.5f, 1.9f}, {0.5f, 1.4f}, {0.5f, 0.9f}, {0.5f, 0.4f}, {1.0f, 2.9f}, {1.0f, 2.4f}, {1.0f, 1.9f},
            {1.0f, 1.4f}, {1.0f, 0.9f}, {1.0f, 0.4f}, {1.5f, 2.9f}, {1.5f, 2.4f}, {1.5f, 1.9f}, {1.5f, 1.4f},
            {1.5f, 0.9f}, {1.5f, 0.4f}};
        return jumptask::SphereModel(rows, 22, 0.4f, 2.02f, {0.0f, 0.75f, 1.65f}, {-0.4f, -0.46f, 0.0f},
                                     {0.4f, 1.9f, 3.3f});
    }
    case 1: {
        static constexpr SphereRow rows[] = {{0.6f, 1.75f}, {0.6f, 1.3f}, {0.6f, 0.85f}, {0.3f, 0.65f},
                                             {0.0f, 0.5f},  {0.0f, 0.1f}, {0.0f, -0.3f}};
        return jumptask::SphereModel(rows, 7, 0.35f, 1.5f, {0.0f, 0.3f, 0.7f}, {-0.35f, -0.35f, -0.65f},
                                     {0.35f, 0.95f, 2.1f});
    }
    case 2: {
        static constexpr SphereRow rows[] = {{1.1f, -0.2f}, {1.1f, 0.2f}, {1.1f, 0.6f},
                                             {0.7f, 0.6f},  {0.35f, 0.6f}, {0.0f, 0.6f}};
        return jumptask::SphereModel(rows, 6, 0.3f, 1.15f, {0.0f, 0.5f, 0.1f}, {-0.35f, -0.35f, -0.6f},
                                     {0.35f, 1.3f, 0.85f});
    }
    default: {
        static constexpr SphereRow rows[] = {
            {-0.5f, 0.5f}, {-0.5f, 0.3f}, {-0.5f, 0.1f}, {-0.5f, -0.1f}, {-0.3f, 0.5f}, {-0.3f, 0.3f},
            {-0.3f, 0.1f}, {-0.3f, -0.1f}, {-0.1f, 0.5f}, {-0.1f, 0.3f}, {-0.1f, 0.1f}, {-0.1f, -0.1f},
            {0.1f, 0.5f},  {0.1f, 0.3f},  {0.1f, 0.1f},  {0.1f, -0.1f}};
        return jumptask::SphereModel(rows, 16, 0.3f, 0.9f, {0.0f, -0.2f, 0.2f}, {-0.3f, -0.8f, -0.4f},
                                     {0.3f, 0.4f, 0.8f});
    }
    }
}

}
