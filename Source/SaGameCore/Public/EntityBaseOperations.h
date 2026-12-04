#pragma once
#include "MatrixPrimitives.h"
namespace sa {
// Views are borrowed, and source/modelling may alias. Non-null modelling denotes a live RW
// object with a valid parent frame. Placement is used only without a source matrix.
struct EntityMatrixView {
    const MatrixPayload* matrix{};
    MatrixPayload* modelling{};
    Vector3 position{};
    float heading{}; // oracle covers finite principal angles [-pi, pi]
    std::uint32_t frame{}; // opaque renderer resource
};
SA_CORE_API void BaseEntityProcessControl(); // 0x403E40
SA_CORE_API void BaseEntityProcessCollision(); // 0x403E50
SA_CORE_API void BaseEntityProcessShift(); // 0x403E60
SA_CORE_API bool BaseEntityTestCollision(bool applySpeed); // 0x403E70
SA_CORE_API void BaseEntityTeleport(Vector3 position, bool clearOrientation); // 0x403E80
SA_CORE_API void BaseEntityPreCollision(std::array<std::uint8_t, 4>& flags); // 0x403E90
SA_CORE_API std::uint8_t BaseEntityCollisionSteps(std::uint8_t& full, std::uint8_t& half); // 0x403EA0
SA_CORE_API void BaseEntityFlagToDestroy(); // 0x403EB0
SA_CORE_API void UpdateBaseEntityRwMatrix(const EntityMatrixView&); // 0x446F90
SA_CORE_API MatrixPayload* GetBaseEntityModellingMatrix(const EntityMatrixView&); // 0x46A2D0
SA_CORE_API bool BaseEntityIsPhysical(std::uint8_t typeAndStatus); // 0x4DA030
// Synchronous virtual renderer bindings, in this order. The renderer owns model metadata and
// may change its own state; callbacks must not throw. Default SetModelIndexNoCreate internals
// and CreateRwObject are outside this forwarding operation.
SA_CORE_API void SetBaseEntityModelIndex(std::uint32_t index,
    const std::function<void(std::uint32_t)>& setWithoutCreating,
    const std::function<void()>& createRwObject); // 0x532AE0
SA_CORE_API void UpdateBaseEntityRwFrame(const EntityMatrixView&,
    const std::function<void(std::uint32_t)>& updateObjects); // 0x532B00
}
