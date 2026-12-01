#include "Train.h"

#include <algorithm>
#include <bit>
#include <cmath>

// CTrain::ProcessControl, CreateMissionTrain and DoTrainGenerationAndRemoval from gta_sa.exe
// 1.0 US. Each float operation is one x87 operation at 24-bit precision in the executable's
// order; fpatan and the CRT pow stay binary64 until the operation that consumes them.
namespace sa {
namespace {

constexpr float kThird = std::bit_cast<float>(0x3EAAAAABu);     // 0x859040
constexpr float kEighth = 0.125f;                               // 0x858C48
constexpr float kPi = std::bit_cast<float>(0x40490FDBu);        // 0x858CB8
constexpr float kTwoPi = std::bit_cast<float>(0x40C90FDBu);     // 0x858CBC
constexpr float kGasRate = std::bit_cast<float>(0x3B03126Fu);   // 0x858F44, 0.002
constexpr float kBrakeRate = std::bit_cast<float>(0x3BC49BA6u); // 0x859CDC, 0.006
constexpr float kCruiseScale = std::bit_cast<float>(0x3CA3D70Au); // 0x858B38, 0.02
constexpr float kFifteenth = std::bit_cast<float>(0x3D888889u); // 0x863E0C
constexpr double kEngineDrag = std::bit_cast<double>(0x3FEFFDF3C0000000ull);  // 0x872508, 0.99975
constexpr double kLooseDrag = std::bit_cast<double>(0x3FEFAE1480000000ull);   // 0x872500, 0.99

const TrainNode kNoNode{};

// A node by the index the executable computes; it reads past the array where this returns
// an empty node (see the derailment test and the node walk).
const TrainNode& NodeAt(const std::vector<TrainNode>& nodes, std::int32_t index) {
    return index >= 0 && static_cast<std::size_t>(index) < nodes.size() ? nodes[static_cast<std::size_t>(index)]
                                                                         : kNoNode;
}

float NodeDistance(const TrainNode& n) { return static_cast<float>(n.distance) * kThird; }
Vector3 NodePosition(const TrainNode& n) {
    return {static_cast<float>(n.x) * kEighth, static_cast<float>(n.y) * kEighth, static_cast<float>(n.z) * kEighth};
}

// fmul of the CRT pow's binary64 result by a float at precision control 24: the exact product
// rounded once (round to odd in binary64 first).
float MulPow(double factor, float value) {
    const double v = static_cast<double>(value);
    double product = factor * v;
    const double error = std::fma(factor, v, -product);
    if (error != 0.0 && (std::bit_cast<std::uint64_t>(product) & 1u) == 0) {
        product = std::nextafter(product, error > 0.0 ? HUGE_VAL : -HUGE_VAL);
    }
    return static_cast<float>(product);
}

// CVector::Normalise (0x59C910).
void Normalise(Vector3& v) {
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(squared <= 0.f)) {
        const float reciprocal = 1.f / std::sqrt(squared);
        v = {reciprocal * v.x, reciprocal * v.y, reciprocal * v.z};
    } else {
        v.x = 1.f;
    }
}

// CrossProduct (0x59C730).
Vector3 Cross(const Vector3& a, const Vector3& b) {
    return {b.z * a.y - a.z * b.y, a.z * b.x - b.z * a.x, a.x * b.y - b.x * a.y};
}

// tColLighting::GetCurrentLighting (0x59F0C0).
float CurrentLighting(std::uint8_t lighting, float scale, float dn) {
    const float day = (static_cast<float>(lighting & 0xF) * scale) * kFifteenth;
    const float night = (static_cast<float>(lighting >> 4) * scale) * kFifteenth;
    return day * (1.f - dn) + night * dn;
}

float Clamp(float value, float low, float high) {
    if (!(value > low)) {
        value = low;
    }
    if (!(value < high)) {
        value = high;
    }
    return value;
}

// CPlaceable::GetHeading with a matrix: fpatan(-forward.x, forward.y), unrounded.
double Heading(const Matrix& m) {
    return std::atan2(static_cast<double>(-m.forward.x), static_cast<double>(m.forward.y));
}

float Abs(float value) { return value < 0.f ? -value : value; }

}

