#include "VehiclePhysicsInternal.h"
#include "ObjectPhysicsInternal.h"

#include "Placement.h"

// The bike parts outside CBike::ProcessControl, ported from the gta_sa.exe 1.0 US disassembly
// (x87 at single precision: each operation rounds to float in the order written). gta-reversed
// served as the map of names; most of CBike is unreversed there (docs/notes/bikes.ru.md).
namespace sa::vehphys {
namespace {

constexpr float kFrictionDefault = std::bit_cast<float>(0x3F666666u); // cHandlingDataMgr+4 (0xC2B9CC)
constexpr std::uint8_t kAdhesionSand = 4;
constexpr std::uint32_t kHandlingOffroad = 0x100000;
constexpr std::uint32_t kHandlingOffroad2 = 0x200000;
constexpr std::uint32_t kModelForceGroundClearance = 0x40000000;

std::uint8_t Group(Context& c, std::uint8_t surface) {
    return static_cast<std::uint8_t>(c.world.Surfaces().GetAdhesionGroup(surface));
}

// CBike::SetupSuspensionLines (0x6B89B0) for a new model: the lines hang from the wheel frames,
// a quarter of the wheel size ahead and behind; the swing arm and fork offsets and the wheel
// heights come from the same frames.
void SetupSuspensionLines(VehiclePhysicsState& bike, const BikeModelSetup& model) {
    auto& b = bike.bike;
    const VehicleHandling& h = bike.handling;
    ColModel& col = bike.collision;
    // CBike::CBike allocates four lines and marks the second (0x6BF75D) when the model has none.
    const bool fresh = col.lines.empty();
    col.lines.assign(4, ColLine{});
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        const bool front = i < 2;
        const float size = front ? model.wheelSizeFront : model.wheelSizeRear;
        const float along = i == 0 || i == 2 ? size * 0.25f : size * std::bit_cast<float>(0xBE800000u);
        Vector3 p = front ? model.wheelFront : model.wheelRear;
        if (i == 0) {
            b.wheelOriginalHeights[0] = p.z;
        } else if (i == 2) {
            b.wheelOriginalHeights[1] = p.z;
            if (model.hasForksRear) {
                const float dy = p.y - model.forksRear.y;
                const float dz = p.z - model.forksRear.z;
                b.swingArmLength = std::sqrt(dz * dz + dy * dy);
            } else {
                b.swingArmLength = 0.0f;
            }
        }
        p.y = p.y + along;
        ColLine& line = col.lines[w];
        line.start = {p.x, p.y, p.z + h.suspensionUpperLimit};
        line.end = {p.x, p.y, line.start.z + ((h.suspensionLowerLimit - h.suspensionUpperLimit) - size * 0.5f)};
        bike.suspensionSpringLength[w] = h.suspensionUpperLimit - h.suspensionLowerLimit;
        bike.suspensionLineLength[w] = line.start.z - line.end.z;
    }
    b.forkYOffset = model.forksFront.y;
    b.forkZOffset = model.forksFront.z;
    b.heightAboveRoad = (1.0f - 1.0f / (h.suspensionForceLevel * 4.0f)) * bike.suspensionSpringLength[0] +
        (model.wheelSizeFront * 0.5f - col.lines[0].start.z);
    bike.wheelPosition[0] = model.wheelSizeFront * 0.5f - b.heightAboveRoad;
    bike.wheelPosition[1] = model.wheelSizeRear * 0.5f - b.heightAboveRoad;
    if (col.lines[0].end.z < col.boxMin.z) {
        col.boxMin.z = col.lines[0].end.z;
    }
    const float low = std::sqrt(SquaredXYZ(col.boxMin));
    const float high = std::sqrt(SquaredXYZ(col.boxMax));
    const float corner = low > high ? low : high;
    if (corner > col.sphereRadius) {
        col.sphereRadius = corner;
    }
    if ((h.modelFlags & kModelForceGroundClearance) != 0 && fresh) {
        // 0x6B8E26: spheres reaching below the wheel bottoms are lifted and shrunk to 0.4 m.
        const float lowest = 0.25f - b.heightAboveRoad;
        for (ColSphere& sphere : col.spheres) {
            if (sphere.centre.z - sphere.radius < lowest) {
                if (sphere.radius > 0.4f) {
                    const float r = sphere.centre.z - lowest;
                    sphere.radius = 0.4f > r ? 0.4f : r;
                }
                sphere.centre.z = lowest + sphere.radius;
            }
        }
    }
}

}

