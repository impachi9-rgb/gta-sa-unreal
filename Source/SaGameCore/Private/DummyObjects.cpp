// CPopulation's management of dummy objects from the gta_sa.exe 1.0 US disassembly.
#include "DummyObjects.h"

#include <algorithm>
#include <cmath>

namespace sa {
namespace {

constexpr std::size_t kDummyPool = 2500, kSlices = 32;

Vector3 BoundCentre(const Matrix& m, const ColModel& model) {
    const Vector3& c = model.sphereCentre;
    return {m.right.x * c.x + m.forward.x * c.y + m.up.x * c.z + m.position.x,
            m.right.y * c.x + m.forward.y * c.y + m.up.y * c.z + m.position.y,
            m.right.z * c.x + m.forward.z * c.y + m.up.z * c.z + m.position.z};
}

float Distance(const Vector3& a, const Vector3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// CEntity::IsInCurrentArea: the entity's area, or area 13 (everywhere).
bool InCurrentArea(std::int32_t area, std::int32_t current) {
    return area == current || area == 13;
}

}

void DummyObjects::Add(const Placement& placement, const CollisionWorld& world) {
    Dummy d;
    d.placement = placement;
    d.matrix = world.BuildingAt(placement.entity).matrix;
    d.usesCollision = world.BuildingAt(placement.entity).usesCollision;
    d.alive = true;
    for (Dummy& slot : dummies_) {
        if (!slot.alive) {
            slot = d;
            return;
        }
    }
    dummies_.push_back(d);
}

void DummyObjects::Remove(std::int32_t entity, CollisionWorld& world, PedPhysicsWorld* physics) {
    for (Dummy& d : dummies_) {
        if (!d.alive || d.placement.entity != entity) {
            continue;
        }
        if (d.objectSlot >= 0) {
            if (physics) {
                physics->RemoveFromMovingList(entity);
            }
            FreeObjectSlot(static_cast<std::size_t>(d.objectSlot));
            d.objectSlot = -1;
        }
        world.RemoveEntity(entity);
        d = Dummy{};
        return;
    }
}

void DummyObjects::FreeObjectSlot(std::size_t slot) {
    if (objectEvent) {
        objectEvent(static_cast<std::int32_t>(slot << 8) | objectIds_[slot], false);
    }
    objectPool_[slot] = -1;
}

std::int32_t DummyObjects::ObjectHandle(std::int32_t entity) const {
    for (const Dummy& d : dummies_) {
        if (d.alive && d.placement.entity == entity) {
            if (d.objectSlot < 0) {
                return -1;
            }
            const auto slot = static_cast<std::size_t>(d.objectSlot);
            return static_cast<std::int32_t>(slot << 8) | objectIds_[slot];
        }
    }
    return -1;
}

std::int32_t DummyObjects::EntityOfObjectHandle(std::int32_t handle) const {
    if (handle < 0) {
        return -1;
    }
    const auto slot = static_cast<std::size_t>(handle >> 8);
    if (slot >= objectPool_.size() || objectPool_[slot] < 0 || objectIds_[slot] != (handle & 0xFF)) {
        return -1;
    }
    return dummies_[static_cast<std::size_t>(objectPool_[slot])].placement.entity;
}

std::int32_t DummyObjects::ModelOfEntity(std::int32_t entity) const {
    for (const Dummy& d : dummies_) {
        if (d.alive && d.placement.entity == entity) {
            return d.placement.modelId;
        }
    }
    return -1;
}

bool DummyObjects::IsObject(std::int32_t entity) const {
    for (const Dummy& d : dummies_) {
        if (d.alive && d.placement.entity == entity) {
            return d.objectSlot >= 0;
        }
    }
    return false;
}

// 0x616000: a visible dummy of the current area nearer than the model's distance.
void DummyObjects::ManageDummy(PedPhysicsWorld& physics, std::size_t index, const Inputs& in) {
    Dummy& d = dummies_[index];
    if (!d.alive || d.objectSlot >= 0 || !InCurrentArea(d.placement.area, in.currArea) || !d.placement.visible) {
        return; // the dummy of a live object is invisible
    }
    const Vector3& p = d.matrix.position;
    const float dx = in.centre.x - p.x, dy = in.centre.y - p.y, dz = in.centre.z - p.z;
    const float limit = FindDummyDistForModel(d.placement.samSite);
    if (dx * dx + dy * dy + dz * dz >= limit * limit) {
        return;
    }
    ConvertToRealObject(physics, index);
}

// 0x615DC0 for an OBJECT_GAME object (the temporary objects' branch is not needed here).
void DummyObjects::ManageObject(PedPhysicsWorld& physics, std::size_t index, const Inputs& in) {
    Dummy& d = dummies_[index];
    const Matrix& m = physics.World().BuildingAt(d.placement.entity).matrix;
    const float distance = Distance(m.position, in.centre);
    const float limit = d.placement.samSite ? 750.0f : 80.0f;
    if (!(distance > limit)) {
        return;
    }
    // m_pDummyObject's own distance must also exceed FindDummyDistForModel.
    const float dummyDistance = Distance(d.matrix.position, in.centre);
    if (!(FindDummyDistForModel(d.placement.samSite) < dummyDistance)) {
        return;
    }
    ConvertToDummyObject(physics, index, in);
}

// 0x614580 with CDummyObject::CreateObject (0x59EAC0) and CObject::Create: a fresh static object at
// the dummy's matrix. TestSafeForRealObject (0x6123A0) checks vehicles only: none yet.
void DummyObjects::ConvertToRealObject(PedPhysicsWorld& physics, std::size_t index) {
    Dummy& d = dummies_[index];
    std::int32_t slot = -1;
    for (std::size_t i = 0; i < objectPool_.size(); ++i) {
        if (objectPool_[i] < 0) {
            slot = static_cast<std::int32_t>(i);
            break;
        }
    }
    if (slot < 0) {
        return; // CObjectPool is full: CObject::Create fails
    }
    CollisionWorld& world = physics.World();
    const std::int32_t e = d.placement.entity;
    world.MutableMatrix(e) = d.matrix;
    PedPhysicsObject object = MakePedPhysicsObject(d.placement.modelId, d.placement.hasInfo ? &d.placement.info : nullptr,
                                                   world.Model(world.BuildingAt(e).model), d.placement.swaysInWind,
                                                   d.placement.lampPost);
    object.atomicModel = d.placement.atomicModel;
    physics.SetObject(e, object);
    world.SetUsesCollision(e, d.usesCollision); // a smashed object's dummy makes a whole one again
    world.ConvertEntity(e, CollisionWorld::EntityKind::Object); // CWorld::Remove(dummy), CWorld::Add(obj)
    objectPool_[static_cast<std::size_t>(slot)] = static_cast<std::int32_t>(index);
    // CPool::New: the slot's id counts up in 7 bits.
    objectIds_[static_cast<std::size_t>(slot)] = static_cast<std::uint8_t>((objectIds_[static_cast<std::size_t>(slot)] + 1) & 0x7F);
    d.objectSlot = slot;
    converted.push_back(e);
    if (objectEvent) {
        objectEvent((slot << 8) | objectIds_[static_cast<std::size_t>(slot)], true);
    }
}

// 0x614670 with TestRoomForDummyObject (0x612320): no ped (or vehicle) whose bounding sphere
// reaches the object's; then the object leaves the world (and the moving list) and the dummy, at
// its own matrix (CDummyObject::UpdateFromObject rewrites the frame from it), comes back.
void DummyObjects::ConvertToDummyObject(PedPhysicsWorld& physics, std::size_t index, const Inputs& in) {
    Dummy& d = dummies_[index];
    CollisionWorld& world = physics.World();
    const std::int32_t e = d.placement.entity;
    const ColModel& model = world.Model(world.BuildingAt(e).model);
    if (in.ped) {
        // CWorld::FindObjectsKindaColliding over the peds: |centre - ped centre| < radius + 1.
        const Vector3 centre = BoundCentre(world.BuildingAt(e).matrix, model);
        if (Distance(in.ped->matrix.position, centre) < model.sphereRadius + PedPhysicsWorld::MakePedColModel().sphereRadius) {
            return;
        }
    }
    physics.RemoveFromMovingList(e);
    world.MutableMatrix(e) = d.matrix;
    world.ConvertEntity(e, CollisionWorld::EntityKind::Dummy);
    FreeObjectSlot(static_cast<std::size_t>(d.objectSlot));
    d.objectSlot = -1;
    converted.push_back(e);
}

void DummyObjects::ManagePopulation(PedPhysicsWorld& physics, const Inputs& in) {
    const std::size_t batch = in.frameCounter % kSlices;
    const std::size_t objects = objectPool_.size();
    for (std::size_t i = objects * batch / kSlices; i < objects * (batch + 1) / kSlices; ++i) {
        if (objectPool_[i] >= 0) {
            ManageObject(physics, static_cast<std::size_t>(objectPool_[i]), in);
        }
    }
    // CDummyPool holds 2500 dummies. The generous streaming (StreamingOptions::iplMargin, a
    // deviation) keeps more stream IPLs loaded than fit there; the slices then cover the larger
    // pool, or the dummies past 2500 would never become objects (bug 204: a car drove through a
    // lamp post). Within 2500 the slices are the executable's.
    const std::size_t pool = std::max(kDummyPool, dummies_.size());
    for (std::size_t i = pool * batch / kSlices; i < pool * (batch + 1) / kSlices && i < dummies_.size(); ++i) {
        ManageDummy(physics, i, in);
    }
}

void DummyObjects::ManageAll(PedPhysicsWorld& physics, const Inputs& in) {
    for (std::size_t i = 0; i < objectPool_.size(); ++i) {
        if (objectPool_[i] >= 0) {
            ManageObject(physics, static_cast<std::size_t>(objectPool_[i]), in);
        }
    }
    for (std::size_t i = 0; i < dummies_.size(); ++i) {
        ManageDummy(physics, i, in);
    }
}

}