const std::array<std::array<std::int32_t, 16>, 16> Trains::kTrainTypes = {{
    {537, 569, 569, 569, 569}, {538, 570, 570}, {538, 570, 570},      {537, 569, 569, 569},
    {538, 570, 570},           {538, 570, 570, 570}, {537, 569, 569}, {538, 570, 570},
    {449, 449},                {449},           {537, 569},           {538, 570, 570},
    {538, 569, 569, 569, 537}, {537, 569, 569, 569, 569, 569}, {449}, {538},
}};

void Trains::SetTrainSpeed(Train& train, float speed) {
    train.speed = speed * kCruiseScale;
    if (!(train.flags & train_flags::kClockwise)) {
        train.speed = -train.speed;
    }
}

void Trains::SetTrainCruiseSpeed(Train& train, float speed) {
    train.cruiseSpeed = static_cast<std::uint8_t>(static_cast<std::int32_t>(speed));
}

Train* Trains::FindCaboose(Train* train) {
    while (train->next) {
        train = train->next;
    }
    return train;
}

Train* Trains::FindEngine(Train* train) {
    while (train->prev) {
        train = train->prev;
    }
    return train;
}

Train* Trains::FindCarriage(Train* train, std::uint8_t carriage) {
    for (std::uint8_t i = 0; i < carriage; ++i) {
        train = train->next;
        if (!train) {
            return nullptr;
        }
    }
    return train;
}

std::uint32_t Trains::FindNumCarriagesPulled(const Train& train) {
    std::uint32_t count = 0;
    for (const Train* c = train.next; c; c = c->next) {
        ++count;
    }
    return count;
}