// CPhysical::ApplySpringCollision (0x543C90).
void ApplySpringCollision(Context& c, float forceLevel, const Vector3& direction, const Vector3& point,
                          float springLength, float bias, float& dampingLimit) {
    auto& car = c.car;
    const float stress = 1.0f - springLength;
    if (!(stress > 0.0f)) {
        return;
    }
    const float ts = c.ts() < 3.0f ? c.ts() : 3.0f;
    const float f = stress * car.mass * forceLevel * 0.016f * ts * bias;
    dampingLimit = f;
    const float k = -f;
    ApplyForce(car, {k * direction.x, k * direction.y, k * direction.z}, point, true);
}

// CVehicle::ProcessBikeWheel (0x6D73B0). The braking / driving / reversing flags are statics
// set on every call; "already skidding" (0xC1CDAF) is set by a skidding wheel and never cleared,
// after which every bike wheel loses traction.
void ProcessBikeWheel(Context& c, const Vector3& wheelFwd, const Vector3& wheelRight, const Vector3& contactSpeed,
                      const Vector3& contactPoint, std::int32_t wheelsOnGround, float thrust, float brake,
                      float adhesion, float destabTraction, std::int32_t wheelId, float& wheelSpeed,
                      std::uint32_t& state, std::int32_t special, std::uint16_t wheelStatus) {
    (void)wheelSpeed;
    auto& car = c.car;
    auto& world = c.world;
    const float fwdSpeed = (wheelFwd.y * contactSpeed.y + contactSpeed.z * wheelFwd.z) + wheelFwd.x * contactSpeed.x;
    bool braking = false;
    bool driving = false;
    bool reversing = false;
    if (brake != 0.0f) {
        braking = true;
    } else {
        driving = thrust != 0.0f;
        reversing = thrust < 0.0f;
    }
    if (state != 0) {
        world.bikeWheelAlreadySkidding = true;
    }
    const bool skidding = world.bikeWheelAlreadySkidding;
    state = 0;
    adhesion = c.ts() * adhesion;
    if (skidding) {
        adhesion = adhesion * car.handling.tractionLoss;
    }
    float right = 0.0f;
    float fwd = 0.0f;
    if (special != 2 && special != 3) {
        const float rightSpeed = (wheelRight.z * contactSpeed.z + wheelRight.y * contactSpeed.y) +
            wheelRight.x * contactSpeed.x;
        if (rightSpeed != 0.0f) {
            right = -(rightSpeed / static_cast<float>(wheelsOnGround));
            if (wheelStatus == 1) {
                // A burst tyre wobbles with rand (0x6D74FD): no damage model here.
                ++world.unportedPaths;
            }
        }
    }
    if (driving) {
        fwd = thrust;
        if (right > 0.0f) {
            if (right > adhesion) {
                right = adhesion;
            }
        } else {
            const float limit = -adhesion;
            if (right < limit) {
                right = limit;
            }
        }
    } else if (fwdSpeed != 0.0f) {
        fwd = -(fwdSpeed / static_cast<float>(wheelsOnGround));
        if (!braking && std::fabs(car.gasPedal) < 0.01f) {
            // Rolling friction of a free wheel (0x6D7648): bikes and BMXs by their own rule.
            const float mass = car.handling.mass;
            if (car.kind == VehicleKind::Bmx) {
                if (fwd > -0.05f && fwd < 0.05f) {
                    brake = kFrictionDefault * 0.5f / (mass + 200.0f);
                }
            } else if (car.kind == VehicleKind::Bike) {
                brake = kFrictionDefault * std::bit_cast<float>(0x3F19999Au) / (mass + 200.0f); // 0.6
            } else {
                brake = kFrictionDefault / mass;
                if (mass < 500.0f || car.modelId == 0x1B9) {
                    brake = brake * 0.2f;
                }
            }
        }
        if (brake <= adhesion) {
            if (fwd > 0.0f) {
                if (fwd > brake) {
                    fwd = brake;
                }
            } else if (fwd < -brake) {
                fwd = -brake;
            }
        } else if (std::fabs(fwdSpeed) > 0.005f) {
            state = 3;
        }
    }
    const float adhesionSquared = adhesion * adhesion;
    const float slip = right * right + fwd * fwd;
    if (slip > adhesionSquared) {
        if (state != 3) {
            state = driving && fwdSpeed < 0.1f ? 1u : 2u;
        }
        const float loss = skidding ? 1.0f : car.handling.tractionLoss;
        const float scale = loss / std::sqrt(slip) * adhesion;
        fwd = fwd * scale;
        right = right * scale;
        if (destabTraction < 1.0f) {
            right = right * destabTraction;
        }
    } else if (destabTraction < 1.0f) {
        if (!skidding) {
            destabTraction = destabTraction * car.handling.tractionLoss;
        }
        if (!(adhesionSquared * destabTraction * destabTraction >= slip)) {
            right = right * (adhesion * destabTraction / std::sqrt(slip));
        }
    }
    if (fwd == 0.0f && right == 0.0f) {
        return;
    }
    const Vector3 f{fwd * wheelFwd.x, fwd * wheelFwd.y, fwd * wheelFwd.z};
    const Vector3 r{right * wheelRight.x, right * wheelRight.y, right * wheelRight.z};
    const Vector3 total{r.x + f.x, r.y + f.y, r.z + f.z};
    Vector3 dir = total;
    Normalise(dir);
    const float length = std::sqrt((total.z * total.z + total.y * total.y) + total.x * total.x);
    const Vector3 arm = CrossProduct(contactPoint, dir);
    const float massSpeed = car.mass * length;
    const float turnImpulse = 1.0f / (SquaredXYZ(arm) / car.turnMass + 1.0f / car.mass) * length;
    const Vector3 turn{dir.x * turnImpulse, dir.y * turnImpulse, dir.z * turnImpulse};
    ApplyMoveForce(car, {dir.x * massSpeed, dir.y * massSpeed, dir.z * massSpeed});
    const Matrix& m = car.matrix;
    const float turnRight = (turn.z * m.right.z + turn.y * m.right.y) + turn.x * m.right.x;
    // 0x6D79F8: the contact point split into its part along the bike's right axis and the rest.
    const Vector3& p = contactPoint;
    const float pointRight = (m.right.y * p.y + m.right.z * p.z) + p.x * m.right.x;
    const float pointForward = (m.forward.y * p.y + m.forward.z * p.z) + p.x * m.forward.x;
    // 0x6D79DD: the rear wheel adds no sideways torque while braking or reversing.
    if (wheelId != 1 || (!braking && !reversing)) {
        const Vector3 point{p.x - pointRight * m.right.x, p.y - pointRight * m.right.y, p.z - pointRight * m.right.z};
        const Vector3 force{(turn.x - turnRight * m.right.x) * 2.0f, (turn.y - turnRight * m.right.y) * 2.0f,
                            (turn.z - turnRight * m.right.z) * 2.0f};
        ApplyTurnForce(car, force, point);
    }
    ApplyTurnForce(car, {turnRight * m.right.x, turnRight * m.right.y, turnRight * m.right.z},
                   {pointForward * m.forward.x, pointForward * m.forward.y, pointForward * m.forward.z});
}

