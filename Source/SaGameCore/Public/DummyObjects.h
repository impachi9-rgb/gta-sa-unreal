#pragma once

#include "CollisionWorld.h"
#include "PedPhysics.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>
#include <vector>

// The level's object.dat placements as the gta_sa.exe 1.0 US keeps them: CDummyObject in the
// sector dummy lists (no collision), turned into a CObject near the player and back far from it by
// CPopulation (ManagePopulation 0x616190 in 32 slices of the CObjectPool (350) and CDummyPool
// (2500), ManageAllPopulation 0x6160A0, ManageDummy 0x616000, ManageObject 0x615DC0,
// ConvertToRealObject 0x614580, ConvertToDummyObject 0x614670, TestRoomForDummyObject 0x612320,
// TestSafeForRealObject 0x6123A0, FindDummyDistForModel 0x610ED0). Each placement is one
// CollisionWorld entity whose kind flips between Dummy and Object; docs/notes/ped-objects.ru.md
// has the details.
namespace sa {

class SA_CORE_API DummyObjects {
public:
    struct Placement {
        std::int32_t entity{-1};       // a CollisionWorld::AddDummy entity
        std::int32_t modelId{-1};
        PedObjectInfo info;            // the model's object.dat row
        bool hasInfo{true};
        bool swaysInWind{};            // MakePedPhysicsObject's model facts
        bool lampPost{};
        bool samSite{};                // MI_SAMSITE / MI_SAMSITE2: 750 m instead of 80
        std::int32_t area{};           // m_nAreaCode (0 outside)
        bool visible{true};            // CEntity::m_bIsVisible of the dummy
        bool atomicModel{true};        // PedPhysicsObject::atomicModel of its objects
    };

    // A CDummyObject in the first free CDummyPool slot; the entity must be a dummy of the world.
    void Add(const Placement& placement, const CollisionWorld& world);
    // CIplStore::RemoveIpl (0x404B20) for a placement of a streamed IPL: its object, if it has one,
    // leaves the world and the moving list and is deleted, then the dummy (CWorld::Remove).
    // physics may be null while there is no ped physics world (then there are no objects).
    void Remove(std::int32_t entity, CollisionWorld& world, PedPhysicsWorld* physics);

    // The player's centre of the world (FindPlayerCentreOfWorld) and the ped whose bounding
    // sphere TestRoomForDummyObject reads (FindObjectsKindaColliding over the peds; vehicles are
    // none yet). currArea is CGame::currArea.
    struct Inputs {
        Vector3 centre{};
        const PedPhysicsState* ped{};
        std::int32_t currArea{};
        std::uint32_t frameCounter{};  // CTimer::m_FrameCounter
    };
    // CPopulation::ManagePopulation's object and dummy slices of this frame.
    void ManagePopulation(PedPhysicsWorld& physics, const Inputs& in);
    // CPopulation::ManageAllPopulation: every object, then every dummy.
    void ManageAll(PedPhysicsWorld& physics, const Inputs& in);

    bool IsObject(std::int32_t entity) const;
    // CObjectPool references (CPool::GetRef): slot << 8 | the slot's id, which CPool::New
    // increments (7 bits) for each object the slot holds. -1 for an entity that is a dummy now.
    std::int32_t ObjectHandle(std::int32_t entity) const;
    // CPool::GetAtRef: the entity of a live object, -1 for a stale or unknown reference.
    std::int32_t EntityOfObjectHandle(std::int32_t handle) const;
    std::int32_t ModelOfEntity(std::int32_t entity) const;
    // Called with the object's handle once an object made from a dummy is in the world
    // (CDummyObject::CreateObject runs CScriptsForBrains::CheckIfNewEntityNeedsScript there) and
    // before an object goes (CObject::~CObject).
    std::function<void(std::int32_t handle, bool created)> objectEvent;
    // Entities converted since the host last cleared it (either way): redraw them at their matrix.
    std::vector<std::int32_t> converted;

    // The CPopulation decisions, exposed for tests.
    static float FindDummyDistForModel(bool samSite) { return samSite ? 750.0f : 80.0f; }

private:
    struct Dummy {
        Placement placement;
        Matrix matrix;                 // the dummy's own matrix: the placement's
        std::int32_t objectSlot{-1};   // the CObjectPool slot of its object, -1 while a dummy
        bool usesCollision{};          // the dummy's m_bUsesCollision, which CObject::Create copies
        bool alive{};                  // the slot holds a dummy
    };
    void ManageDummy(PedPhysicsWorld& physics, std::size_t index, const Inputs& in);
    void ManageObject(PedPhysicsWorld& physics, std::size_t index, const Inputs& in);
    void ConvertToRealObject(PedPhysicsWorld& physics, std::size_t index);
    void ConvertToDummyObject(PedPhysicsWorld& physics, std::size_t index, const Inputs& in);

    std::vector<Dummy> dummies_;                  // CDummyPool slots in order
    std::vector<std::int32_t> objectPool_ = std::vector<std::int32_t>(350, -1); // slot -> dummy index
    std::vector<std::uint8_t> objectIds_ = std::vector<std::uint8_t>(350, 0);    // CPool m_byteMap ids
    void FreeObjectSlot(std::size_t slot);
};

}
