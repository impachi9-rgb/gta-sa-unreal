// Adapted from Almamu/gtasa-pc-matching, src/Game/Core/Entity.cpp/.h,
// ac29aa596db878bc989dfff109052c0ed3f5845b (GPL-3.0); also consulted
// gta-reversed@7beed6d04dc4a113dcce06e096c1d432882896de, Entity/Entity.cpp.
// docs/notes/entity_base_operations.ru.md.
/*
    Plugin-SDK file
    Authors: GTA Community. See more here
    https://github.com/DK22Pac/plugin-sdk
    Do not delete this comment block. Respect others' work!
*/
#include "EntityBaseOperations.h"
#include <cmath>
namespace sa {
void BaseEntityProcessControl() {}
void BaseEntityProcessCollision() {}
void BaseEntityProcessShift() {}
bool BaseEntityTestCollision(bool) { return false; }
void BaseEntityTeleport(Vector3, bool) {}
void BaseEntityPreCollision(std::array<std::uint8_t, 4>&) {}
std::uint8_t BaseEntityCollisionSteps(std::uint8_t&, std::uint8_t&) { return 1; }
void BaseEntityFlagToDestroy() {}
MatrixPayload* GetBaseEntityModellingMatrix(const EntityMatrixView& view) { return view.modelling; }
bool BaseEntityIsPhysical(std::uint8_t typeAndStatus) {
    const auto type = typeAndStatus & 7;
    return type > 1 && type < 5;
}
void UpdateBaseEntityRwMatrix(const EntityMatrixView& view) {
    if (!view.modelling) return;
    if (view.matrix) { UpdateRwMatrix(*view.matrix, *view.modelling); return; }
    const float cosine = static_cast<float>(std::cos(static_cast<double>(view.heading)));
    const float sine = static_cast<float>(std::sin(static_cast<double>(view.heading)));
    MatrixPayload placement;
    placement.value.right = {cosine, sine, 0.0f};
    placement.value.forward = {-sine, cosine, 0.0f};
    placement.value.up = {0.0f, 0.0f, 1.0f};
    placement.value.position = view.position;
    UpdateRwMatrix(placement, *view.modelling);
}
void SetBaseEntityModelIndex(std::uint32_t index, const std::function<void(std::uint32_t)>& setWithoutCreating,
    const std::function<void()>& createRwObject) {
    setWithoutCreating(index);
    createRwObject();
}
void UpdateBaseEntityRwFrame(const EntityMatrixView& view, const std::function<void(std::uint32_t)>& updateObjects) {
    if (view.modelling) updateObjects(view.frame);
}
}