namespace {

// 0x6BDF0E..0x6BE137 of CBike::ProcessEntityCollision: the bike's collision (without its lines
// while skipping them or shifting) against the entity's, then the rider's own spheres
// (CTempColModels::ms_colModelPed1 at the front seat) once the rider has been in for two frames
// (m_nTestPedCollision). The bike's line hits go to wheelColPoint / wheelsSuspensionCompression.
int BikeColModels(Context& c, const Matrix& otherMatrix, ColModel& other, std::array<ColPoint, 32>& points,
                  bool lines) {
    auto& bike = c.car;
    auto& world = c.world;
    ColModel& col = lines ? bike.collision : bike.collisionWithoutLines;
    int count = ProcessColModels(bike.matrix, col, otherMatrix, other, points, bike.wheelColPoint.data(),
                                 bike.wheelsSuspensionCompression.data(), false);
    if (bike.bike.testPedCollision != 0 && bike.bike.hasRider) {
        Matrix seat = bike.matrix;
        const Vector3 offset = Multiply3x3(bike.matrix, bike.bike.frontSeat);
        seat.position = {seat.position.x + offset.x, seat.position.y + offset.y, seat.position.z + offset.z};
        std::array<ColPoint, 32>& rider = world.riderColPoints;
        const int hits = ProcessColModels(seat, world.riderCollision, otherMatrix, other, rider, nullptr, nullptr,
                                          false);
        if (hits > 0) {
            if (bike.bike.testPedCollision == 1) {
                bike.bike.testPedCollision = 0;
            } else {
                for (int i = 0; i < hits && count < 31; ++i) {
                    if (rider[static_cast<std::size_t>(i)].pieceA > 0) {
                        points[static_cast<std::size_t>(count++)] = rider[static_cast<std::size_t>(i)];
                    }
                }
            }
        }
    }
    return count;
}

bool BikeLines(const VehiclePhysicsState& bike) {
    return (bike.physicalFlags & (VehiclePhysicalFlag::kSkipLineCol | VehiclePhysicalFlag::kProcessingShift)) == 0;
}

}  // namespace

