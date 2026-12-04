#include "MatrixPrimitives.h"
#include <bit>
#include <iostream>
#include <stdexcept>

namespace {
void Require(bool condition) {
    if (!condition) throw std::runtime_error("matrix contract failed");
}
}
int main() {
    try {
        sa::AttachedMatrix matrix;
        matrix.payload.metadata = {0xffffffffu, 42, 43, 44};
        matrix.payload.value.position = {2, 3, 4};
        const auto metadata = matrix.payload.metadata;
        sa::SetMatrixRotateYOnly(matrix.payload, -0.0f);
        Require(std::bit_cast<std::uint32_t>(matrix.payload.value.up.x) == 0x80000000u);
        Require(std::bit_cast<std::uint32_t>(matrix.payload.value.right.z) == 0);
        Require(matrix.payload.value.position.z == 4 && matrix.payload.metadata == metadata);
        sa::ResetMatrixOrientation(matrix.payload);
        Require(matrix.payload.value.position.x == 2 && matrix.payload.value.up.z == 1);
        sa::SetMatrixUnity(matrix.payload);
        Require(matrix.payload.value.position.x == 0 && matrix.payload.metadata == metadata);
        sa::UpdateRwMatrix(matrix.payload, matrix.payload);
        Require(matrix.payload.metadata[0] == 0xfffdfffcu);
        unsigned releases = 0;
        const auto release = [&](std::uint32_t handle) {
            Require(handle == 17 && matrix.attachment == 17 && matrix.owner == 2);
            ++releases;
        };
        matrix.owner = 2;
        sa::DetachMatrix(matrix, release); // Null but owned.
        Require(releases == 0 && matrix.owner == 2);
        matrix.attachment = 17;
        sa::DetachMatrix(matrix, release);
        sa::DetachMatrix(matrix, release); // Repeated detach does not release twice.
        Require(releases == 1 && !matrix.attachment && matrix.owner == 2);
        matrix.attachment = 17;
        matrix.owner = 0;
        sa::DetachMatrix(matrix, release);
        Require(releases == 1 && !matrix.attachment);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "matrix primitives behavior: preservation, signed zero, self-update, release order passed\n";
}
