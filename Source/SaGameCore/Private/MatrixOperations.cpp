// Adapted from Almamu/gtasa-pc-matching, src/Game/Maths/Matrix.cpp,
// ac29aa596db878bc989dfff109052c0ed3f5845b (GPL-3.0).
// Also consulted gta-reversed, source/game_sa/Core/Matrix.cpp,
// 7beed6d04dc4a113dcce06e096c1d432882896de, retaining its attribution:
/*
    Plugin-SDK file
    Authors: GTA Community. See more here
    https://github.com/DK22Pac/plugin-sdk
    Do not delete this comment block. Respect others' work!
*/
#include "MatrixPrimitives.h"
#include "PedPhysicsInternal.h"
#include <cassert>
#include <cmath>

namespace sa {
namespace {
using pedphys::Round24;
double Product(double a, double b) { return Round24(a * b); }
double Sum(double a, double b) { return Round24(a + b); }
double Difference(double a, double b) { return Round24(a - b); }
}

// 0x59B1E0: FSIN is stored as float, FCOS stays on the x87 stack.
void RotateMatrixX(MatrixPayload& matrix, float angle) {
    const double cosine = std::cos(static_cast<double>(angle));
    const float sine = static_cast<float>(std::sin(static_cast<double>(angle)));
    auto rotate = [&](Vector3& v) {
        const float y = static_cast<float>(Difference(Product(cosine, v.y), Product(sine, v.z)));
        const float z = static_cast<float>(Sum(Product(sine, v.y), Product(cosine, v.z)));
        v.y = y; v.z = z;
    };
    rotate(matrix.value.right); rotate(matrix.value.forward);
    rotate(matrix.value.up); rotate(matrix.value.position);
}

// 0x59B460: stored temporaries and the different addition order of the first
// column are observable. No FMA, and no premature narrowing of the stack's exponent.
void RotateMatrix(MatrixPayload& matrix, float x, float y, float z) {
    const double cx = std::cos(static_cast<double>(x));
    const float sx = static_cast<float>(std::sin(static_cast<double>(x)));
    const double cy = std::cos(static_cast<double>(y));
    const double sy = std::sin(static_cast<double>(y));
    const double cz = std::cos(static_cast<double>(z));
    const double sz = std::sin(static_cast<double>(z));
    const float storedSz = static_cast<float>(sz);
    const double szSx = Product(sz, sx);
    const float czSx = static_cast<float>(Product(cz, sx));
    const float r0 = static_cast<float>(Difference(Product(cz, cy), Product(szSx, sy)));
    const float r1 = static_cast<float>(Sum(Product(czSx, sy), Product(storedSz, cy)));
    const float r2 = static_cast<float>(-Product(sy, cx));
    const float r3 = static_cast<float>(-Product(storedSz, cx));
    const float r4 = static_cast<float>(Product(cz, cx));
    const float r6 = static_cast<float>(Sum(Product(cz, sy), Product(szSx, cy)));
    const float r7 = static_cast<float>(Difference(Product(storedSz, sy), Product(czSx, cy)));
    const double r8 = Product(cy, cx);
    auto rotate = [&](Vector3 v, bool first) -> Vector3 {
        if (first) {
            return {static_cast<float>(Sum(Sum(Product(r6, v.z), Product(r3, v.y)), Product(r0, v.x))),
                    static_cast<float>(Sum(Sum(Product(r7, v.z), Product(r4, v.y)), Product(r1, v.x))),
                    static_cast<float>(Sum(Sum(Product(r8, v.z), Product(sx, v.y)), Product(r2, v.x)))};
        }
        return {static_cast<float>(Sum(Sum(Product(r0, v.x), Product(r6, v.z)), Product(r3, v.y))),
                static_cast<float>(Sum(Sum(Product(r1, v.x), Product(r7, v.z)), Product(r4, v.y))),
                static_cast<float>(Sum(Sum(Product(r2, v.x), Product(r8, v.z)), Product(sx, v.y)))};
    };
    matrix.value.right = rotate(matrix.value.right, true);
    matrix.value.forward = rotate(matrix.value.forward, false);
    matrix.value.up = rotate(matrix.value.up, false);
    matrix.value.position = rotate(matrix.value.position, false);
}

// 0x59B7E0: right.z is stored and reloaded for forward.y only. The other
// cross-product terms still use the stack's wider exponent range.
void ForceMatrixUpVector(MatrixPayload& matrix, Vector3 up) {
    const auto forward = matrix.value.forward;
    const double rx = Difference(Product(up.z, forward.y), Product(up.y, forward.z));
    const double ry = Difference(Product(up.x, forward.z), Product(up.z, forward.x));
    const double rz = Difference(Product(up.y, forward.x), Product(up.x, forward.y));
    const float storedRz = static_cast<float>(rz);
    matrix.value.right = {static_cast<float>(rx), static_cast<float>(ry), storedRz};
    matrix.value.forward = {
        static_cast<float>(Difference(Product(rz, up.y), Product(ry, up.z))),
        static_cast<float>(Difference(Product(rx, up.z), Product(storedRz, up.x))),
        static_cast<float>(Difference(Product(up.x, ry), Product(rx, up.y)))};
    matrix.value.up = up;
}

// 0x59BB60: no null guard in the original. Copy vectors, preserving metadata.
void UpdateAttachedMatrix(AttachedMatrix& matrix, const MatrixPayload& attachment) {
    assert(matrix.attachment);
    UpdateMatrix(matrix.payload, attachment);
}

// 0x59BBB0 -> 0x59AD70 -> RwMatrixUpdate (0x7F18A0).
void UpdateAttachedRwMatrix(const AttachedMatrix& matrix, MatrixPayload& attachment) {
    if (matrix.attachment) UpdateRwMatrix(matrix.payload, attachment);
}

// 0x59BD10: destruction observes the old handle, owner and payload, before assignment.
void AttachMatrix(AttachedMatrix& matrix, std::uint32_t resource, const MatrixPayload& attachment,
                  std::uint8_t owner, const std::function<void(std::uint32_t)>& release) {
    assert(resource != 0);
    DetachMatrix(matrix, release);
    matrix.attachment = resource;
    matrix.owner = owner;
    UpdateAttachedMatrix(matrix, attachment);
}
}