// CBike::ProcessEntityCollision (0x6BDEA0) against another vehicle (entity type 2): the lines
// may rest on it, a wheel on it takes its lighting (0x6BE1F4); m_apWheelCollisionEntity and
// m_avTouchPointsLocalSpace (0x6BE19A..0x6BE1D9) are not ported. The vehicle is no wall and
// the collision records are the caller's (both record the other, 0x6BE24A..0x6BE25E).
int BikeProcessVehicleCollision(Context& c, VehiclePhysicsState& other, std::array<ColPoint, 32>& points,
                                int& wheels) {
    auto& bike = c.car;
    if (bike.status != kStatusSimple) {
        bike.vehicleFlags |= VehicleFlag::kVehicleColProcessed;
    }
    const std::array<float, 4> original = bike.wheelsSuspensionCompression;
    const bool lines = BikeLines(bike);
    const int count = BikeColModels(c, other.matrix, other.collision, points, lines);
    wheels = 0;
    if (lines) {
        for (int i = 0; i < 4; ++i) {
            const auto w = static_cast<std::size_t>(i);
            if (!(bike.wheelsSuspensionCompression[w] < 1.0f) || !(bike.wheelsSuspensionCompression[w] < original[w])) {
                continue;
            }
            ++wheels;
            bike.collisionLighting[w] = other.collisionLighting[w];
            ++c.world.unportedPaths;  // m_apWheelCollisionEntity, m_avTouchPointsLocalSpace
            bike.contactSurface = bike.wheelColPoint[w].surfaceB;
        }
    }
    return count;
}

// CBike::ProcessEntityCollision (0x6BDEA0) against a building or an object.
int BikeProcessEntityCollision(Context& c, std::int32_t building, std::array<ColPoint, 32>& points) {
    auto& bike = c.car;
    auto& world = c.world;
    auto& collision = world.World();
    if (bike.status != kStatusSimple) {
        bike.vehicleFlags |= VehicleFlag::kVehicleColProcessed;
    }
    const std::array<float, 4> original = bike.wheelsSuspensionCompression;
    const bool lines = BikeLines(bike);
    const auto& entity = collision.BuildingAt(building);
    ColModel& other = collision.Model(entity.model);
    const bool isBuilding = collision.KindAt(building) != CollisionWorld::EntityKind::Object;
    int count = BikeColModels(c, entity.matrix, other, points, lines);
    int wheels = 0;
    if (lines) {
        for (int i = 0; i < 4; ++i) {
            const auto w = static_cast<std::size_t>(i);
            if (!(bike.wheelsSuspensionCompression[w] < 1.0f) || !(bike.wheelsSuspensionCompression[w] < original[w])) {
                continue;
            }
            ++wheels;
            bike.collisionLighting[w] = bike.wheelColPoint[w].lightingB;
            if (!isBuilding) {
                // 0x6BE1DC: m_aGroundPhysicalPtrs / m_aGroundOffsets of an object are not ported.
                ++world.unportedPaths;
            }
            bike.contactSurface = bike.wheelColPoint[w].surfaceB;
            if (isBuilding) {
                bike.entityWeAreOn = building;
            }
        }
    }
    if (count <= 0 && wheels <= 0) {
        return count;
    }
    AddCollisionRecord(c, building);
    bool wall = isBuilding;
    if (!isBuilding && world.objects) {
        objphys::Body object = objphys::ObjectBody(*world.objects, building);
        objphys::AddCollisionRecord(*world.objects, object, kVehiclePhysicsVehicle);
        wall = object.Has(PedPhysicalFlag::kDisableCollisionForce);
    }
    if (count > 0 && wall) {
        bike.entityFlags |= VehicleEntityFlag::kHasHitWall;
    }
    return count;
}

