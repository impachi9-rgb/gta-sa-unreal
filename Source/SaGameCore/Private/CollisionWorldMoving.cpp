#include "CollisionWorld.h"

#include <algorithm>

// Sector bookkeeping for objects that move, from gta_sa.exe 1.0 US.
namespace sa {

void CollisionWorld::PhysicalBoundRect(std::int32_t index, float& left, float& right, float& bottom,
                                       float& top) const {
    // CPhysical::GetBoundRect (0x5449B0): GetBoundCentre (0x534250) and the model's bounding
    // sphere radius.
    const auto& entity = buildings_[static_cast<std::size_t>(index)];
    const auto& model = models_[static_cast<std::size_t>(entity.model)];
    const Vector3 centre = TransformPoint(entity.matrix, model.sphereCentre);
    const float r = model.sphereRadius;
    left = centre.x - r;
    bottom = centre.y - r;
    right = centre.x + r;
    top = centre.y + r;
}

void CollisionWorld::RemoveEntity(std::int32_t index) {
    const auto erase = [index](std::vector<std::vector<std::int32_t>>& lists) {
        for (auto& list : lists) {
            list.erase(std::remove(list.begin(), list.end(), index), list.end());
        }
    };
    if (KindAt(index) == EntityKind::Object) {
        erase(objectSectors_);
    } else if (KindAt(index) == EntityKind::Vehicle) {
        erase(vehicleSectors_);
    } else if (KindAt(index) == EntityKind::Dummy) {
        // Bug 280: only the lists AddEntity / ConvertEntity put the dummy into (dummyCells_),
        // not all 14400; an IPL removal took milliseconds walking them for each of its dummies.
        if (static_cast<std::size_t>(index) >= dummyCells_.size()) {
            return;
        }
        const auto& cells = dummyCells_[static_cast<std::size_t>(index)];
        for (std::int32_t y = cells[1]; y <= cells[3]; ++y) {
            for (std::int32_t x = cells[0]; x <= cells[2]; ++x) {
                auto& list = dummySectors_[static_cast<std::size_t>(y * kSectors + x)];
                list.erase(std::remove(list.begin(), list.end(), index), list.end());
            }
        }
    }
}

bool CollisionWorld::InWorld(std::int32_t index) const {
    const auto& lists = KindAt(index) == EntityKind::Object ? objectSectors_
        : KindAt(index) == EntityKind::Vehicle              ? vehicleSectors_
        : KindAt(index) == EntityKind::Dummy                ? dummySectors_
                                                            : sectors_;
    for (const auto& list : lists) {
        if (std::find(list.begin(), list.end(), index) != list.end()) {
            return true;
        }
    }
    return false;
}

void CollisionWorld::RemoveAndAddObject(std::int32_t index) {
    RemoveAndAddPhysical(objectSectors_, index);
}

void CollisionWorld::RemoveAndAddVehicle(std::int32_t index) {
    RemoveAndAddPhysical(vehicleSectors_, index);
}

void CollisionWorld::RemoveAndAddPhysical(std::vector<std::vector<std::int32_t>>& lists, std::int32_t index) {
    // The entry nodes are reused list by list, but every list of the new rectangle ends up
    // with the entity at its head and every other list loses it.
    for (auto& list : lists) {
        list.erase(std::remove(list.begin(), list.end(), index), list.end());
    }
    float left, right, bottom, top;
    PhysicalBoundRect(index, left, right, bottom, top);
    for (std::int32_t y = SectorY(bottom); y <= SectorY(top); ++y) {
        for (std::int32_t x = SectorX(left); x <= SectorX(right); ++x) {
            lists[static_cast<std::size_t>((y & 15) * 16 + (x & 15))].push_back(index);
        }
    }
}

std::int32_t CollisionWorld::AddVehicle(const Building& vehicle) {
    buildings_.push_back(vehicle);
    scanCodes_.push_back(0);
    const auto index = static_cast<std::int32_t>(buildings_.size() - 1);
    kinds_.resize(buildings_.size(), EntityKind::Building);
    cameras_.resize(buildings_.size());
    kinds_.back() = EntityKind::Vehicle;
    // CPhysical::Add (0x544A30) takes the virtual GetBoundRect, CPhysical's sphere rectangle.
    RemoveAndAddPhysical(vehicleSectors_, index);
    return index;
}

void CollisionWorld::ReplaceVehicle(std::int32_t index, const Building& vehicle) {
    RemoveEntity(index);
    buildings_[static_cast<std::size_t>(index)] = vehicle;
    kinds_[static_cast<std::size_t>(index)] = EntityKind::Vehicle;
    RemoveAndAddPhysical(vehicleSectors_, index);
}

const std::vector<std::int32_t>& CollisionWorld::RepeatSectorVehicles(std::int32_t x, std::int32_t y) const {
    return vehicleSectors_[static_cast<std::size_t>((y & 15) * 16 + (x & 15))];
}

}
