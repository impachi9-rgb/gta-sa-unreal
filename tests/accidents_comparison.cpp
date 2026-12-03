#include "AccidentManager.h"
#include "Bridge.h"
#include "CarDamage.h"

#include <bit>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using Event = std::array<std::int32_t, 5>;
struct Ped {
    std::uint8_t creator{};
    bool revive{}, water{}, head{};
    sa::Vector3 position{};
};
void ReadManager(std::istream& input, sa::AccidentManager& manager) {
    for (auto& accident : manager.accidents) {
        unsigned dealt{}, healed{};
        input >> accident.injuredPed >> dealt >> healed;
        accident.beingDealtWith = dealt != 0;
        accident.healed = healed != 0;
    }
}
bool Same(const sa::AccidentManager& a, const sa::AccidentManager& b) {
    for (std::size_t i = 0; i < a.accidents.size(); ++i) {
        if (a.accidents[i].injuredPed != b.accidents[i].injuredPed ||
            a.accidents[i].beingDealtWith != b.accidents[i].beingDealtWith ||
            a.accidents[i].healed != b.accidents[i].healed) { return false; }
    }
    return true;
}
}

int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        std::ifstream input(argv[1]);
        if (!input) { throw std::runtime_error("Missing accidents fixture"); }
        unsigned record{}, managerCases{}, instanceCases{}, panelCases{};
        char tag{};
        while (input >> tag) {
            ++record;
            bool matches = true;
            if (tag == 'M') {
                ++managerCases;
                char mode{};
                std::int32_t ped{}, excluded{};
                unsigned head{};
                std::uint32_t x{},y{},z{};
                input >> mode >> ped >> excluded >> head >> x >> y >> z;
                const sa::Vector3 position{std::bit_cast<float>(x),std::bit_cast<float>(y),std::bit_cast<float>(z)};
                sa::AccidentManager manager;
                ReadManager(input,manager);
                std::array<Ped,32> peds{};
                for (auto& p : peds) {
                    unsigned creator{},revive{},water{},removed{},matrix{};
                    input >> creator >> revive >> water >> removed >> matrix >> x >> y >> z;
                    p = {static_cast<std::uint8_t>(creator),revive != 0,water != 0,removed != 0,
                         {std::bit_cast<float>(x),std::bit_cast<float>(y),std::bit_cast<float>(z)}};
                }
                std::vector<Event> events;
                if (mode == 'R') {
                    manager.ReportAccident(ped,peds.at(ped).creator,peds.at(ped).revive,
                        [&](std::int32_t slot, std::int32_t id) {
                            const auto& observed = manager.accidents.at(slot);
                            events.push_back({slot,id,observed.injuredPed,observed.beingDealtWith,observed.healed});
                        });
                } else if (mode != 'Q') { throw std::runtime_error("Unknown manager operation"); }
                sa::AccidentPedQueries queries;
                queries.inWater = [&](std::int32_t id) { return peds.at(id).water; };
                queries.headRemoved = [&](std::int32_t id) { return peds.at(id).head; };
                queries.position = [&](std::int32_t id) { return peds.at(id).position; };
                sa::AccidentManager expected;
                ReadManager(input,expected);
                std::int32_t free{},nearest{},wrapped{};
                unsigned eventCount{};
                input >> free >> nearest >> wrapped >> eventCount;
                std::vector<Event> expectedEvents(eventCount);
                for (auto& event : expectedEvents) { for (auto& value : event) { input >> value; } }
                matches = Same(manager,expected) && events == expectedEvents &&
                    manager.GetNumberOfFreeAccidents(queries) == free &&
                    manager.GetNearestFreeAccidentExceptThisOne(position,excluded,head != 0,queries) == nearest &&
                    manager.GetNearestFreeAccident(position,head != 0,queries) == wrapped;
            } else if (tag == 'I') {
                ++instanceCases;
                unsigned present{},success{},expectedAllocations{},firstPresent{},secondPresent{},same{};
                input >> present >> success;
                sa::AccidentManager storage,expected;
                ReadManager(input,storage);
                ReadManager(input,expected);
                input >> expectedAllocations >> firstPresent >> secondPresent >> same;
                auto* current = present ? &storage : nullptr;
                unsigned allocations{};
                const auto allocate = [&]() -> sa::AccidentManager* { ++allocations; return success ? &storage : nullptr; };
                const auto* first = sa::GetAccidentManager(current,allocate);
                const auto* second = sa::GetAccidentManager(current,allocate);
                matches = Same(storage,expected) && allocations == expectedAllocations &&
                    (first != nullptr) == (firstPresent != 0) && (second != nullptr) == (secondPresent != 0) &&
                    (first == second) == (same != 0) && current == second;
            } else if (tag == 'P') {
                ++panelCases;
                std::array<std::uint32_t,8> before{},after{};
                for (auto& word : before) { input >> word; }
                for (auto& word : after) { input >> word; }
                std::uint32_t model{};
                unsigned flashing{},moving{};
                input >> model >> flashing >> moving;
                auto panel = std::bit_cast<sa::CarBouncingPanel>(before);
                sa::ResetBouncingPanel(panel);
                sa::bridge::Init();
                sa::bridge::Update();
                sa::bridge::FindBridgeEntities();
                matches = std::bit_cast<decltype(after)>(panel) == after &&
                    sa::bridge::ShouldLightsBeFlashing() == (flashing != 0) &&
                    sa::bridge::ThisIsABridgeObjectMovingUp(model) == (moving != 0);
            } else { throw std::runtime_error("Unknown accidents fixture tag"); }
            if (!input || !matches) {
                std::cerr << "Accidents mismatch at record " << record << " (" << tag << ")\n";
                return 1;
            }
        }
        if (!input.eof() || managerCases < 3000 || instanceCases != 128 || panelCases != 512) {
            throw std::runtime_error("Incomplete accidents fixture");
        }
        std::cout << managerCases << " accident states/queries; " << instanceCases << " lazy-instance cases; "
                  << panelCases << " panel/bridge cases; 0 mismatches\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