// CBike::DoSoftGroundResistance (0x6B6D40): sand drags the speed across the up axis (and,
// with the gas over 0.3, along it); without sand a rail track drags it.
void BikeDoSoftGroundResistance(Context& c, std::uint32_t& extraFlags) {
    auto& bike = c.car;
    const auto touching = [&](int i, auto test) {
        const auto w = static_cast<std::size_t>(i);
        return bike.wheelsSuspensionCompression[w] < 1.0f && test(bike.wheelColPoint[w].surfaceB);
    };
    const auto sand = [&](std::uint8_t s) { return Group(c, s) == kAdhesionSand; };
    const Matrix& m = bike.matrix;
    const Vector3& v = bike.moveSpeed;
    if (touching(0, sand) || touching(1, sand) || touching(2, sand) || touching(3, sand)) {
        const float up = (v.z * m.up.z + v.y * m.up.y) + v.x * m.up.x;
        float hx = v.x - up * m.up.x;
        float hy = v.y - up * m.up.y;
        float hz = v.z - up * m.up.z;
        if (bike.gasPedal > 0.3f) {
            const float squared = (hz * hz + hy * hy) + hx * hx;
            if (!(0.3f * 0.3f <= squared)) {
                extraFlags += 4;
            }
            const float along = (hz * m.forward.z + hy * m.forward.y) + hx * m.forward.x;
            hx = hx - along * m.forward.x;
            hy = hy - along * m.forward.y;
            hz = hz - along * m.forward.z;
        }
        const float k = -(c.ts() * bike.mass * 0.02f);
        ApplyMoveForce(bike, {k * hx, hy * k, hz * k});
        return;
    }
    const auto rail = [](std::uint8_t s) { return s == kSurfaceRailTrack; };
    if (touching(0, rail) || touching(1, rail) || touching(2, rail) || touching(3, rail)) {
        const float up = (v.z * m.up.z + v.y * m.up.y) + v.x * m.up.x;
        const Vector3 h{v.x - up * m.up.x, v.y - up * m.up.y, v.z - up * m.up.z};
        const float k = -(c.ts() * bike.mass * std::bit_cast<float>(0x3B449BA6u)); // 0.003
        ApplyMoveForce(bike, {h.x * k, h.y * k, h.z * k});
    }
}