void Trains::ProcessControl(Train& train, TrainWorld& world) {
    using namespace train_flags;
    train.warnedPeds = false;
    train.shake = false;
    train.derailedThisStep = false;
    TrainTrack& track = tracks[train.trackId];
    auto& nodes = track.nodes;
    // Off the rails the executable runs CPhysical's free-body physics and buoyancy (0x6F9A31),
    // which is not ported: the carriage stays where it left the track. An empty track would
    // crash the executable.
    if ((train.flags2 & kNotOnARailRoad) || nodes.empty()) {
        return;
    }
    const Vector3 oldPosition = train.matrix.position;
    const float oldHeading = static_cast<float>(Heading(train.matrix));
    const float total = track.totalLength;
    const std::int32_t count = static_cast<std::int16_t>(nodes.size());
    const float step = world.timeStep;
    const std::uint8_t flags = train.flags;

    if (flags & kFrontCarriage) {
        std::uint32_t pulled = FindNumCarriagesPulled(train);
        if (!(train.flags & kClockwise)) {
            train.speed = -train.speed;
        }
        if (train.status == 0) {
            if (Abs(train.speed) < std::bit_cast<float>(0x3A83126Fu)) {
                train.brake = 0.f;
                train.gas = static_cast<float>(static_cast<std::int32_t>(world.accelerate) - world.brake);
            } else if (train.speed > 0.f) {
                train.brake = static_cast<float>(world.brake);
                train.gas = static_cast<float>(world.accelerate);
            } else {
                train.gas = static_cast<float>(-static_cast<std::int32_t>(world.brake));
                train.brake = static_cast<float>(world.accelerate);
            }
        } else {
            const float cruise = static_cast<float>(train.cruiseSpeed);
            float target = cruise;
            const std::uint32_t wait = (train.flags2 & kStreakModel) ? 20000u : 10000u;
            const std::uint32_t elapsed = world.timeMs - train.timeStoppedAtStation;
            if (elapsed < wait) {
                target = 0.f;
                if (!(flags & kStoppedAtStation)) {
                    for (Train* c = &train; c; c = c->next) {
                        c->flags |= kStoppedAtStation | kPassengersCanEnterAndLeave;
                        c->passengerState = 0;
                    }
                }
            } else if (elapsed < wait + 8000u) {
                target = 0.f;
                if (flags & kStoppedAtStation) {
                    for (Train* c = &train; c; c = c->next) {
                        c->flags &= static_cast<std::uint8_t>(~kPassengersCanEnterAndLeave);
                        c->passengerState = 4;
                    }
                }
            } else if (elapsed < wait + 12000u) {
                if (flags & kStoppedAtStation) {
                    for (Train* c = &train; c; c = c->next) {
                        c->flags &= static_cast<std::uint8_t>(~kStoppedAtStation);
                        c->passengerState = 4;
                    }
                }
            } else if (flags & kStopsAtStations) {
                float limit = 0.f;
                if (FindMaximumSpeedToStopAtStations(train, limit)) {
                    target = 0.f;
                    train.timeStoppedAtStation = world.timeMs;
                } else if (!(cruise < limit)) {
                    target = limit;
                }
            }
            const float wanted = target * kCruiseScale - train.speed;
            if (wanted > 0.f) {
                float gas = wanted * 30.f;
                if (!(gas < 1.f)) {
                    gas = 1.f;
                }
                train.brake = 0.f;
                train.gas = gas * 255.f;
            } else {
                float brake = wanted * -30.f;
                train.gas = 0.f;
                if (!(brake < 1.f)) {
                    brake = 1.f;
                }
                train.brake = brake * 255.f;
            }
        }
        if (train.flags2 & kForceSlowDown) {
            Vector3 toCrossing{};
            if (CalcDistanceToForbiddenTrainCrossing(train.matrix.position, train.moveSpeed, true, toCrossing,
                                                     world.cityUnlocked) < 230.f) {
                const Vector3& f = train.matrix.forward;
                const float towards = (toCrossing.z * f.z + toCrossing.y * f.y) + toCrossing.x * f.x;
                if (towards > 0.f) {
                    train.gas = 0.f < train.gas ? 0.f : train.gas;
                } else {
                    train.gas = 0.f > train.gas ? 0.f : train.gas;
                }
                if (CalcDistanceToForbiddenTrainCrossing(train.matrix.position, train.moveSpeed, false, toCrossing,
                                                         world.cityUnlocked) < 230.f) {
                    train.brake = 512.f;
                }
            }
        }
        pulled += 3;
        const float weight = static_cast<float>(static_cast<std::int32_t>(pulled));
        const float driven = (((train.gas * 0.00390625f) * step) * kGasRate) / weight + train.speed;
        train.speed = driven;
        if (!(train.brake == 0.f)) {
            const float magnitude = Abs(driven);
            const float braking = (((train.brake * 0.00390625f) * step) * kBrakeRate) / weight;
            if (magnitude < braking) {
                train.speed = 0.f;
            } else if (driven < 0.f) {
                train.speed = driven + braking;
            } else {
                train.speed = driven - braking;
            }
        }
        train.speed = MulPow(std::pow(kEngineDrag, static_cast<double>(step)), train.speed);
        if (!(train.flags & kClockwise)) {
            train.speed = -train.speed;
        }
        train.railDistance = step * train.speed + train.railDistance;

        if (train.status == 0) {
            if (Abs(train.speed) > 1.f * std::bit_cast<float>(0x3F733333u)) {
                train.shake = true; // CPad::StartShake(300, 70) and CCamera::CamShake(0.1)
            }
            if (Abs(train.speed) > 1.f) {
                // The node before the first is taken as index count, one past the array.
                const std::int32_t at = train.nodeIndex;
                std::int32_t before = at - 1;
                if (before < 0) {
                    before = count;
                }
                std::int32_t earlier = before - 1;
                if (earlier < 0) {
                    earlier = count;
                }
                const Vector3 a = NodePosition(NodeAt(nodes, at));
                const Vector3 b = NodePosition(NodeAt(nodes, before));
                const Vector3 c = NodePosition(NodeAt(nodes, earlier));
                Vector3 ahead{a.x - b.x, a.y - b.y, a.z - b.z};
                Vector3 behind{b.x - c.x, b.y - c.y, b.z - c.z};
                Normalise(ahead);
                Normalise(behind);
                const float straight = (behind.z * ahead.z + behind.x * ahead.x) + behind.y * ahead.y;
                if (straight < std::bit_cast<float>(0x3F7EF9DBu)) {
                    bool inTunnel = false;
                    for (Train* carriage = &train; carriage && !inTunnel; carriage = carriage->next) {
                        std::uint8_t lighting = 0;
                        const Vector3& p = carriage->matrix.position;
                        inTunnel = world.verticalLine && world.verticalLine(p, p.z + 100.f, lighting);
                    }
                    if (!inTunnel) {
                        for (Train* carriage = &train; carriage; carriage = carriage->next) {
                            carriage->physicalFlags &= 0xFFFDFFFBu;
                            carriage->flags2 |= kNotOnARailRoad;
                        }
                        train.derailedThisStep = true;
                    }
                }
            }
        }
    } else {
        float distance;
        if (train.prev) {
            train.speed = train.prev->speed;
            distance = train.prev->railDistance + train.length;
        } else {
            train.speed = MulPow(std::pow(kLooseDrag, static_cast<double>(step)), train.speed);
            distance = train.speed * step + train.railDistance;
        }
        train.railDistance = distance;
        if ((flags & kInitialised) && (flags & kStoppedAtStation) && train.modelId == kModelStreakCarriage &&
            !(flags & kMissionTrain)) {
            // The passengers of a carriage standing at a station.
            const auto random = [&] { return static_cast<std::uint8_t>(((world.rand ? world.rand() : 0) & 3) + 1); };
            if (train.passengerState == 0) {
                if (world.playerVehicle == &train) {
                    train.passengerCounts &= 0xF0;
                } else {
                    train.passengerCounts = static_cast<std::uint8_t>((train.passengerCounts & 0xF0) | random());
                }
                train.passengerState = 1;
            }
            if (train.passengerState == 1) {
                if (world.removeRandomPassenger) {
                    world.removeRandomPassenger(train);
                }
                if ((train.passengerCounts & 0x0F) == 0) {
                    train.passengerState = 2;
                }
            }
            if (train.passengerState == 2) {
                if (world.playerVehicle == &train) {
                    train.passengerCounts &= 0x0F;
                } else {
                    train.passengerCounts =
                        static_cast<std::uint8_t>((random() << 4) | (train.passengerCounts & 0x0F));
                }
                train.passengerState = 3;
            }
            if (train.passengerState == 3 && (train.flags & kPassengersCanEnterAndLeave)) {
                if (world.addNearbyPedAsRandomPassenger) {
                    world.addNearbyPedAsRandomPassenger(train);
                }
                if ((train.passengerCounts & 0x0F) == (train.passengerCounts >> 4)) {
                    train.passengerState = 4;
                }
            }
        }
    }

    if (train.railDistance < 0.f) {
        float d = train.railDistance;
        do {
            d = d + total;
        } while (d < 0.f);
        train.railDistance = d;
    }
    if (train.railDistance >= total) {
        float d = train.railDistance;
        do {
            d = d - total;
        } while (d >= total);
        train.railDistance = d;
    }

    // The segment that holds the rail distance; each node passed is a clack.
    std::uint16_t node = train.nodeIndex;
    std::uint16_t nextIndex = 0;
    float current = 0.f, next = 0.f;
    const auto segment = [&](std::uint16_t at, std::uint16_t& following, float& from, float& to) {
        from = NodeDistance(NodeAt(nodes, at));
        following = static_cast<std::uint16_t>(at + 1);
        if (static_cast<std::int32_t>(following) < count) {
            to = NodeDistance(NodeAt(nodes, following));
        } else {
            to = total;
            following = 0;
        }
    };
    segment(node, nextIndex, current, next);
    while (train.railDistance < current || next < train.railDistance) {
        const std::int32_t moved = current > train.railDistance ? node - 1 : node + 1;
        node = static_cast<std::uint16_t>(moved % count);
        train.nodeIndex = node;
        ++train.clacks; // AE_TRAIN_CLACK
        segment(node, nextIndex, current, next);
    }

    const TrainNode& rearFrom = NodeAt(nodes, train.nodeIndex);
    const TrainNode& rearTo = NodeAt(nodes, nextIndex);
    const float rearStart = NodeDistance(rearFrom);
    float rearLength = NodeDistance(rearTo) - rearStart;
    if (rearLength < 0.f) {
        rearLength = rearLength + total;
    }
    const float rearT = (train.railDistance - rearStart) / rearLength;
    const float rearU = 1.f - rearT;
    const Vector3 rf = NodePosition(rearFrom), rt = NodePosition(rearTo);
    const Vector3 rear{rf.x * rearU + rt.x * rearT, rf.y * rearU + rt.y * rearT, rf.z * rearU + rt.z * rearT};

    // The second point, a carriage length further along the track.
    float frontDistance = (train.model.boundMaxY - train.model.boundMinY) + train.railDistance;
    if (frontDistance > total) {
        frontDistance = frontDistance - total;
    }
    std::uint16_t frontNode = train.nodeIndex;
    std::uint16_t frontNext = 0;
    float frontFrom = 0.f, frontTo = 0.f;
    segment(frontNode, frontNext, frontFrom, frontTo);
    while (frontDistance < frontFrom || frontDistance > frontTo) {
        frontNode = static_cast<std::uint16_t>((static_cast<std::int32_t>(frontNode) + 1) % count);
        segment(frontNode, frontNext, frontFrom, frontTo);
    }
    TrainNode outside{};
    TrainNode& frontA = frontNode < nodes.size() ? nodes[frontNode] : outside;
    TrainNode& frontB = frontNext < nodes.size() ? nodes[frontNext] : outside;
    const float frontStart = NodeDistance(frontA);
    float frontLength = NodeDistance(frontB) - frontStart;
    if (frontLength < 0.f) {
        frontLength = frontLength + total;
    }
    const float frontT = (frontDistance - frontStart) / frontLength;
    const float frontU = 1.f - frontT;
    const Vector3 fa = NodePosition(frontA), fb = NodePosition(frontB);
    const Vector3 front{fa.x * frontU + fb.x * frontT, fb.y * frontT + fa.y * frontU, fb.z * frontT + fa.z * frontU};

    Vector3& position = train.matrix.position;
    position.x = (rear.x + front.x) * 0.5f;
    position.y = (front.y + rear.y) * 0.5f;
    position.z = (front.z + rear.z) * 0.5f;
    position.z = (-train.model.boundMinZ + train.model.suspensionLowerLimit) + position.z;

    Vector3 forward{front.x - rear.x, front.y - rear.y, front.z - rear.z};
    Normalise(forward);
    if (!(train.flags & kClockwise)) {
        forward = {-forward.x, -forward.y, -forward.z};
    }
    Vector3 right = Cross(forward, Vector3{0.f, 0.f, 1.f});
    Normalise(right);
    const Vector3 up = Cross(right, forward);
    train.matrix.right = right;
    train.matrix.up = up;
    train.matrix.forward = forward;

    const float lightingA = CurrentLighting(NodeLighting(frontA, world), 0.5f, world.dnBalance);
    const float lightingB = CurrentLighting(NodeLighting(frontB, world), 0.5f, world.dnBalance);
    train.contactBrightness = (lightingB - lightingA) * frontT + lightingA;

    const float dx = position.x - oldPosition.x;
    const float dy = position.y - oldPosition.y;
    const float dz = position.z - oldPosition.z;
    const float reciprocal = 1.f / step;
    train.moveSpeed = {dx * reciprocal, reciprocal * dy, reciprocal * dz};
    float turn = static_cast<float>(Heading(train.matrix) - static_cast<double>(oldHeading));
    if (turn > kPi) {
        turn = turn - kTwoPi;
    } else if (turn < -kPi) {
        turn = turn + kTwoPi;
    }
    train.turnSpeed = {0.f, 0.f, turn / step};
    if (!(train.flags2 & kNotOnARailRoad)) {
        train.moveSpeed = {Clamp(train.moveSpeed.x, -2.f, 2.f), Clamp(train.moveSpeed.y, -2.f, 2.f),
                           Clamp(train.moveSpeed.z, -2.f, 2.f)};
        const float tenth = std::bit_cast<float>(0x3DCCCCCDu);
        train.turnSpeed = {Clamp(train.turnSpeed.x, -tenth, tenth), Clamp(train.turnSpeed.y, -tenth, tenth),
                           Clamp(train.turnSpeed.z, -tenth, tenth)};
    }
    // (A train that left the rails in this step: ApplyMoveSpeed backwards and
    // CPhysical::ProcessControl are not ported.)

    train.entityFlags = (train.entityFlags & 0xFFFFFFAFu) | 0x20u; // not stuck, not postponed, in a safe position
    const float mx = oldPosition.x - position.x;
    const float my = oldPosition.y - position.y;
    const float mz = oldPosition.z - position.z;
    train.movingSpeed = std::sqrt((mz * mz + my * my) + mx * mx);
    // Not ported: MarkSurroundingEntitiesForCollisionWithTrain (0x6F6640) ahead of the first
    // and last carriages and CCarCtrl::ScanForPedDanger (0x42CE40).
}

