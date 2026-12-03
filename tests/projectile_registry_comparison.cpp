#include "Projectile.h"

#include <algorithm>
#include <bit>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using Event = std::array<std::int64_t,14>;
struct Object { std::uint32_t flags{}; sa::Vector3 position{}; };
void ReadSlot(std::istream& input, sa::projectile::RegistrySlot& slot) {
    unsigned active{};
    std::uint32_t x{},y{},z{};
    input >> slot.flight.type >> slot.owner >> slot.target >> slot.flight.fuseTime >> active >> x >> y >> z >> slot.fx >> slot.object;
    slot.active = active != 0;
    slot.flight.lastPosition = {std::bit_cast<float>(x),std::bit_cast<float>(y),std::bit_cast<float>(z)};
}
std::array<std::uint32_t,3> Bits(const sa::Vector3& vector) {
    return {std::bit_cast<std::uint32_t>(vector.x),std::bit_cast<std::uint32_t>(vector.y),std::bit_cast<std::uint32_t>(vector.z)};
}
bool Same(const sa::projectile::RegistrySlot& a, const sa::projectile::RegistrySlot& b) {
    return a.flight.type == b.flight.type && a.owner == b.owner && a.target == b.target &&
        a.flight.fuseTime == b.flight.fuseTime && a.active == b.active && a.fx == b.fx && a.object == b.object &&
        Bits(a.flight.lastPosition) == Bits(b.flight.lastPosition);
}
}

int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        std::ifstream input(argv[1]);
        if (!input) { throw std::runtime_error("Missing registry fixture"); }
        unsigned cases{};
        char mode{};
        while (input >> mode) {
            ++cases;
            unsigned index{},instant{},remove{};
            std::int32_t query{};
            std::array<std::uint32_t,6> bounds{};
            input >> index >> instant >> remove >> query;
            for (auto& value : bounds) { input >> value; }
            sa::projectile::Registry registry;
            for (auto& slot : registry.slots) {
                ReadSlot(input,slot);
                slot.flight.position = {1000.f,-1000.f,500.f}; // deliberately stale; use live object view
            }
            std::array<Object,32> objects;
            for (auto& object : objects) {
                unsigned matrix{};
                std::uint32_t x{},y{},z{};
                input >> matrix >> object.flags >> x >> y >> z;
                object.position = {std::bit_cast<float>(x),std::bit_cast<float>(y),std::bit_cast<float>(z)};
            }
            for (unsigned i = 0,value{}; i < 32; ++i) { input >> value; } // native pool generations are host-side
            std::vector<Event> events;
            auto event = [&](std::int64_t kind, std::initializer_list<std::int64_t> arguments) {
                Event row{};
                row[0] = kind;
                std::copy(arguments.begin(),arguments.end(),row.begin()+1);
                std::uint32_t active{},fx{},pointers{};
                for (std::size_t i = 0; i < registry.slots.size(); ++i) {
                    active |= static_cast<std::uint32_t>(registry.slots[i].active)<<i;
                    fx |= static_cast<std::uint32_t>(registry.slots[i].fx != -1)<<i;
                    pointers |= static_cast<std::uint32_t>(registry.slots[i].object != -1)<<i;
                }
                row[11] = active;
                row[12] = fx;
                row[13] = pointers;
                events.push_back(row);
            };
            sa::projectile::RegistryServices services;
            services.position = [&](std::int32_t id) { return objects.at(id).position; };
            services.destroyFx = [&](std::int32_t id) { event(1,{id}); };
            services.killFx = [&](std::int32_t id) { event(2,{id}); };
            services.clearObjectBlip = [&](std::int32_t id) { event(3,{id}); };
            services.removeFromWorld = [&](std::int32_t id) { event(4,{id}); };
            services.deleteObject = [&](std::int32_t id) { event(5,{id,1}); };
            services.markForRemoval = [&](std::int32_t id) {
                objects.at(id).flags |= 0x800u;
                event(6,{id,objects.at(id).flags});
            };
            services.explode = [&](const sa::projectile::DetonatorExplosion& e) {
                event(7,{e.victim,e.owner,e.type,std::bit_cast<std::uint32_t>(e.position.x),
                         std::bit_cast<std::uint32_t>(e.position.y),std::bit_cast<std::uint32_t>(e.position.z),
                         e.delay,e.makeSound,std::bit_cast<std::uint32_t>(e.cameraShake),e.invisible});
            };
            std::int32_t result{-1};
            if (mode == 'I') { registry.Initialise(); }
            else if (mode == 'X') { registry.RemoveFXSystem(index,instant != 0,services); }
            else if (mode == 'S') { registry.Shutdown(services); }
            else if (mode == 'D') { registry.RemoveDetonatorProjectiles(services); }
            else if (mode == 'R') {
                result = registry.IsProjectileInRange({std::bit_cast<float>(bounds[0]),std::bit_cast<float>(bounds[2]),std::bit_cast<float>(bounds[4])},
                    {std::bit_cast<float>(bounds[1]),std::bit_cast<float>(bounds[3]),std::bit_cast<float>(bounds[5])},remove != 0,services);
            } else if (mode == 'A') { registry.RemoveAllProjectiles(services); }
            else if (mode == 'F') { result = registry.RemoveIfThisIsAProjectile(query,services); }
            else { throw std::runtime_error("Unknown registry mode"); }
            bool matches = true;
            for (std::size_t i = 0; i < registry.slots.size(); ++i) {
                sa::projectile::RegistrySlot expected;
                ReadSlot(input,expected);
                matches &= Same(registry.slots[i],expected) && &registry.GetProjectileInfo(i) == &registry.slots[i] &&
                    Bits(registry.slots[i].flight.position) == Bits({1000.f,-1000.f,500.f});
            }
            for (const auto& object : objects) {
                std::uint32_t expected{};
                input >> expected;
                matches &= object.flags == expected;
            }
            std::int32_t expectedResult{};
            unsigned eventCount{};
            input >> expectedResult >> eventCount;
            std::vector<Event> expectedEvents(eventCount);
            for (auto& row : expectedEvents) { for (auto& value : row) { input >> value; } }
            matches &= result == expectedResult && events == expectedEvents;
            if (!input || !matches) {
                std::cerr << "Registry mismatch at case " << cases << " (" << mode << ")\n";
                return 1;
            }
        }
        if (!input.eof() || cases < 2700) { throw std::runtime_error("Incomplete registry fixture"); }
        std::cout << cases << " registry cases, all 32 slots, object flags and ordered host effects; 0 mismatches\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