// CBike::DoBurstAndSoftGroundRatios (0x6B6950): a missing wheel lifts its lines, a wheel on a
// rail track bumps over the sleepers, and sand lets the lines sink.
void BikeDoBurstAndSoftGroundRatios(Context& c) {
    auto& bike = c.car;
    auto& ratio = bike.wheelsSuspensionCompression;
    const Matrix& m = bike.matrix;
    const float speed = std::fabs((bike.moveSpeed.z * m.forward.z + bike.moveSpeed.y * m.forward.y) +
                                  bike.moveSpeed.x * m.forward.x);
    std::array<bool, 4> open{true, true, true, true};
    for (int wheel = 0; wheel < 2; ++wheel) {
        const int a = wheel * 2;
        const int b = a + 1;
        const auto wa = static_cast<std::size_t>(a);
        const auto wb = static_cast<std::size_t>(b);
        const auto ww = static_cast<std::size_t>(wheel);
        const std::uint8_t status = bike.wheelStatus[ww];
        if (status == 2) {
            ratio[wa] = 1.0f;
            ratio[wb] = 1.0f;
        } else if (status == 1) {
            // A burst tyre bounces with rand (0x6B69F3): no damage model here.
            ++c.world.unportedPaths;
        } else if ((ratio[wa] < 1.0f && bike.wheelColPoint[wa].surfaceB == kSurfaceRailTrack) ||
                   (ratio[wb] < 1.0f && bike.wheelColPoint[wb].surfaceB == kSurfaceRailTrack)) {
            const float size = wheel == 0 ? bike.wheelSizeFront : bike.wheelSizeRear;
            float spacing = 1.5f / (size * 0.5f);
            if (speed > 0.3f) {
                spacing = spacing * (speed / 0.3f);
            }
            const float inverse = 1.0f / spacing;
            const float before = inverse * bike.wheelRotation[ww];
            const float fracBefore = before - static_cast<float>(std::floor(static_cast<double>(before)));
            const float after = (c.ts() * bike.wheelSpeed[ww] + bike.wheelRotation[ww]) * inverse;
            const float fracAfter = after - static_cast<float>(std::floor(static_cast<double>(after)));
            const float spin = bike.wheelSpeed[ww];
            const bool bump = (spin > 0.0f && fracAfter < fracBefore) || (spin < 0.0f && fracAfter > fracBefore);
            if (bump) {
                const float drop = (bike.suspensionLineLength[wa] - bike.suspensionSpringLength[wa]) /
                    bike.suspensionLineLength[wa] * 0.3f;
                const float first = ratio[wa] - drop;
                ratio[wa] = first > 0.2f ? first : 0.2f;
                const float second = ratio[wb] - drop;
                ratio[wb] = second > 0.2f ? second : 0.2f;
            }
        } else {
            continue;
        }
        open[wa] = false;
        open[wb] = false;
    }
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        if (!open[w] || !(ratio[w] < 1.0f) || Group(c, bike.wheelColPoint[w].surfaceB) != kAdhesionSand ||
            bike.modelId == 0x1B0) {
            continue;
        }
        float k = 0.25f;
        if ((bike.handlingFlags & kHandlingOffroad2) != 0) {
            k = 0.1f;
        } else if ((bike.handlingFlags & kHandlingOffroad) != 0) {
            k = 0.15f;
        }
        float soft = (1.0f - speed / 0.3f * 0.7f) - c.world.wetRoads * 0.7f;
        if (!(0.4f <= soft)) {
            soft = 0.4f;
        }
        const float sink = (bike.suspensionLineLength[w] - bike.suspensionSpringLength[w]) / bike.suspensionLineLength[w];
        const float r = k * (sink * soft) + ratio[w];
        ratio[w] = r > 1.0f ? 1.0f : r;
    }
}

// The physics part of CBike::PreRender (0x6BD090): DoBurstAndSoftGroundRatios, the wheel
// heights (0x6BD0E2) and the rotation of the wheels on the ground (0x6BD674).
void BikePreRender(Context& c) {
    auto& bike = c.car;
    const ColModel& col = bike.collision;
    if ((bike.vehicleFlags & VehicleFlag::kVehicleColProcessed) != 0) {
        BikeDoBurstAndSoftGroundRatios(c);
        const auto height = [&](int line, int wheel) {
            const auto l = static_cast<std::size_t>(line);
            const auto w = static_cast<std::size_t>(wheel);
            const float rest = 1.0f - bike.suspensionSpringLength[l] / bike.suspensionLineLength[l];
            const float a = bike.wheelsSuspensionCompression[l];
            const float b = bike.wheelsSuspensionCompression[l + 1];
            const float r = b < a ? b : a;
            const float q = (r - rest) / (1.0f - rest);
            float z = col.lines[l].start.z;
            if (q > 0.0f) {
                z = z - q * bike.suspensionSpringLength[l];
            }
            bike.wheelPosition[w] = (z - bike.wheelPosition[w]) * 0.75f + bike.wheelPosition[w];
        };
        height(0, 0);
        height(2, 1);
    }
    float sine = 0.0f;
    float cosine = 0.0f;
    Steer(bike.steerAngle, sine, cosine);
    const Vector3 frontFwd = Multiply3x3(bike.matrix, {-sine, cosine, 0.0f});
    const Vector3 rearFwd = bike.matrix.forward;
    const auto& prev = bike.wheelsSuspensionCompressionPrev;
    if (bike.wheelCounts[0] > 0.0f || bike.wheelCounts[1] > 0.0f) {
        const float r = prev[0] < prev[1] ? prev[0] : prev[1];
        const Vector3 point{0.0f, (col.lines[1].start.y + col.lines[0].start.y) * 0.5f,
                            (col.lines[0].start.z - r * bike.suspensionSpringLength[0]) - bike.wheelSizeFront * 0.5f};
        const Vector3 speed = GetSpeed(bike, point);
        // The front wheel turns as a normal wheel whatever its state (0x6BD7CC).
        const float spin = ProcessWheelRotation(0, frontFwd, speed, bike.wheelSizeFront * 0.5f);
        bike.wheelSpeed[0] = spin;
        bike.wheelRotation[0] = spin * c.ts() + bike.wheelRotation[0];
    }
    if (bike.wheelCounts[2] > 0.0f || bike.wheelCounts[3] > 0.0f) {
        const float r = prev[2] < prev[3] ? prev[2] : prev[3];
        // 0x6BD868: the rear contact height takes the front wheel's size.
        const Vector3 point{0.0f, (col.lines[3].start.y + col.lines[2].start.y) * 0.5f,
                            (col.lines[2].start.z - r * bike.suspensionSpringLength[2]) - bike.wheelSizeFront * 0.5f};
        const Vector3 speed = GetSpeed(bike, point);
        const float spin = ProcessWheelRotation(bike.wheelStates[1], rearFwd, speed, bike.wheelSizeRear * 0.5f);
        bike.wheelSpeed[1] = spin;
        bike.wheelRotation[1] = spin * c.ts() + bike.wheelRotation[1];
    }
}

}

