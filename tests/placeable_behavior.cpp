#include "Placeable.h"
#include <bit>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}
int main() {
    try {
        sa::MatrixLinkLists lists;
        std::vector<sa::MatrixListLinks> links(2);
        std::array<sa::PlaceableMatrix, 2> matrices;
        std::array<sa::PlaceableState, 3> states;
        sa::PlaceableContext context{lists, matrices, states};
        sa::MatrixListServices services;
        services.allocate = [&](std::int32_t) { return sa::MatrixListStorage{1, links}; };
        services.construct = [](std::int32_t) {};
        services.destroy = [](std::int32_t) {};
        services.release = [](std::uint32_t) {};
        sa::InitializeMatrixLists(lists, 2, services);
        states[0].position = {2, 3, 4};
        auto& first = sa::GetPlaceableMatrix(context, 0);
        Require(first.position.x == 2 && first.position.z == 4, "GetMatrix lost simple position");
        first.right = {2, 0, 2};
        Require(std::bit_cast<std::uint32_t>(sa::PlaceableRoll(context, 0)) == 0x3f490fdbu, "roll lost sqrt");
        first.right = {1e-30f, 0, 1e-30f};
        Require(std::bit_cast<std::uint32_t>(sa::PlaceableRoll(context, 0)) == 0x3f490fdbu, "roll squares underflowed");
        first.right = {1e30f, 0, 1e30f};
        Require(std::bit_cast<std::uint32_t>(sa::PlaceableRoll(context, 0)) == 0x3f490fdbu, "roll squares overflowed");
        sa::AllocateStaticPlaceableMatrix(context, 0);
        auto& second = sa::GetPlaceableMatrix(context, 1);
        second.position = {7, 8, 9};
        const auto secondHandle = states[1].matrix;
        sa::AllocatePlaceableMatrix(context, 2);
        Require(!states[1].matrix && states[2].matrix == secondHandle, "wrong eviction victim");
        Require(states[1].position.x == 7 && states[1].position.z == 9, "eviction lost collapsed position");
        Require(states[0].matrix.has_value(), "static matrix was evicted");
        const auto qnan = std::bit_cast<float>(0x7fc12345u);
        sa::SetPlaceablePosition(context, 1, 0.0f, qnan, -0.0f);
        Require(std::bit_cast<std::uint32_t>(states[1].position.y) == 0x7fc12345u, "scalar store lost payload");
        sa::SetPlaceablePosition(context, 1, states[1].position);
        Require(std::bit_cast<std::uint32_t>(states[1].position.y) == 0x7fc12345u, "self-vector store lost payload");
        Require(std::bit_cast<std::uint32_t>(states[1].position.z) == 0x80000000u, "vector store lost signed zero");
        Require(sa::PlaceableWithinArea(context, 0, 2, 3, 2, 3), "2d boundary excluded");
        Require(sa::PlaceableWithinArea(context, 0, 3, 4, 5, 1, 2, 3), "3d reversed boundary excluded");
        sa::PlaceableMatrix source;
        source.value.up.z = 1.0f;
        source.value.right = {4, 5, 6};
        source.value.position = {-1, -2, -3};
        sa::SetPlaceableMatrix(context, 1, source, {});
        Require(!states[1].matrix && states[1].position.z == -3, "SetMatrix did not collapse flat matrix");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "placeable behavior: eviction, static retention, sqrt roll, inclusive area and NaN stores passed\n";
}
