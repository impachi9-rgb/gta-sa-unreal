#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <cstdint>

namespace sa {

// The entity matrix CFileLoader::LoadObjectInstance (0x538090) gives an IPL instance:
// a static matrix from the quaternion (imaginary part negated, CMatrix::SetRotate 0x59BBF0)
// when |qx| > 0.05 or |qy| > 0.05, or when instance flag 0x200 is set and qx and qy are
// both non-zero; otherwise SetHeading(acos(qw) * (qz < 0 ? 2 : -2)), which GetMatrix
// turns into CMatrix::SetRotateZOnly (0x59B020). The position is the IPL position.
SA_CORE_API Matrix EntityMatrixFromIpl(float qx, float qy, float qz, float qw, std::uint32_t flags,
                                       const Vector3& position);

// The heading an instance keeps when it uses no static matrix.
SA_CORE_API float IplHeading(float qz, float qw);
SA_CORE_API Matrix RotateZOnly(float heading);
SA_CORE_API Matrix RotateQuaternion(float x, float y, float z, float w);

}