namespace sa {

using namespace vehphys;

VehiclePhysicsState MakeBike(const BikeModelSetup& model, const VehicleHandling& handling,
                             const BikeHandling& bikeHandling, const Vector3& position, float heading) {
    VehiclePhysicsState bike;
    bike.kind = model.bmx ? VehicleKind::Bmx : VehicleKind::Bike;
    bike.modelId = model.modelId;
    bike.handling = handling;
    bike.bike.handling = bikeHandling;
    bike.bike.animGroup = model.animGroup;
    bike.bike.frontSeat = model.frontSeat;
    bike.collision = model.collision;
    bike.wheelSizeFront = model.wheelSizeFront;
    bike.wheelSizeRear = model.wheelSizeRear;
    SetRotateZOnly(bike.matrix, heading);
    bike.matrix.position = position;
    bike.handlingFlags = handling.handlingFlags;
    bike.brakeCount = 20.0f;
    bike.bike.steerAngleTan = static_cast<float>(
        std::tan(static_cast<double>(model.bikeSteerAngle * std::bit_cast<float>(0x3C8EFA35u))));
    bike.mass = handling.mass;
    bike.turnMass = handling.turnMass;
    bike.centreOfMass = {handling.centreOfMass.x, handling.centreOfMass.y, 0.1f};
    bike.airResistance = handling.dragMultiplier > 0.01f ? handling.dragMultiplier / 1000.0f * 0.5f
                                                         : handling.dragMultiplier;
    bike.elasticity = 0.05f;
    bike.buoyancyConstant = handling.buoyancyConstant;
    bike.tireTemperature = 1.0f;
    bike.wheelsSuspensionCompression = {1.0f, 1.0f, 1.0f, 1.0f};
    bike.wheelsSuspensionCompressionPrev = {1.0f, 1.0f, 1.0f, 1.0f};
    bike.bike.extraTractionMultiplier = 1.0f;
    // CBike::CBike clears bIsVan, bIsBus, bIsBig and bLowVehicle (0x6BF7A0).
    bike.vehicleFlags &= ~0xF00u;
    SetupSuspensionLines(bike, model);
    if (model.bmx) {
        // CBmx::CBmx (0x6BF820): the wheel base from the wheel frames.
        bike.bike.midWheelDistanceY = model.wheelFront.y - model.wheelRear.y;
        bike.bike.midWheelFractionY = model.wheelFront.y / bike.bike.midWheelDistanceY;
    }
    bike.collisionWithoutLines = bike.collision;
    bike.collisionWithoutLines.lines.clear();
    return bike;
}

}
