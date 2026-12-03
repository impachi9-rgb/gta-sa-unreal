#include "Projectile.h"

// Adapted after reading gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Weapons/ProjectileInfo.cpp. The EXE defines lifecycle order and stale-handle behavior.
namespace sa::projectile {
void Registry::Initialise() { // 0x737B40
    for (auto& slot : slots) {
        slot.object = -1;
        slot.flight.type = kGrenade;
        slot.owner = -1;
        slot.flight.fuseTime = 0;
        slot.active = false;
        slot.fx = -1;
    }
}

void Registry::RemoveFXSystem(std::size_t index, bool instantly, const RegistryServices& services) { // 0x737B80
    auto& fx = slots.at(index).fx;
    if (fx != -1) {
        if (instantly) { services.destroyFx(fx); }
        else { services.killFx(fx); }
        fx = -1; // callbacks see the old FX handle
    }
}

void Registry::Shutdown(const RegistryServices& services) { // 0x737BC0
    for (std::size_t i = 0; i < slots.size(); ++i) { RemoveFXSystem(i,true,services); }
}

RegistrySlot& Registry::GetProjectileInfo(std::size_t index) { return slots.at(index); } // 0x737BF0

void Registry::RemoveDetonatorProjectiles(const RegistryServices& services) { // 0x738860
    for (std::size_t i = 0; i < slots.size(); ++i) {
        auto& slot = slots[i];
        if (slot.active && slot.flight.type == kSatchel) {
            services.explode({-1,slot.owner,0,services.position(slot.object),0,true,-1.0f,false});
            slot.active = false;
            RemoveFXSystem(i,false,services);
            services.markForRemoval(slot.object);
        }
    }
}

void Registry::Remove(std::size_t index, bool instantly, const RegistryServices& services) {
    auto& slot = slots[index];
    slot.active = false;
    RemoveFXSystem(index,instantly,services);
    services.clearObjectBlip(slot.object);
    services.removeFromWorld(slot.object);
    services.deleteObject(slot.object);
    // Range/RemoveAll deliberately keep the stale object handle, as the EXE does.
}

bool Registry::IsProjectileInRange(const Vector3& minimum, const Vector3& maximum, bool remove,
                                  const RegistryServices& services) { // 0x739860
    bool found = false;
    for (std::size_t i = 0; i < slots.size(); ++i) {
        const auto& slot = slots[i];
        if (!slot.active || slot.flight.type < 16 || slot.flight.type > 20) { continue; }
        const auto position = services.position(slot.object);
        if (position.x >= minimum.x && position.x <= maximum.x &&
            position.y >= minimum.y && position.y <= maximum.y &&
            position.z >= minimum.z && position.z <= maximum.z) {
            found = true;
            if (remove) { Remove(i,false,services); }
        }
    }
    return found;
}

void Registry::RemoveAllProjectiles(const RegistryServices& services) { // 0x7399B0
    for (std::size_t i = 0; i < slots.size(); ++i) {
        if (slots[i].active) { Remove(i,true,services); }
    }
}

bool Registry::RemoveIfThisIsAProjectile(std::int32_t object, const RegistryServices& services) { // 0x739A40
    for (std::size_t i = 0; i < slots.size(); ++i) {
        if (slots[i].object == object && slots[i].active) {
            Remove(i,false,services);
            slots[i].object = -1;
            return true;
        }
    }
    return false;
}
} // namespace sa::projectile
