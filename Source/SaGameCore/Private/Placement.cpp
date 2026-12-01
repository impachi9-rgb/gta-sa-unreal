#include "Placement.h"

#include <cmath>

namespace sa {

float IplHeading(float qz, float qw) {
    // CRT acos of the double of qw (0x538229), then fadd st0,st0 or fmul -2: exact doublings.
    const float angle = static_cast<float>(std::acos(static_cast<double>(qw)));
    return qz < 0.0f ? angle + angle : angle * -2.0f;
}

Matrix RotateZOnly(float heading) {
    // 0x59B020: fcos / fsin of the float heading, stored as floats.
    const float c = static_cast<float>(std::cos(static_cast<double>(heading)));
    const float s = static_cast<float>(std::sin(static_cast<double>(heading)));
    Matrix m;
    m.right = {c, s, 0.0f};
    m.forward = {-s, c, 0.0f};
    m.up = {0.0f, 0.0f, 1.0f};
    return m;
}

Matrix RotateQuaternion(float x, float y, float z, float w) {
    // 0x59BBF0, with its operand order.
    const float x2 = x + x, y2 = y + y, z2 = z + z;
    const float xx = x2 * x, xy = y2 * x, xz = z2 * x, yy = y2 * y, yz = z2 * y, zz = z2 * z;
    const float xw = x2 * w, yw = y2 * w, zw = z2 * w;
    Matrix m;
    m.right = {1.0f - (zz + yy), xy + zw, xz - yw};
    m.forward = {xy - zw, 1.0f - (zz + xx), xw + yz};
    m.up = {yw + xz, yz - xw, 1.0f - (yy + xx)};
    return m;
}

Matrix EntityMatrixFromIpl(float qx, float qy, float qz, float qw, std::uint32_t flags, const Vector3& position) {
    const bool rotated = std::fabs(qx) > 0.05f || std::fabs(qy) > 0.05f ||
        ((flags & 0x200) != 0 && qx != 0.0f && qy != 0.0f);
    Matrix m = rotated ? RotateQuaternion(-qx, -qy, -qz, qw) : RotateZOnly(IplHeading(qz, qw));
    m.position = position;
    return m;
}

}
