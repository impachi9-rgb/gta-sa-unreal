#pragma once

#include "MatrixPrimitives.h"
#include <array>
#include <cstdint>
#include <functional>

namespace sa {

// Keep the object at a stable address while its relatedDummy slot is registered by the host.
struct ObjectBaseState {
    std::uint32_t handle{}, relatedDummy{}, remapTexture{}, flags{}, physicalFlags{};
    std::uint8_t createdBy{};
    std::int16_t parentModel{-1}, remapTxd{-1};
    std::array<std::uint8_t, 4> colours{};
};
struct ObjectRopeState { float height{}; std::uint32_t carriedObject{}; };
struct ObjectRenderState { std::uint32_t remapTexture{}; };

// Required services are synchronous and nonthrowing. Handles refer to live host resources.
// Reference services retain resources; they do not release the old model, dummy or texture.
// registerDummy receives the live slot after assignment and may register it for invalidation.
// resolveRope requires a live matching rope, as do the original wrappers.
// Renderer services act on the object bound by the host's service context.
struct ObjectBaseServices {
    std::function<void()> createRwObject, renderEntity, removePointLights, setAmbient, deactivateDirectional;
    std::function<void(std::int32_t, const std::array<std::uint8_t, 4>&)> setVehicleColours;
    std::function<void(std::uint32_t, std::uint32_t&)> registerDummy;
    std::function<void(std::int32_t)> addModelReference, addTextureReference;
    std::function<ObjectRopeState&(std::uint32_t)> resolveRope;
};

SA_CORE_API void RemoveObjectLighting(const ObjectBaseState&, std::uint8_t reset, const ObjectBaseServices&); // 0x553E10
SA_CORE_API void CreateObjectRwObject(const ObjectBaseServices&); // 0x59F110
SA_CORE_API bool CanDeleteObject(std::uint8_t createdBy); // 0x59F120
SA_CORE_API void SetObjectRelatedDummy(ObjectBaseState&, std::uint32_t dummy, const ObjectBaseServices&); // 0x59F160
SA_CORE_API void RenderObject(const ObjectBaseState&, ObjectRenderState&, const ObjectBaseServices&); // 0x59F180
// Finite right vectors and principal angles [-pi, pi] are covered by the executable proof.
SA_CORE_API void SetObjectTrainCrossingMatrix(MatrixPayload&, float angle); // 0x59F200
SA_CORE_API bool CanTargetObject(std::uint32_t flags); // 0x59F320
SA_CORE_API void ReferenceObjectModel(ObjectBaseState&, std::int32_t model, const ObjectBaseServices&); // 0x59F330
SA_CORE_API void SetObjectRemapTexture(ObjectBaseState&, std::uint32_t texture, std::int32_t txd, const ObjectBaseServices&); // 0x59F350
SA_CORE_API float GetObjectRopeHeight(const ObjectBaseState&, const ObjectBaseServices&); // 0x59F380
SA_CORE_API void SetObjectRopeHeight(const ObjectBaseState&, float height, const ObjectBaseServices&); // 0x59F3A0
SA_CORE_API std::uint32_t GetObjectCarriedWithRope(const ObjectBaseState&, const ObjectBaseServices&); // 0x59F3C0

} // namespace sa