Train* Trains::NewTrain(std::int32_t modelId, TrainWorld& world) {
    using namespace train_flags;
    auto owned = std::make_unique<Train>();
    Train* train = owned.get();
    pool.push_back(std::move(owned));
    train->modelId = modelId;
    if (world.modelInfo) {
        train->model = world.modelInfo(modelId);
    }
    train->flags = kInitialised | kStopsAtStations;
    train->flags2 = kForceSlowDown;
    train->passengerState = 0;
    const auto random = [&] { return world.rand ? world.rand() : 0; };
    train->passengerCounts = static_cast<std::uint8_t>(random() & 3);
    train->passengerCounts =
        static_cast<std::uint8_t>((((random() & 3) + 1) << 4) | (train->passengerCounts & 0x0F));
    train->physicalFlags = (0x20000u & ~0x8u) | 0x4u;
    train->entityFlags = 0x80000001u;
    train->timeCreated = world.timeMs;
    train->status = 6;
    return train;
}

void Trains::CreateMissionTrain(const Vector3& position, bool clockwise, std::uint32_t trainType, Train** first,
                                Train** last, std::int32_t nodeIndex, std::int32_t trackId, bool missionTrain,
                                TrainWorld& world) {
    using namespace train_flags;
    if (nodeIndex < 0) {
        nodeIndex = FindClosestTrackNode(position, trackId);
    }
    const auto& nodes = tracks[static_cast<std::size_t>(trackId)].nodes;
    float railDistance = NodeDistance(NodeAt(nodes, nodeIndex));
    Train* previous = nullptr;
    Train* engine = nullptr;
    std::vector<Train*> made;
    for (const std::int32_t modelId : kTrainTypes[trainType & 15]) {
        if (modelId == 0) {
            break;
        }
        Train* train = NewTrain(modelId, world);
        train->matrix = Matrix{}; // CMatrix::SetRotate(0, 0, 0)
        train->status = 4;
        train->nodeIndex = static_cast<std::uint16_t>(nodeIndex);
        train->locked = true;
        train->flags = static_cast<std::uint8_t>((train->flags & ~(kMissionTrain | kClockwise)) |
                                                 (missionTrain ? kMissionTrain : 0) | (clockwise ? kClockwise : 0));
        train->railDistance = railDistance;
        train->trackId = static_cast<std::uint8_t>(trackId);
        if (missionTrain) {
            train->flags &= static_cast<std::uint8_t>(~kStopsAtStations);
        }
        if (!previous) {
            if (missionTrain) {
                train->matrix.position = position;
                FindPositionOnTrackFromCoors(*train, world);
            }
            train->length = 0.f;
        } else if (clockwise) {
            const float length = train->model.boundMaxY - train->model.boundMinY;
            train->length = -length;
            railDistance = railDistance - length;
        } else {
            const float length = previous->model.boundMaxY - previous->model.boundMinY;
            train->length = length;
            railDistance = length + railDistance;
        }
        made.push_back(train);
        if (!previous) {
            train->flags |= kFrontCarriage;
            engine = train;
        } else {
            train->flags &= static_cast<std::uint8_t>(~kFrontCarriage);
            train->flag42A2 = true;
            previous->flags &= static_cast<std::uint8_t>(~kLastCarriage);
        }
        train->flags |= kLastCarriage;
        if (last) {
            *last = train;
        }
        train->prev = previous;
        train->next = nullptr;
        if (previous) {
            previous->next = train;
        }
        ProcessControl(*train, world);
        previous = train;
    }
    if (first) {
        *first = engine;
    }
    if (!engine) {
        return; // the executable dereferences the missing first carriage
    }
    // CWorld::Remove and Add, last carriage first.
    for (auto it = made.rbegin(); it != made.rend(); ++it) {
        if (world.created) {
            world.created(**it);
        }
    }
    // Not ported: the driver of a train that is not a tram (CPopulation::AddPedInCar).
    bool streak = false;
    for (Train* c = engine; c && !streak; c = c->next) {
        streak = c->modelId == kModelStreak;
    }
    for (Train* c = engine; c; c = c->next) {
        c->flags2 = static_cast<std::uint8_t>((c->flags2 & ~kStreakModel) | (streak ? kStreakModel : 0));
    }
}

