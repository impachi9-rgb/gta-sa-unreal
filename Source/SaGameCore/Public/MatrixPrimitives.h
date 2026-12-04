#pragma once

#include "Collision.h"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>

namespace sa {

// RenderWare's four non-vector words are opaque except for the update flag mask.
// This is portable state, not the executable's interleaved memory layout.
struct MatrixPayload {
    Matrix value;
    std::array<std::uint32_t, 4> metadata{};
};
struct AttachedMatrix {
    MatrixPayload payload;
    std::optional<std::uint32_t> attachment;
    std::uint32_t owner{};
};

// release is required for a live owned attachment; it must not throw or mutate state.
SA_CORE_API void DetachMatrix(AttachedMatrix&, const std::function<void(std::uint32_t)>& release);
SA_CORE_API void UpdateMatrix(MatrixPayload& destination, const MatrixPayload& source);
SA_CORE_API void UpdateRwMatrix(const MatrixPayload& source, MatrixPayload& destination);
SA_CORE_API void CopyOnlyMatrix(MatrixPayload& destination, const MatrixPayload& source);
SA_CORE_API void SetMatrixUnity(MatrixPayload&);
SA_CORE_API void ResetMatrixOrientation(MatrixPayload&);
SA_CORE_API void SetMatrixScale(MatrixPayload&, float scale);
SA_CORE_API void SetMatrixScale(MatrixPayload&, float x, float y, float z);
SA_CORE_API void SetMatrixTranslateOnly(MatrixPayload&, float x, float y, float z);
// The oracle verifies finite angles in [-pi, pi], including both signs of zero.
SA_CORE_API void SetMatrixRotateYOnly(MatrixPayload&, float angle);

// CMatrix's remaining operations. Rotations also rotate translation; metadata is preserved.
// As with SetMatrixRotateYOnly, the executable comparison covers finite angles in [-pi, pi].
SA_CORE_API void RotateMatrixX(MatrixPayload&, float angle); // 0x59B1E0
SA_CORE_API void RotateMatrix(MatrixPayload&, float x, float y, float z); // 0x59B460
SA_CORE_API void ForceMatrixUpVector(MatrixPayload&, Vector3 up); // 0x59B7E0, no normalization
// The supplied payload must resolve this matrix's attachment handle. Update requires a live
// attachment; UpdateRW is a no-op without one. Payload may alias matrix.payload.
SA_CORE_API void UpdateAttachedMatrix(AttachedMatrix&, const MatrixPayload& attachment); // 0x59BB60
SA_CORE_API void UpdateAttachedRwMatrix(const AttachedMatrix&, MatrixPayload& attachment); // 0x59BBB0
// The new resource is nonzero and live after releasing the old one. The release callback must
// not throw or mutate either input. The native bool argument stores its low byte, not !!owner.
SA_CORE_API void AttachMatrix(AttachedMatrix&, std::uint32_t resource, const MatrixPayload& attachment,
                             std::uint8_t owner, const std::function<void(std::uint32_t)>& release); // 0x59BD10

}
