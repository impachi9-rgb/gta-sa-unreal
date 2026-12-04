// Adapted from Almamu/gtasa-pc-matching b9840f3f9d4783aeb12f178732f70dabe4159495,
// src/Game/Core/Placeable.cpp and Placeable.h (GPL-3.0). Also consulted gta-reversed
// 7beed6d04dc4a113dcce06e096c1d432882896de, source/game_sa/Entity/Placeable.cpp:
/*
    Plugin-SDK file
    Authors: GTA Community. See more here
    https://github.com/DK22Pac/plugin-sdk
    Do not delete this comment block. Respect others' work!
*/
#include "Placeable.h"
#include "PedPhysicsInternal.h"
#include "Placement.h"
#include <cassert>
#include <cmath>
#include <utility>

namespace sa {
namespace {
PlaceableMatrix& Slot(PlaceableContext& context, std::int32_t matrix) {
    assert(matrix >= 6 && static_cast<std::size_t>(matrix - 6) < context.matrices.size());
    return context.matrices[static_cast<std::size_t>(matrix - 6)];
}
const PlaceableMatrix& Slot(const PlaceableContext& context, std::int32_t matrix) {
    assert(matrix >= 6 && static_cast<std::size_t>(matrix - 6) < context.matrices.size());
    return context.matrices[static_cast<std::size_t>(matrix - 6)];
}
void Collapse(PlaceableState& state, const Matrix& matrix) {
    state.position = matrix.position;
    state.heading = static_cast<float>(std::atan2(-static_cast<double>(matrix.forward.x),
                                                static_cast<double>(matrix.forward.y)));
}
std::int32_t Take(PlaceableContext& context, bool isStatic) {
    auto matrix = isStatic ? AddMatrixToList2(context.lists) : AddMatrixToList1(context.lists);
    if (!matrix) {
        const auto victim = context.lists.sentinels[1].previous;
        assert(victim >= 6 && Slot(context, victim).placeable);
        RemovePlaceableMatrix(context, *Slot(context, victim).placeable);
        matrix = isStatic ? AddMatrixToList2(context.lists) : AddMatrixToList1(context.lists);
    }
    assert(matrix);
    return *matrix;
}
}

// CPlaceable::InitMatrixArray, 0x54F3A0: the native count is always 900.
void InitPlaceableMatrixArray(PlaceableContext& context, const MatrixListServices& services) {
    assert(context.matrices.size() >= 900);
    InitializeMatrixLists(context.lists, 900, services);
}
// CPlaceable::ShutdownMatrixArray, 0x54EFD0: original reverse destructor order.
void ShutdownPlaceableMatrixArray(PlaceableContext& context, const MatrixListServices& services) {
    ShutdownMatrixLists(context.lists, services);
}
// CPlaceable::AllocateMatrix, 0x54F560: allocation leaves matrix payload intact.
void AllocatePlaceableMatrix(PlaceableContext& context, std::int32_t placeable) {
    auto& state = context.placeables[placeable];
    if (state.matrix) return;
    const auto matrix = Take(context, false);
    Slot(context, matrix).placeable = placeable;
    state.matrix = matrix;
}
// CPlaceable::AllocateStaticMatrix, 0x54F4C0: promotion prepends even an existing static matrix.
void AllocateStaticPlaceableMatrix(PlaceableContext& context, std::int32_t placeable) {
    auto& state = context.placeables[placeable];
    if (state.matrix) {
        MoveMatrixToList2(context.lists, *state.matrix);
        return;
    }
    const auto matrix = Take(context, true);
    Slot(context, matrix).placeable = placeable;
    state.matrix = matrix;
}
// CPlaceable::FreeStaticMatrix, 0x54F010: demotes to dynamic without clearing ownership.
void FreeStaticPlaceableMatrix(PlaceableContext& context, std::int32_t placeable) {
    MoveMatrixToList1(context.lists, *context.placeables[placeable].matrix);
}
// CPlaceable::RemoveMatrix, 0x54F3B0: collapse, clear both owners, then prepend to free.
void RemovePlaceableMatrix(PlaceableContext& context, std::int32_t placeable) {
    auto& state = context.placeables[placeable];
    const auto matrix = *state.matrix;
    auto& slot = Slot(context, matrix);
    Collapse(state, slot.value);
    state.matrix.reset();
    slot.placeable.reset();
    MoveMatrixToFreeList(context.lists, matrix);
}
// CPlaceable::GetMatrix, 0x411990; CSimpleTransform::UpdateMatrix, 0x54F1B0.
Matrix& GetPlaceableMatrix(PlaceableContext& context, std::int32_t placeable) {
    auto& state = context.placeables[placeable];
    if (!state.matrix) {
        AllocatePlaceableMatrix(context, placeable);
        auto& matrix = Slot(context, *state.matrix).value;
        matrix = RotateZOnly(state.heading);
        matrix.position = state.position;
    }
    return Slot(context, *state.matrix).value;
}
// CPlaceable::SetMatrix, 0x54F610; CMatrix::operator=, 0x59BBC0.
void SetPlaceableMatrix(PlaceableContext& context, std::int32_t placeable,
    const PlaceableMatrix& source,
    const std::function<void(std::uint32_t, const Matrix&, const std::array<std::uint32_t, 4>&)>& updateAttachment) {
    auto& state = context.placeables[placeable];
    if (!state.matrix) {
        if (source.value.up.z == 1.0f) {
            Collapse(state, source.value);
            return;
        }
        AllocatePlaceableMatrix(context, placeable);
    }
    auto& destination = Slot(context, *state.matrix);
    destination.value = source.value;
    destination.metadata = source.metadata;
    if (destination.attachment) updateAttachment(*destination.attachment, destination.value, destination.metadata);
}
const Vector3& PlaceablePosition(const PlaceableContext& context, std::int32_t placeable) {
    const auto& state = context.placeables[placeable];
    return state.matrix ? Slot(context, *state.matrix).value.position : state.position;
}
// CPlaceable::SetPosn(float,float,float), 0x420B80 -> 0x1566E30 (plain stores, no protection helper).
void SetPlaceablePosition(PlaceableContext& context, std::int32_t placeable, float x, float y, float z) {
    auto& state = context.placeables[placeable];
    auto& position = state.matrix ? Slot(context, *state.matrix).value.position : state.position;
    position = {x, y, z};
}
// CPlaceable::SetPosn(CVector const&), 0x4241C0: loads all components before stores.
void SetPlaceablePosition(PlaceableContext& context, std::int32_t placeable, const Vector3& input) {
    const Vector3 loaded{input.x, input.y, input.z};
    SetPlaceablePosition(context, placeable, loaded.x, loaded.y, loaded.z);
}
// CPlaceable::GetRoll, 0x420B30: FSQRT is required (gta-reversed omits it).
float PlaceableRoll(const PlaceableContext& context, std::int32_t placeable) {
    const auto matrix = context.placeables[placeable].matrix;
    if (!matrix) return 0.0f;
    const auto& value = Slot(context, *matrix).value;
    // Every arithmetic instruction rounds the mantissa to 24 bits, but no dword
    // store narrows its exponent before FPATAN (FSTP ST(2) copies a register).
    const double x = value.right.x;
    const double y = value.right.y;
    const double x2 = pedphys::Round24(x * x);
    const double y2 = pedphys::Round24(y * y);
    double magnitude = pedphys::Round24(std::sqrt(pedphys::Round24(x2 + y2)));
    if (value.up.z < 0.0f) magnitude = pedphys::Round24(magnitude * -1.0f);
    return static_cast<float>(std::atan2(static_cast<double>(value.right.z), magnitude));
}
// CPlaceable::IsWithinArea(float,float,float,float), 0x54F200.
bool PlaceableWithinArea(const PlaceableContext& context, std::int32_t placeable,
    float x1, float y1, float x2, float y2) {
    const auto position = PlaceablePosition(context, placeable);
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    return position.x >= x1 && position.x <= x2 && position.y >= y1 && position.y <= y2;
}
// CPlaceable::IsWithinArea(float,float,float,float,float,float), 0x54F2B0.
bool PlaceableWithinArea(const PlaceableContext& context, std::int32_t placeable,
    float x1, float y1, float z1, float x2, float y2, float z2) {
    const auto position = PlaceablePosition(context, placeable);
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    if (z1 > z2) std::swap(z1, z2);
    return position.x >= x1 && position.x <= x2 && position.y >= y1 && position.y <= y2
        && position.z >= z1 && position.z <= z2;
}

}
