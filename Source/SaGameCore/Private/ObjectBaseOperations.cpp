// Adapted from Almamu/gtasa-pc-matching (GPL-3.0), ac29aa596db878bc989dfff109052c0ed3f5845b,
// src/Game/Objects/Object.cpp and src/Game/Core/Renderer.cpp. Also consulted gta-reversed,
// 7beed6d04dc4a113dcce06e096c1d432882896de, source/game_sa/Entity/Object/Object.cpp:
/*
    Plugin-SDK file
    Authors: GTA Community. See more here
    https://github.com/DK22Pac/plugin-sdk
    Do not delete this comment block. Respect others' work!
*/
#include "ObjectBaseOperations.h"
#include <bit>
#include <cmath>

namespace sa {

void RemoveObjectLighting(const ObjectBaseState& object, std::uint8_t reset, const ObjectBaseServices& services) {
    // CObject::RemoveLighting, 0x553E10.
    if (reset == 0) return;
    if ((object.physicalFlags & 0x20000000u) == 0) services.removePointLights();
    services.setAmbient();
    services.deactivateDirectional();
}
void CreateObjectRwObject(const ObjectBaseServices& services) { // 0x59F110
    services.createRwObject();
}
bool CanDeleteObject(std::uint8_t createdBy) { // 0x59F120
    return createdBy != 2 && createdBy != 4 && createdBy != 5 && createdBy != 6;
}
void SetObjectRelatedDummy(ObjectBaseState& object, std::uint32_t dummy, const ObjectBaseServices& services) { // 0x59F160
    object.relatedDummy = dummy;
    services.registerDummy(dummy, object.relatedDummy);
}
void RenderObject(const ObjectBaseState& object, ObjectRenderState& renderer, const ObjectBaseServices& services) { // 0x59F180
    if ((object.flags & 0x02000000u) != 0) return;
    if (object.parentModel != -1 && object.createdBy == 3 && (object.flags & 0x80u) != 0) {
        renderer.remapTexture = object.remapTexture;
        services.setVehicleColours(object.parentModel, object.colours);
    }
    services.renderEntity();
}
namespace {
Vector3 CrossObjectVectors(Vector3 a, Vector3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
std::int16_t LowSignedWord(std::int32_t value) {
    return std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(value));
}
}
void SetObjectTrainCrossingMatrix(MatrixPayload& matrix, float angle) { // 0x59F200
    const Vector3 vertical{0.0f, 0.0f, 1.0f};
    const auto tangent = CrossObjectVectors(vertical, matrix.value.right);
    // FCOS stays in the x87 register until each product is rounded to float32.
    const double cosine = std::cos(static_cast<double>(angle));
    const float sine = static_cast<float>(std::sin(static_cast<double>(angle)));
    const Vector3 scaled{static_cast<float>(tangent.x * cosine), static_cast<float>(tangent.y * cosine),
        static_cast<float>(tangent.z * cosine)};
    const Vector3 forward{0.0f * sine + scaled.x, 0.0f * sine + scaled.y, sine + scaled.z};
    matrix.value.up = CrossObjectVectors(matrix.value.right, forward);
    matrix.value.forward = forward;
}
bool CanTargetObject(std::uint32_t flags) { return (flags & 0x200u) != 0; } // 0x59F320
void ReferenceObjectModel(ObjectBaseState& object, std::int32_t model, const ObjectBaseServices& services) { // 0x59F330
    object.parentModel = LowSignedWord(model);
    services.addModelReference(model);
}
void SetObjectRemapTexture(ObjectBaseState& object, std::uint32_t texture, std::int32_t txd,
                          const ObjectBaseServices& services) { // 0x59F350
    object.remapTexture = texture;
    object.remapTxd = LowSignedWord(txd);
    if (txd != -1) services.addTextureReference(txd);
}
float GetObjectRopeHeight(const ObjectBaseState& object, const ObjectBaseServices& services) { // 0x59F380
    return services.resolveRope(object.handle).height;
}
void SetObjectRopeHeight(const ObjectBaseState& object, float height, const ObjectBaseServices& services) { // 0x59F3A0
    services.resolveRope(object.handle).height = height;
}
std::uint32_t GetObjectCarriedWithRope(const ObjectBaseState& object, const ObjectBaseServices& services) { // 0x59F3C0
    return services.resolveRope(object.handle).carriedObject;
}
} // namespace sa
