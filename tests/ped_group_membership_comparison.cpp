#include "PedGroups.h"

#include <array>
#include <bit>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using Event = std::array<std::int64_t, 7>;
struct Ped {
    bool alive{}, player{}, never{};
    std::uint8_t area{};
    sa::Vector3 position{};
};

void ReadGroup(std::istream& input, sa::PedGroups::Group& group) {
    std::uint32_t separation{};
    input >> group.membershipOwner >> separation;
    group.maxSeparation = std::bit_cast<float>(separation);
    for (auto& ped : group.members) { input >> ped; }
}

bool SameGroup(const sa::PedGroups::Group& a, const sa::PedGroups::Group& b) {
    return a.membershipOwner == b.membershipOwner && a.members == b.members &&
        std::bit_cast<std::uint32_t>(a.maxSeparation) == std::bit_cast<std::uint32_t>(b.maxSeparation);
}
}

int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        std::ifstream input(argv[1]);
        if (!input) { throw std::runtime_error("Missing membership fixture"); }
        unsigned record{}, randomCases{}, membershipCases{};
        char tag{};
        while (input >> tag) {
            ++record;
            bool matches = true;
            if (tag == 'R') {
                std::uint32_t sample{};
                std::uint16_t smoke{}, drink{};
                std::int32_t expected{};
                input >> sample >> smoke >> drink >> expected;
                matches = sa::PedGroups::ObjectForPedToHold(sample, smoke, drink) == expected;
                ++randomCases;
            } else if (tag == 'M') {
                ++membershipCases;
                char operation{};
                int slot{}, ped{}, source{};
                input >> operation >> slot >> ped >> source;
                sa::PedGroups groups;
                for (int group = 0; group < 2; ++group) { ReadGroup(input, groups.groups[group]); }
                std::array<Ped, 12> peds{};
                for (auto& p : peds) {
                    unsigned alive{}, player{}, never{}, area{}, matrix{};
                    std::uint32_t x{}, y{}, z{};
                    input >> alive >> player >> never >> area >> matrix >> x >> y >> z;
                    p = {alive != 0, player != 0, never != 0, static_cast<std::uint8_t>(area),
                         {std::bit_cast<float>(x), std::bit_cast<float>(y), std::bit_cast<float>(z)}};
                }
                std::vector<Event> events;
                auto event = [&](std::int64_t kind, int eventSlot, std::int32_t eventPed, std::int32_t argument) {
                    const auto& group = groups.groups[0];
                    events.push_back({kind, eventSlot, eventPed, argument,
                        eventSlot == -1 ? -1 : group.members[eventSlot], group.membershipOwner,
                        std::bit_cast<std::uint32_t>(group.maxSeparation)});
                };
                sa::PedGroups::MembershipServices services;
                services.isPlayer = [&](std::int32_t id) { return peds.at(id).player; };
                services.isAlive = [&](std::int32_t id) { return peds.at(id).alive; };
                services.neverLeavesGroup = [&](std::int32_t id) { return peds.at(id).never; };
                services.position = [&](std::int32_t id) { return peds.at(id).position; };
                services.area = [&](std::int32_t id) { return peds.at(id).area; };
                services.registerReference = [&](int, int s, std::int32_t id) { event(1, s, id, 0); };
                services.setDecisionMaker = [&](std::int32_t id, std::int32_t type) { event(2, -1, id, type); };
                services.removeMember = [&](int, int s, std::int32_t id) { event(3, s, id, 0); };
                if (operation == 'A') { groups.AddMember(0, ped, slot, services); }
                else if (operation == 'C') { groups.CopyMembership(0, source, services); }
                else if (operation == 'F') { groups.FlushMembership(0, services); }
                else if (operation == 'L') { groups.AppointNewLeader(0, services); }
                else if (operation == 'P') { groups.ProcessMembership(0, services); }
                else if (operation != 'Q') { throw std::runtime_error("Unknown membership operation"); }
                for (int group = 0; group < 2; ++group) {
                    sa::PedGroups::Group expected;
                    ReadGroup(input, expected);
                    matches &= SameGroup(groups.groups[group], expected);
                }
                unsigned eventCount{};
                input >> eventCount;
                std::vector<Event> expectedEvents(eventCount);
                for (auto& expected : expectedEvents) { for (auto& field : expected) { input >> field; } }
                matches &= events == expectedEvents;
                for (int group = 0; group < 2; ++group) {
                    std::int32_t expected{};
                    input >> expected;
                    matches &= groups.Leader(group) == expected;
                    for (int s = 0; s < 8; ++s) {
                        input >> expected;
                        matches &= groups.Member(group, s) == expected;
                    }
                    input >> expected;
                    matches &= groups.CountMembers(group) == expected;
                    for (std::int32_t id = -1; id < 12; ++id) {
                        input >> expected;
                        matches &= groups.IsFollower(group, id) == (expected != 0);
                    }
                }
            } else { throw std::runtime_error("Unknown membership fixture tag"); }
            if (!input || !matches) {
                std::cerr << "Membership mismatch at record " << record << " (" << tag << ")\n";
                return 1;
            }
        }
        if (!input.eof() || randomCases != 65536 || membershipCases < 2000) {
            throw std::runtime_error("Incomplete membership fixture");
        }
        std::cout << randomCases << " random samples; " << membershipCases
                  << " membership states, queries and ordered host effects; 0 mismatches\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