void Trains::Delete(Train* train, TrainWorld& world) {
    if (world.removing) {
        world.removing(*train);
    }
    // The entity references of the neighbours are cleared with the carriage.
    for (auto& other : pool) {
        if (other->prev == train) {
            other->prev = nullptr;
        }
        if (other->next == train) {
            other->next = nullptr;
        }
    }
    pool.erase(std::find_if(pool.begin(), pool.end(), [&](const auto& p) { return p.get() == train; }));
}

void Trains::RemoveOneMissionTrain(Train* train, TrainWorld& world) {
    while (train) {
        Train* next = train->next;
        Delete(train, world);
        train = next;
    }
}

void Trains::ReleaseOneMissionTrain(Train* train) {
    for (; train; train = train->next) {
        train->flags &= static_cast<std::uint8_t>(~train_flags::kMissionTrain);
    }
}

void Trains::RemoveMissionTrains(TrainWorld& world) {
    for (std::size_t i = pool.size(); i-- > 0;) {
        Train* train = pool[i].get();
        if (train != world.playerVehicle && (train->flags & train_flags::kMissionTrain)) {
            Delete(train, world);
        }
    }
}

void Trains::RemoveAllTrains(TrainWorld& world) {
    for (std::size_t i = pool.size(); i-- > 0;) {
        Train* train = pool[i].get();
        bool players = false;
        for (Train* c = train; c && !players; c = c->prev) {
            players = c == world.playerVehicle;
        }
        for (Train* c = train; c && !players; c = c->next) {
            players = c == world.playerVehicle;
        }
        if (!players) {
            Delete(train, world);
        }
    }
}

