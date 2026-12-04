#pragma once

// CRoadBlocks of gta_sa.exe 1.0 US: the road block nodes of data\paths\roadblox.dat, the choice
// of where a police road block goes up while the player is wanted in a vehicle, and the script's
// road blocks, and the layout of a block (CreateRoadBlockBetween2Points 0x4619C0: where its cars and
// barriers go, how they face, how many cops each car gets and where). docs/notes/police.ru.md.
// Making the cars, objects and cops is the host's.

#include "Collision.h"  // Matrix
#include "PathFind.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace sa {

class CrtRandom;

// One CreateRoadBlockBetween2Points(a, b, type) call.
struct RoadBlockSpan {
    Vector3 a{}, b{};
    std::uint32_t type = 0;
};

// What CreateRoadBlockBetween2Points asks of the world. Every callback is optional except where
// noted; a missing one answers as an empty world would.
struct RoadBlockWorld {
    Vector3 playerCoors{};                 // FindPlayerCoors(-1)
    bool armyRequired = false, fbiRequired = false, swatRequired = false;  // CWanted::Are*Required
    std::int32_t defaultCopCarModel = 596; // CStreaming::GetDefaultCopCarModel(false) (0x407C50)
    std::int32_t riotRoadBlockCar = -1;    // CPopulation::PickRiotRoadBlockCar (0x6144B0), a gang block's
    std::uint32_t timeInMs = 0;            // CTimer::m_snTimeInMilliseconds
    std::int32_t barrierModel = 1228;      // MI_ROADWORKBARRIER1 (0x8CD57C): roadworkbarrier1 of dynamic.ide
    std::int32_t wreckModel = -1;          // MI_ROADBLOCKFUCKEDCAR1 (0x8CD580): no IDE of 1.0 names it
    // CStreaming::ms_aInfoForModel[model].m_nLoadState == LOADSTATE_LOADED.
    std::function<bool(std::int32_t)> modelLoaded;
    // CModelInfo::GetColModel(model)'s bounding box (required: a model without one is not placed).
    std::function<bool(std::int32_t, Vector3& min, Vector3& max)> boundingBox;
    // CRoadBlocks::ClearSpaceForRoadBlockObject (0x461020): the cube is free or holds at most two
    // deletable entities, which the host removes.
    std::function<bool(const Vector3& min, const Vector3& max)> clearSpace;
    // The new CAutomobile's GetHeightAboveRoad (vtable +0xD4).
    std::function<float(std::int32_t model)> heightAboveRoad;
    // CAutomobile::PlaceOnRoadProperly (0x6AF420) on the car's matrix.
    std::function<void(std::int32_t model, Matrix& matrix)> placeOnRoadProperly;
    std::function<bool(std::int32_t model)> usesSiren;  // CVehicle::UsesSiren (0x6D8470)
    // CWorld::FindGroundZFor3DCoord (0x5696C0).
    std::function<float(float x, float y, float z, bool& found)> findGroundZ;
};

// A car (or, in a gang block, a burning wreck object) of a road block.
struct RoadBlockCar {
    std::int32_t model = -1;
    Matrix matrix{};              // after PlaceOnRoadProperly for a car
    bool wreckObject = false;     // a gang block's MI_ROADBLOCKFUCKEDCAR1 object, on fire, temporary
    bool facingPlayer = false;
    bool onSide = false;          // a gang car on its side
    bool siren = false;           // bSirenOrAlarm
    bool totalDamage = false;     // a gang car: SetTotalDamage(true)
    bool blownUp = false;         // a gang car: BlowUpCarCutSceneNoExtras, on fire
    bool kept = false;            // up.z > 0.94 after placing: added to the world (else deleted)
    std::uint8_t numPeds = 0;     // NumPedsForRoadBlock (+0x4AE)
    std::uint8_t pedsPosition = 0;  // PedsPositionForRoadBlock (+0x4AD): 0 left, 1 right, 2 facing
    std::uint32_t keepUntil = 0;  // DontUseSmallerRemovalRange (+0x4D0): now + 7 s
    std::uint32_t objectEndOfLife = 0;  // a wreck object's m_nEndOfLifeTime: now + 600 s
};

struct RoadBlockLayout {
    bool built = false;            // false: no model (a gang block without a car, or the cop bike)
    std::int32_t model = -1;
    std::int32_t numCars = 0;      // what fits across, at most 5
    std::vector<RoadBlockCar> cars;  // each that found clear space, in order
    bool deleteTempObjects = false;  // CObject::DeleteAllTempObjectsInArea(centre, radius)
    Vector3 deleteCentre{};
    float deleteRadius = 0.0f;
    std::vector<Matrix> barriers;    // MI_ROADWORKBARRIER1 objects, temporary for 600 s
    std::uint32_t barrierEndOfLife = 0;
};

