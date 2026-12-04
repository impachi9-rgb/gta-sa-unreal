#pragma once

#include "Collision.h"
#include "MatrixLinkLists.h"
#include <array>
#include <optional>
#include <span>

namespace sa {

struct PlaceableState {
    Vector3 position{};
    float heading{};
    std::optional<std::int32_t> matrix;
};
struct PlaceableMatrix {
    Matrix value;
    std::array<std::uint32_t, 4> metadata{};
    std::optional<std::uint32_t> attachment;
    std::uint32_t attachmentOwner{};
    std::optional<std::int32_t> placeable;
};
struct PlaceableContext {
    MatrixLinkLists& lists;
    std::span<PlaceableMatrix> matrices;
    std::span<PlaceableState> placeables;
};
// Storage/lifecycle follows MatrixLinkLists. Matrix handles are 6 + slot index;
// placeable handles are indices into placeables. Services must not throw.
// The pool must contain a free slot or an evictable dynamic (list 1) matrix.
SA_CORE_API void InitPlaceableMatrixArray(PlaceableContext&, const MatrixListServices&);
SA_CORE_API void ShutdownPlaceableMatrixArray(PlaceableContext&, const MatrixListServices&);
SA_CORE_API void AllocatePlaceableMatrix(PlaceableContext&, std::int32_t placeable);
SA_CORE_API void AllocateStaticPlaceableMatrix(PlaceableContext&, std::int32_t placeable);
SA_CORE_API void FreeStaticPlaceableMatrix(PlaceableContext&, std::int32_t placeable);
SA_CORE_API void RemovePlaceableMatrix(PlaceableContext&, std::int32_t placeable);
SA_CORE_API Matrix& GetPlaceableMatrix(PlaceableContext&, std::int32_t placeable);
// updateAttachment is required if the destination has an attached host resource.
// It receives the copied payload before any host-side flag update.
SA_CORE_API void SetPlaceableMatrix(PlaceableContext&, std::int32_t placeable,
    const PlaceableMatrix& source,
    const std::function<void(std::uint32_t, const Matrix&, const std::array<std::uint32_t, 4>&)>& updateAttachment);
SA_CORE_API const Vector3& PlaceablePosition(const PlaceableContext&, std::int32_t placeable);
SA_CORE_API void SetPlaceablePosition(PlaceableContext&, std::int32_t placeable, float x, float y, float z);
SA_CORE_API void SetPlaceablePosition(PlaceableContext&, std::int32_t placeable, const Vector3& position);
SA_CORE_API float PlaceableRoll(const PlaceableContext&, std::int32_t placeable);
SA_CORE_API bool PlaceableWithinArea(const PlaceableContext&, std::int32_t placeable,
    float x1, float y1, float x2, float y2);
SA_CORE_API bool PlaceableWithinArea(const PlaceableContext&, std::int32_t placeable,
    float x1, float y1, float z1, float x2, float y2, float z2);

}
