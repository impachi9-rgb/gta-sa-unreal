#include "PedList.h"

#include <algorithm>
#include <bit>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using Event = std::array<std::int64_t, 12>;
struct Ped {
    std::int32_t type{};
    std::uint32_t car{};
    bool doesntListen{}, task{}, target{};
    std::int32_t targetType{};
    bool melee{}, alive{};
};
void ReadList(std::istream& input, sa::PedList& list) {
    input >> list.count;
    for (auto& ped : list.members) { input >> ped; }
}
}

int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        std::ifstream input(argv[1]);
        if (!input) { throw std::runtime_error("Missing ped-list fixture"); }
        unsigned cases{};
        char operation{};
        while (input >> operation) {
            ++cases;
            std::int32_t argument{}, alias{}, poolSize{}, scanPed{}, scanner{}, worldResult{};
            std::uint32_t x{}, y{}, z{};
            input >> argument >> alias >> poolSize >> scanPed >> scanner >> worldResult >> x >> y >> z;
            std::array<sa::PedList, 2> lists;
            for (auto& list : lists) { ReadList(input, list); }
            std::array<std::int32_t, 8> group{};
            for (auto& ped : group) { input >> ped; }
            std::array<unsigned, 64> flags{};
            for (auto& flag : flags) { input >> flag; }
            std::array<Ped, 64> peds{};
            std::array<sa::PedListPoolSlot, 64> pool{};
            for (std::size_t id = 0; id < peds.size(); ++id) {
                auto& p = peds[id];
                unsigned listen{}, task{}, target{}, melee{}, alive{}, weaponSlot{};
                input >> p.type >> p.car >> listen >> task >> target >> p.targetType >> melee >> alive >> weaponSlot;
                p.doesntListen = listen != 0;
                p.task = task != 0;
                p.target = target != 0;
                p.melee = melee != 0;
                p.alive = alive != 0;
                pool[id] = {flags[id]&0x80 ? -1 : static_cast<std::int32_t>(id), p.type};
            }
            std::vector<Event> events;
            auto event = [&](std::int64_t kind, std::initializer_list<std::int64_t> arguments) {
                Event row{};
                row[0] = kind;
                std::copy(arguments.begin(), arguments.end(), row.begin()+1);
                events.push_back(row);
            };
            sa::PedListServices services;
            services.inCarOrEntering = [&](std::int32_t ped) {
                event(1,{ped});
                return peds.at(ped).car != 0;
            };
            services.doesntListen = [&](std::int32_t ped) { return peds.at(ped).doesntListen; };
            services.killPedOnFootTarget = [&](std::int32_t ped) {
                event(2,{ped,1000});
                const auto& p = peds.at(ped);
                return sa::PedListAttackTarget{p.task,p.target,p.targetType};
            };
            services.isMeleeWeapon = [&](std::int32_t ped) {
                event(3,{ped});
                return peds.at(ped).melee;
            };
            sa::PedListScanServices scan;
            scan.isAlive = [&](std::int32_t ped) { event(4,{ped}); return peds.at(ped).alive; };
            scan.scanEntities = [&](std::int32_t s, std::int32_t mode, std::int32_t ped) { event(5,{s,mode,ped}); };
            sa::PedListSphereTest sphere = [&](const sa::PedListSphereQuery& query) {
                event(6,{std::bit_cast<std::uint32_t>(query.position.x),std::bit_cast<std::uint32_t>(query.position.y),
                         std::bit_cast<std::uint32_t>(query.position.z),std::bit_cast<std::uint32_t>(query.radius),
                         query.ignore,query.buildings,query.vehicles,query.peds,query.objects,query.dummies,
                         query.cameraIgnoreCertainObjects});
                return worldResult;
            };
            std::int32_t result{-1};
            if (operation == 'E') { lists[0].Empty(); }
            else if (operation == 'B') { lists[0].BuildListFromGroup_NoLeader(group); }
            else if (operation == 'V') { lists[0].BuildListFromGroup_NotInCar_NoLeader(group,services); }
            else if (operation == 'T') {
                lists[0].BuildListOfPedsOfPedType(argument,std::span<const sa::PedListPoolSlot>(pool.data(),poolSize));
            } else if (operation == 'L') { lists[0].RemovePedsThatDontListenToPlayer(services); }
            else if (operation == 'A') { lists[0].RemovePedsAttackingPedType(argument,services); }
            else if (operation == 'X') { lists[0].ExtractPedsWithGuns(lists[alias ? 0 : 1],services); }
            else if (operation == 'S') { sa::ScanForPedsInRange(scanner,scanPed,scan); }
            else if (operation == 'W') {
                result = sa::IsPositionClearOfCars({std::bit_cast<float>(x),std::bit_cast<float>(y),
                                                  std::bit_cast<float>(z)},sphere);
            } else { throw std::runtime_error("Unknown ped-list operation"); }
            bool matches = true;
            for (const auto& list : lists) {
                sa::PedList expected;
                ReadList(input,expected);
                matches &= list.count == expected.count && list.members == expected.members;
            }
            std::int32_t expectedResult{};
            unsigned eventCount{};
            input >> expectedResult >> eventCount;
            std::vector<Event> expectedEvents(eventCount);
            for (auto& row : expectedEvents) { for (auto& value : row) { input >> value; } }
            matches &= result == expectedResult && events == expectedEvents;
            if (!input || !matches) {
                std::cerr << "Ped-list mismatch at case " << cases << " (" << operation << ")\n";
                return 1;
            }
        }
        if (!input.eof() || cases < 2200) { throw std::runtime_error("Incomplete ped-list fixture"); }
        std::cout << cases << " ped-list cases, both states and ordered host arguments, 0 mismatches\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