// Where GenerateRoadBlockPedsForCar (0x461170) puts a road block car's peds.
struct RoadBlockPed {
    Vector3 position{};           // before CPedPlacement::FindZCoorForPed
    std::uint32_t copType = 0;    // eCopType: 0 normal, 1 swat? see CopPed.h (COPTYPE_*)
    std::int32_t model = 0;       // 0: the cop type's default model
    bool crouchWhenShooting = false;
};

class SA_CORE_API RoadBlocks {
public:
    static constexpr std::size_t kMaxNodes = 325;        // 0x514 bytes of addresses
    static constexpr std::size_t kMaxScriptRoadBlocks = 16;

    // CRoadBlocks::Init (0x461100, body 0x1568D90): an int32 count, then up to 325 node addresses
    // (area | node << 16). False when the file is too short for its count.
    bool Init(std::span<const std::uint8_t> roadblox);
    void ClearScriptRoadBlocks();                                          // 0x460EC0
    // 0x460DF0: a script road block from a to b (ADD_ROADBLOCK / CREATE_SCRIPT_ROADBLOCK).
    void RegisterScriptRoadBlock(const Vector3& a, const Vector3& b, std::uint32_t type);

    // CRoadBlocks::GetRoadBlockNodeInfo (0x460EE0): the road's width ((the larger lane count of
    // the node's first two links + 1) * 5) and its direction across, normalised.
    static bool GetRoadBlockNodeInfo(const PathFind& paths, PathNodeAddress node, float& width, Vector3& across);

    struct Inputs {
        std::uint16_t chanceOnRoadBlock = 0;   // CWanted::m_nChanceOnRoadBlock
        bool playerInVehicle = false;
        Vector3 playerCoors{};
        std::uint32_t frameCounter = 0;
        // CWorld::ProcessLineOfSight(a, b, buildings only) found nothing in the way.
        std::function<bool(const Vector3&, const Vector3&)> lineOfSightClear;
        // CreateRoadBlockBetween2Points runs at the point of each span, between the rolls, as in
        // the exe (its random numbers come from the same stream).
        std::function<void(const RoadBlockSpan&)> create;
    };
    // CRoadBlocks::GenerateRoadBlocks (0x4629E0): a sixteenth of the nodes per frame; a node that
    // comes within 90 m (and the +-90 m box) rolls (rand() & 0x7F) < chance once. A node without
    // width pairs with another free node within 30 m of the same width and direction across and in
    // sight, else blocks its own road; a node with width blocks both sides of the median. Then
    // the frame's script road block is armed beyond 90 m and goes up within it.
    std::vector<RoadBlockSpan> GenerateRoadBlocks(const PathFind& paths, const Inputs& in, CrtRandom& random);

    // CRoadBlocks::CreateRoadBlockBetween2Points (0x4619C0): the cars across a to b, alternately
    // along and across the road at random, a gap between each, and (a police block) the
    // barriers 5 m toward the player. The car models are the wanted level's (army, FBI, SWAT,
    // else the level's cop car); a gang block takes the riot car and leaves wrecks.
    static RoadBlockLayout CreateRoadBlockBetween2Points(const Vector3& a, const Vector3& b, bool gang,
        const RoadBlockWorld& world, CrtRandom& random);
    // The peds of GenerateRoadBlockPedsForCar (0x461170) for a police car: positions around the
    // car scaled by its bounding radius over the default cop car's.
    static std::vector<RoadBlockPed> RoadBlockPedsForCar(std::int32_t vehicleModel, const Matrix& vehicle,
        std::uint8_t numPeds, std::uint8_t pedsPosition, float vehicleRadius, float defaultCopCarRadius);
    static constexpr float kPedsCreationDistance = 54.5f;  // CCarCtrl::RemoveDistantCars (0x42CE40)

    std::int32_t numRoadBlockNodes = 0;                          // 0xA43580
    std::array<std::uint32_t, kMaxNodes> nodes{};                // 0xA435A0
    std::array<std::uint8_t, kMaxNodes + 1> inOrder{};           // 0xA43438: 1 = no roll until out of range
    bool generateDynamicRoadBlocks = false;                      // 0xA43584
    struct ScriptRoadBlock {
        Vector3 a{}, b{};
        bool inUse = false;
        bool armed = false;    // +0x19: beyond 90 m since the last time
        std::uint32_t type = 0;
    };
    std::array<ScriptRoadBlock, kMaxScriptRoadBlocks> scriptRoadBlocks{};  // 0xA43AB8, 0x1C each
};

}  // namespace sa
