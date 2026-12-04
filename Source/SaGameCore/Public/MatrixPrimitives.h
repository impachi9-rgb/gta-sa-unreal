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

}