void Trains::ReleaseMissionTrains(const TrainWorld& world) {
    for (auto& train : pool) {
        if (train.get() != world.playerVehicle) {
            train->flags &= static_cast<std::uint8_t>(~train_flags::kMissionTrain);
        }
    }
}

void Trains::DoTrainGenerationAndRemoval(TrainWorld& world) {
    using namespace train_flags;
    if (world.timeMs / 3000u != world.previousTimeMs / 3000u) {
        nearStation = false;
        for (const Vector3& station : stationCoors) {
            const float dx = station.x - world.playerPosition.x;
            const float dy = station.y - world.playerPosition.y;
            if (std::sqrt(dx * dx + dy * dy) < 60.f) {
                nearStation = true;
            }
        }
    }
    const std::uint32_t period = nearStation ? 1u : 950u;
    const float range = nearStation ? 100.f : 70.f;
    if (world.timeMs / period == world.previousTimeMs / period) {
        return;
    }

    // Random trains whose every carriage is 220 m from the camera go.
    bool trainExists = false;
    std::vector<Train*> doomed;
    for (std::size_t i = pool.size(); i-- > 0;) {
        Train* train = pool[i].get();
        if (!(train->flags & kFrontCarriage) || (train->flags & kMissionTrain)) {
            continue;
        }
        trainExists = true;
        bool remove = true;
        for (Train* c = train; c; c = c->next) {
            const float dx = world.cameraPosition.x - c->matrix.position.x;
            const float dy = world.cameraPosition.y - c->matrix.position.y;
            if (c == world.playerVehicle || std::sqrt(dx * dx + dy * dy) < 220.f) {
                remove = false;
            }
        }
        if (remove) {
            for (Train* c = train; c; c = c->next) {
                doomed.push_back(c);
            }
        }
    }
    for (Train* c : doomed) {
        Delete(c, world);
    }
    if (disableRandomTrains) {
        return;
    }
    const auto random = [&] { return world.rand ? world.rand() : 0; };
    const Vector3 camera = world.cameraPosition;
    const auto planar = [&](std::uint32_t trackIndex, std::uint32_t nodeIndex) {
        const Vector3 p = NodePosition(NodeAt(tracks[trackIndex].nodes, static_cast<std::int32_t>(nodeIndex)));
        const float dx = p.x - camera.x;
        const float dy = p.y - camera.y;
        return std::sqrt(dx * dx + dy * dy);
    };
    // Walks the generation node away from the camera until it is 170 m off; returns the node
    // before the last step.
    const auto walk = [&](float& distance) {
        const std::int32_t size = static_cast<std::int32_t>(tracks[genTrack].nodes.size());
        std::uint32_t before = genNode;
        do {
            before = genNode;
            std::int32_t node = static_cast<std::int32_t>(genNode);
            if (genDirection) {
                if (--node < 0) {
                    node += size;
                }
            } else {
                node = (node + 1) % size;
            }
            genNode = static_cast<std::uint32_t>(node);
            distance = planar(genTrack, genNode);
        } while (distance < 170.f);
        return before;
    };

    if (genStatus == 0) {
        if (trainExists || tracks[0].nodes.empty()) {
            return;
        }
        genTrack = 0;
        genNode = static_cast<std::uint32_t>(random() % static_cast<std::int32_t>(tracks[0].nodes.size()));
        float distance = planar(0, genNode);
        if (distance < range) {
            bool usable = true;
            const Vector3 node = NodePosition(tracks[0].nodes[genNode]);
            if (!(node.z + 6.f > world.playerPosition.z)) {
                // The player is well above the track: no train in a tunnel under them.
                const std::uint32_t here = world.tunnelAttributes ? world.tunnelAttributes(world.playerPosition) : 0;
                if (!(here & 0x880u)) {
                    const std::uint32_t there = world.tunnelAttributes ? world.tunnelAttributes(node) : 0;
                    usable = !(there & 0x800u);
                }
            }
            if (usable) {
                genDirection = static_cast<std::uint8_t>(random() & 1);
                // The executable leaves this register unset when the node is already 170 m
                // off, which the 100 m range rules out.
                std::uint32_t before = genNode;
                if (distance < 170.f) {
                    before = walk(distance);
                }
                genCounter = (genCounter + 1) % 8;
                genStatus = 1;
                genTrainConfig = genCounter;
                if (distance > 220.f) {
                    genNode = before;
                }
                return;
            }
        }
        if (world.weatherRegion != 2 || tracks[1].nodes.empty()) {
            return;
        }
        genTrack = 1;
        genNode = static_cast<std::uint32_t>(random() % static_cast<std::int32_t>(tracks[1].nodes.size()));
        distance = planar(1, genNode);
        if (!(distance < range)) {
            return;
        }
        genDirection = static_cast<std::uint8_t>(random() & 1);
        if (distance < 170.f) {
            walk(distance);
        }
        if (distance < 220.f) {
            genStatus = 1;
            genTrainConfig = static_cast<std::uint32_t>(8 + random() % 2);
        }
        return;
    }
    if (genStatus != 1) {
        return;
    }
    bool loaded = true;
    for (const std::int32_t modelId : kTrainTypes[genTrainConfig & 15]) {
        if (modelId == 0) {
            break;
        }
        if (world.modelLoaded && !world.modelLoaded(modelId)) {
            if (world.requestModel) {
                world.requestModel(modelId);
            }
            loaded = false;
        }
    }
    if (!loaded) {
        return;
    }
    const Vector3 node = NodePosition(NodeAt(tracks[genTrack & 3].nodes, static_cast<std::int32_t>(genNode)));
    const float dx = node.x - camera.x;
    const float dy = node.y - camera.y;
    if (std::sqrt(dy * dy + dx * dx) > 60.f) {
        Train* engine = nullptr;
        CreateMissionTrain(Vector3{}, genDirection != 0, genTrainConfig, &engine, nullptr,
                           static_cast<std::int32_t>(genNode), static_cast<std::int32_t>(genTrack), false, world);
        std::int32_t cruise;
        if (genTrack == 0) {
            cruise = random() % 30 + 15;
            const float cx = node.x - 2222.f;
            const float cy = node.y - -1750.f;
            if (std::sqrt(cy * cy + cx * cx) < 300.f) {
                cruise = cruise / 2;
            }
        } else {
            cruise = random() % 7 + 7;
        }
        if (engine) {
            float limit = 0.f;
            FindMaximumSpeedToStopAtStations(*engine, limit);
            const float wanted = static_cast<float>(cruise);
            SetTrainSpeed(*engine, wanted < limit ? wanted : limit);
            engine->cruiseSpeed = static_cast<std::uint8_t>(cruise);
        }
    }
    for (const std::int32_t modelId : kTrainTypes[genTrainConfig & 15]) {
        if (modelId == 0) {
            break;
        }
        if (world.releaseModel) {
            world.releaseModel(modelId);
        }
    }
    genStatus = 0;
}

}
