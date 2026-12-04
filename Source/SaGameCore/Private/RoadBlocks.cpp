// CRoadBlocks of gta_sa.exe 1.0 US, read from the executable (addresses below; Init and the
// script road block functions run in the protected section, read there). gta-reversed
// (RoadBlocks.cpp) is a name map only.
#include "RoadBlocks.h"

#include "Weather.h"  // CrtRandom

#include <cmath>
#include <cstring>

namespace sa {
namespace {

Vector3 Scale(float s, const Vector3& v) { return {s * v.x, s * v.y, s * v.z}; }  // 0x40FE90
Vector3 Add(const Vector3& a, const Vector3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }  // 0x40FE30
Vector3 Sub(const Vector3& a, const Vector3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }  // 0x40FE60

// CVector::Normalise (0x59C910): a zero vector becomes (1, y, z).
void Normalise(Vector3& v)
{
    const float squared = (v.x * v.x + v.y * v.y) + v.z * v.z;
    if (!(squared > 0.0f)) {
        v.x = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    v = {inverse * v.x, inverse * v.y, inverse * v.z};
}

// CMatrix::RotateZ (0x59B390): every row, translation included, about world z. FCOS stays on
// the x87 stack; the products are rounded to float (control word 0x7F).
void RotateZ(Matrix& m, float angle)
{
    const double c = std::cos(static_cast<double>(angle));
    const float s = static_cast<float>(std::sin(static_cast<double>(angle)));
    const auto rotate = [c, s](Vector3& v) {
        const float x = static_cast<float>(c * v.x) - s * v.y;
        const float y = static_cast<float>(c * v.y) + s * v.x;
        v.x = x;
        v.y = y;
    };
    rotate(m.right);
    rotate(m.forward);
    rotate(m.up);
    rotate(m.position);
}

// CMatrix::RotateY (0x59B2C0): the first row multiplies the unrounded sine (FST keeps st0), the
// rest the stored float.
void RotateY(Matrix& m, float angle)
{
    const double c = std::cos(static_cast<double>(angle));
    const double sx = std::sin(static_cast<double>(angle));
    const float s = static_cast<float>(sx);
    const auto rotate = [c](Vector3& v, double sine, float sineFloat) {
        const float x = static_cast<float>(sine * v.z) + static_cast<float>(c * v.x);
        const float z = static_cast<float>(c * v.z) - sineFloat * v.x;
        v.x = x;
        v.z = z;
    };
    rotate(m.right, sx, s);
    rotate(m.forward, s, s);
    rotate(m.up, s, s);
    rotate(m.position, s, s);
}

// CVector * CMatrix (0x59C810): the vector in the matrix's axes (the transposed product).
Vector3 VectorTimesMatrix(const Vector3& v, const Matrix& m)
{
    return {(m.right.y * v.y + m.right.z * v.z) + v.x * m.right.x,
            (m.forward.y * v.y + m.forward.x * v.x) + m.forward.z * v.z,
            (m.up.y * v.y + m.up.x * v.x) + m.up.z * v.z};
}

// The road block's matrix with its box (min, max) in world space as the exe computes it:
// Multiply3x3(box, matrix) + translation.
void BoxInWorld(const Matrix& m, const Vector3& min, const Vector3& max, Vector3& outMin, Vector3& outMax)
{
    outMin = Add(VectorTimesMatrix(min, m), m.position);
    outMax = Add(VectorTimesMatrix(max, m), m.position);
}

constexpr float kPi = 3.14159274f;  // 0x40490FDB
constexpr std::int32_t kBarracks = 433, kFbiRanch = 490, kEnforcer = 427, kCopBike = 523, kCopCarRu = 599;

PathNodeAddress Address(std::uint32_t packed)
{
    return {static_cast<std::uint16_t>(packed & 0xFFFF), static_cast<std::uint16_t>(packed >> 16)};
}

}  // namespace

// 0x1568D90
bool RoadBlocks::Init(std::span<const std::uint8_t> roadblox)
{
    inOrder.fill(1);
    generateDynamicRoadBlocks = false;
    numRoadBlockNodes = 0;
    nodes.fill(0);
    for (ScriptRoadBlock& s : scriptRoadBlocks)
        s.inUse = false;
    if (roadblox.size() < 4)
        return false;
    std::int32_t count = 0;
    std::memcpy(&count, roadblox.data(), 4);
    // CFileMgr::Read of 0x514 bytes whatever the count.
    const std::size_t bytes = std::min<std::size_t>(roadblox.size() - 4, kMaxNodes * 4);
    std::memcpy(nodes.data(), roadblox.data() + 4, bytes);
    numRoadBlockNodes = count;
    return count >= 0 && static_cast<std::size_t>(count) * 4 <= bytes;
}

// 0x156EF70
void RoadBlocks::ClearScriptRoadBlocks()
{
    for (ScriptRoadBlock& s : scriptRoadBlocks)
        s.inUse = false;
}

// 0x156AB70: the first free slot, in use and armed; nothing when all 16 are taken.
void RoadBlocks::RegisterScriptRoadBlock(const Vector3& a, const Vector3& b, std::uint32_t type)
{
    for (ScriptRoadBlock& s : scriptRoadBlocks) {
        if (!s.inUse) {
            s.inUse = true;
            s.armed = true;
            s.a = a;
            s.b = b;
            s.type = type & 0xFF;
            return;
        }
    }
}

// 0x460EE0
bool RoadBlocks::GetRoadBlockNodeInfo(const PathFind& paths, PathNodeAddress address, float& width, Vector3& across)
{
    const PathNode* node = paths.GetPathNode(address);
    if (!node)
        return false;
    // The node's first two link points (CPathFind::m_pNaviLinks at its base link).
    auto navi = [&](unsigned k) -> const PathNavigationNode* {
        const PathArea& area = paths.Areas()[node->address.area];
        const unsigned index = static_cast<unsigned>(node->baseLink) + k;
        if (index >= area.navigationLinks.size())
            return nullptr;
        const unsigned encoded = area.navigationLinks[index];
        const PathArea& target = paths.Areas()[encoded >> 10];
        return target.loaded && (encoded & 1023) < target.navigation.size() ? &target.navigation[encoded & 1023] : nullptr;
    };
    const PathNavigationNode* first = navi(0);
    const PathNavigationNode* second = navi(1);
    if (!first || !second)
        return false;  // the exe tests only that both links' areas are loaded
    auto lanes = [](const PathNavigationNode& n) { return (n.lanes & 7) + ((n.lanes >> 3) & 7); };
    const int a = lanes(*first), b = lanes(*second);
    width = (static_cast<float>(a > b ? a : b) + 1.0f) * 5.0f;  // 0x858C80
    const float x1 = static_cast<float>(second->position[0]) * 0.125f, y1 = static_cast<float>(second->position[1]) * 0.125f;
    const float x0 = static_cast<float>(first->position[0]) * 0.125f, y0 = static_cast<float>(first->position[1]) * 0.125f;
    across = {y1 - y0, -(x1 - x0), 0.0f};
    Normalise(across);
    return true;
}

// 0x4629E0
std::vector<RoadBlockSpan> RoadBlocks::GenerateRoadBlocks(const PathFind& paths, const Inputs& in, CrtRandom& random)
{
    std::vector<RoadBlockSpan> out;
    const auto emit = [&out, &in](const RoadBlockSpan& span) {
        out.push_back(span);
        if (in.create)
            in.create(span);
    };
    if (in.chanceOnRoadBlock == 0 || !in.playerInVehicle) {
        generateDynamicRoadBlocks = false;
    } else {
        if (!generateDynamicRoadBlocks)
            inOrder.fill(1);
        generateDynamicRoadBlocks = true;
        const std::int32_t slot = static_cast<std::int32_t>(in.frameCounter & 15) * 325;
        std::int32_t i = slot / 16;
        std::int32_t end = (slot + 325) / 16;
        if (numRoadBlockNodes < end)
            end = numRoadBlockNodes;  // the count read through the stub at 0x402033
        while (i < end) {
            const PathNodeAddress address = Address(nodes[static_cast<std::size_t>(i)]);
            const PathNode* node = paths.GetPathNode(address);
            if (!node) {
                ++i;
                continue;
            }
            const float dx = in.playerCoors.x - static_cast<float>(node->position[0]) * 0.125f;
            const float dy = in.playerCoors.y - static_cast<float>(node->position[1]) * 0.125f;
            // 0x462B1D..0x462BBB: within the +-90 m box and 90 m.
            if (!(dx > -90.0f) || !(dx < 90.0f) || !(dy > -90.0f) || !(dy < 90.0f) ||
                !(std::sqrt(dy * dy + dx * dx) < 90.0f)) {
                inOrder[static_cast<std::size_t>(i)] = 0;
                ++i;
                continue;
            }
            if (inOrder[static_cast<std::size_t>(i)] != 0) {
                ++i;
                continue;
            }
            inOrder[static_cast<std::size_t>(i)] = 1;
            float width = 0.0f;
            Vector3 across{};
            if (!(static_cast<std::int32_t>(random.Next() & 0x7F) < in.chanceOnRoadBlock) ||
                !GetRoadBlockNodeInfo(paths, address, width, across)) {
                ++i;
                continue;
            }
            const Vector3 position = node->Position();
            if (node->width == 0) {
                std::int32_t j = 0;
                for (; j < numRoadBlockNodes; ++j) {
                    if (j == i || inOrder[static_cast<std::size_t>(j)] != 0)
                        continue;
                    const PathNodeAddress otherAddress = Address(nodes[static_cast<std::size_t>(j)]);
                    const PathNode* other = paths.GetPathNode(otherAddress);
                    if (!other)
                        continue;
                    const Vector3 otherPosition = other->Position();
                    const float ox = position.x - otherPosition.x;
                    const float oy = position.y - otherPosition.y;
                    float otherWidth = 0.0f;
                    Vector3 otherAcross{};
                    if (!(-30.0f < ox && ox < 30.0f && -30.0f < oy && oy < 30.0f))
                        continue;
                    if (!GetRoadBlockNodeInfo(paths, otherAddress, otherWidth, otherAcross) || !(width == otherWidth))
                        continue;
                    const float dot = (otherAcross.y * across.y + otherAcross.z * across.z) + otherAcross.x * across.x;
                    if (!(std::fabs(dot) > 0.7f))  // 0x858CB0
                        continue;
                    const Vector3 up{0.0f, 0.0f, 1.0f};
                    if (in.lineOfSightClear && !in.lineOfSightClear(Add(position, up), Add(otherPosition, up)))
                        continue;
                    // Across both nodes, half a road beyond each.
                    Vector3 direction = Sub(otherPosition, position);
                    Normalise(direction);
                    const float half = width * 0.5f;
                    emit({Add(otherPosition, Scale(half, direction)), Sub(position, Scale(half, direction)), 0});
                    inOrder[static_cast<std::size_t>(j)] = 1;
                    break;
                }
                if (j != numRoadBlockNodes) {
                    ++i;
                    continue;
                }
                const float half = width * 0.5f;
                emit({Add(position, Scale(half, across)), Sub(position, Scale(half, across)), 0});
                ++i;
            } else {
                // 0x46315F: a median of node width / 16 m, a road on each side of it.
                const float median = static_cast<float>(node->width) * 0.0625f;
                const float outer = width * 0.5f + median;
                emit({Add(position, Scale(outer, across)), Add(position, Scale(median, across)), 0});
                emit({Sub(position, Scale(median, across)), Sub(position, Scale(outer, across)), 0});
                ++i;
            }
        }
    }
    // 0x463300: the frame's script road block.
    ScriptRoadBlock& s = scriptRoadBlocks[in.frameCounter & 15];
    if (s.inUse) {
        const float cz = (s.a.z + s.b.z) * 0.5f, cy = (s.a.y + s.b.y) * 0.5f, cx = (s.b.x + s.a.x) * 0.5f;
        const float dz = cz - in.playerCoors.z, dy = cy - in.playerCoors.y, dx = cx - in.playerCoors.x;
        if (90.0f <= std::sqrt((dz * dz + dy * dy) + dx * dx)) {
            s.armed = true;
        } else if (s.armed) {
            emit({s.a, s.b, s.type});
            s.armed = false;
        }
    }
    return out;
}

// 0x4619C0
RoadBlockLayout RoadBlocks::CreateRoadBlockBetween2Points(const Vector3& point1, const Vector3& point2, bool gang,
    const RoadBlockWorld& world, CrtRandom& random)
{
    RoadBlockLayout layout;
    const Vector3 diff = Sub(point2, point1);
    const float width = std::sqrt((diff.x * diff.x + diff.y * diff.y) + diff.z * diff.z);
    const Vector3 centre{(point1.x + point2.x) * 0.5f, (point1.y + point2.y) * 0.5f, (point1.z + point2.z) * 0.5f};
    Vector3 diffUnit = diff;
    Normalise(diffUnit);
    Vector3 toward{diffUnit.y, -diffUnit.x, 0.0f};
    Normalise(toward);
    {
        const Vector3 p = Sub(world.playerCoors, centre);
        if ((p.z * toward.z + p.x * toward.x) + p.y * toward.y < 0.0f)
            toward = {toward.x * -1.0f, toward.y * -1.0f, toward.z * -1.0f};
    }

    std::int32_t model = 0;
    if (gang) {
        model = world.riotRoadBlockCar;
        if (model == -1)
            return layout;
    } else {
        if (world.armyRequired)
            model = kBarracks;
        else if (world.fbiRequired)
            model = kFbiRanch;
        else if (world.swatRequired)
            model = kEnforcer;
        else
            model = world.defaultCopCarModel;
        if (!(world.modelLoaded && world.modelLoaded(model)))
            model = world.defaultCopCarModel;
        if (model == kCopBike)
            return layout;
    }
    layout.model = model;
    Vector3 boxMin{}, boxMax{};
    if (!world.boundingBox || !world.boundingBox(model, boxMin, boxMax))
        return layout;  // the exe has a colmodel for every vehicle
    layout.built = true;

    const float carWidth = boxMax.x - boxMin.x + 2.0f;
    float carLength = boxMax.y - boxMin.y + 0.2f;
    if (gang)
        carLength = carLength + 0.5f;

    std::int32_t numCars = 0;
    float gap = width;
    std::array<bool, 5> facing{};
    for (int num = 0; num < 5; ++num) {
        facing[num] = (model == kBarracks || gang) ? false : (random.Next() & 1) != 0;
        const float size = facing[num] ? carWidth : carLength;
        if (!(gap >= size))
            break;
        gap = gap - size;
        if (++numCars == 5)
            break;
    }
    gap = gap / static_cast<float>(numCars + 1);
    layout.numCars = numCars;
    float alongLine = gap;
    const float halfLength = carLength * 0.5f;
    const float lengthAndGap = halfLength + gap;

    for (std::int32_t num = 0; num < numCars; ++num) {
        Matrix mat{};
        bool onSide = false;
        float rot = 0.0f;
        if (facing[num]) {
            alongLine = carWidth * 0.5f + alongLine;
            mat.forward = toward;
            mat.right = {toward.y, -toward.x, 0.0f};
            mat.up = {0.0f, 0.0f, 1.0f};
            const int r = random.Next() & 0xFF;
            rot = (static_cast<float>(r) - 128.0f) * (gang ? 0.004f : 0.002f);
        } else {
            alongLine = halfLength + alongLine;
            if (gang)
                onSide = (random.Next() & 0xFF) < 64;
            mat.forward = diffUnit;
            if (onSide) {
                mat.right = {0.0f, 0.0f, 1.0f};
                mat.up = {-diffUnit.y, diffUnit.x, 0.0f};
            } else {
                mat.right = {diffUnit.y, -diffUnit.x, 0.0f};
                mat.up = {0.0f, 0.0f, 1.0f};
            }
            if (random.Next() & 1) {
                if (onSide)
                    RotateY(mat, kPi);
                else
                    RotateZ(mat, kPi);
            }
            const int r = random.Next() & 0xFF;
            rot = (static_cast<float>(r) - 128.0f) * (gang ? 0.006f : 0.003f);
        }
        RotateZ(mat, rot);
        // SetTranslateOnly(Point1 + AlongLine * DiffUnit), then the box's bottom 0.3 m up.
        mat.position = Add(point1, Scale(alongLine, diffUnit));
        mat.position.z = (mat.position.z - (onSide ? boxMin.x : boxMin.z)) + 0.3f;
        alongLine = alongLine + lengthAndGap;

        Vector3 worldMin{}, worldMax{};
        BoxInWorld(mat, boxMin, boxMax, worldMin, worldMax);
        if (world.clearSpace && !world.clearSpace(worldMin, worldMax))
            continue;

        RoadBlockCar car;
        car.facingPlayer = facing[num];
        car.onSide = onSide;
        if (gang && (onSide || (random.Next() & 0xFF) < 64)) {
            car.model = world.wreckModel;
            car.wreckObject = true;
            car.matrix = mat;
            car.kept = true;
            car.objectEndOfLife = world.timeInMs + 600000u;
            layout.cars.push_back(car);
            continue;
        }
        car.model = model;
        const float height = world.heightAboveRoad ? world.heightAboveRoad(model) : 0.0f;
        mat.position.z = (height - 0.6f) + mat.position.z;
        if (world.placeOnRoadProperly)
            world.placeOnRoadProperly(model, mat);
        car.matrix = mat;
        if (gang) {
            // CGeneral::GetRandomNumberInRange(0, 4) (0x40D8E0 inline).
            const float scaled = static_cast<float>(random.Next() & 0xFFFF) * 3.0517578125e-05f * 4.0f;
            if (static_cast<std::int32_t>(scaled) == 0) {
                car.totalDamage = true;
            } else {
                car.blownUp = true;
            }
        } else if (world.usesSiren && world.usesSiren(model)) {
            if (random.Next() & 1)
                car.siren = true;
        }
        if (mat.up.z > 0.94f) {
            car.kept = true;
            car.keepUntil = world.timeInMs + 7000u;
            car.numPeds = numCars > 3 ? 1 : 2;
            if (facing[num]) {
                car.pedsPosition = 2;
            } else {
                const Vector3 p = Sub(mat.position, world.playerCoors);
                const float dot = (p.y * mat.right.y + p.z * mat.right.z) + p.x * mat.right.x;
                car.pedsPosition = dot < 0.0f ? 0 : 1;
            }
        }
        layout.cars.push_back(car);
    }

    if (gang)
        return layout;
    Vector3 barrierMin{}, barrierMax{};
    if (!world.boundingBox || !world.boundingBox(world.barrierModel, barrierMin, barrierMax))
        return layout;
    const float barrierLength = barrierMax.x - barrierMin.x + 0.5f;
    std::int32_t numObjects = static_cast<std::int32_t>(width / barrierLength);  // _ftol2: truncation
    if (numObjects > 8)
        numObjects = 8;
    const float barrierGap = (width - static_cast<float>(numObjects) * barrierLength) / static_cast<float>(numObjects + 1);
    layout.deleteTempObjects = true;
    layout.deleteCentre = centre;
    layout.deleteRadius = width * 0.5f;
    layout.barrierEndOfLife = world.timeInMs + 600000u;
    for (std::int32_t num = 0; num < numObjects; ++num) {
        const float along = (static_cast<float>(num) + 0.5f) * barrierLength + static_cast<float>(num + 1) * barrierGap;
        Matrix mat{};
        mat.forward = {diffUnit.y, -diffUnit.x, 0.0f};
        mat.right = diffUnit;
        mat.up = {0.0f, 0.0f, 1.0f};
        mat.position = {0.0f, 0.0f, 0.0f};
        const int r = random.Next() & 0xFF;
        RotateZ(mat, 0.003f * (static_cast<float>(r) - 128.0f));
        mat.position = Add(Add(point1, Scale(along, diffUnit)), Scale(5.0f, toward));
        mat.position.x = static_cast<float>(random.Next() & 15) * 0.05f + mat.position.x;
        mat.position.y = static_cast<float>(random.Next() & 15) * 0.05f + mat.position.y;
        bool found = false;
        const float ground = world.findGroundZ ? world.findGroundZ(mat.position.x, mat.position.y, mat.position.z + 2.0f, found) : 0.0f;
        mat.position.z = ground;
        if (!found)
            continue;
        mat.position.z = mat.position.z - barrierMin.z;
        Vector3 worldMin{}, worldMax{};
        BoxInWorld(mat, barrierMin, barrierMax, worldMin, worldMax);
        if (world.clearSpace && !world.clearSpace(worldMin, worldMax))
            continue;
        layout.barriers.push_back(mat);
    }
    return layout;
}

// 0x461170: the cop branch. Enforcer, FBI Rancher and Barracks are vans with their SWAT (2, 285),
// FBI (4, 286) and army (5, 287) cops; the Police Ranger (599) a van of city cops.
std::vector<RoadBlockPed> RoadBlocks::RoadBlockPedsForCar(std::int32_t vehicleModel, const Matrix& vehicle,
    std::uint8_t numPeds, std::uint8_t pedsPosition, float vehicleRadius, float defaultCopCarRadius)
{
    static constexpr Vector3 kCar[6] = {{-1.5f, 1.9f, 0.0f}, {-1.5f, -2.6f, 0.0f}, {1.5f, 1.9f, 0.0f},
                                        {1.5f, -2.6f, 0.0f}, {-1.5f, 0.0f, 0.0f}, {1.5f, 0.0f, 0.0f}};
    static constexpr Vector3 kVan[6] = {{0.0f, 3.2f, 0.0f}, {1.5f, -1.8f, 0.0f}, {0.0f, 3.2f, 0.0f},
                                        {-1.5f, -1.8f, 0.0f}, {-1.5f, 0.0f, 0.0f}, {1.5f, 0.0f, 0.0f}};
    std::uint32_t copType = 0;
    std::int32_t model = 0;
    bool van = false;
    switch (vehicleModel) {
    case kEnforcer: copType = 2; model = 285; van = true; break;
    case kFbiRanch: copType = 4; model = 286; van = true; break;
    case kBarracks: copType = 5; model = 287; van = true; break;
    case kCopCarRu: van = true; break;
    default: break;
    }
    const float multiplier = vehicleRadius / defaultCopCarRadius;
    std::vector<RoadBlockPed> peds;
    for (unsigned i = 0; i < numPeds; ++i) {
        const unsigned index = pedsPosition * 2u + i;
        if (index >= 6)
            break;  // the exe reads past its six vectors
        const Vector3& offset = van ? kVan[index] : kCar[index];
        RoadBlockPed ped;
        ped.position = TransformPoint(vehicle, {multiplier * offset.x, multiplier * offset.y, multiplier * offset.z});
        ped.copType = copType;
        ped.model = model;
        ped.crouchWhenShooting = !van || pedsPosition != 2;
        peds.push_back(ped);
    }
    return peds;
}

}  // namespace sa
