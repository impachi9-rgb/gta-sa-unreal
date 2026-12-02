#include "DummyLifecycle.h"

namespace sa {

// CDummy::CDummy, 0x532540, after CEntity initialization (0x532A90).
void InitializeDummy(DummyEntityState& dummy, const DummyLifecycleServices& services) {
    services.initializeEntity(dummy);
    dummy.typeStatus = static_cast<std::uint8_t>((dummy.typeStatus & 0xFDu) | 5u);
}

// CDummy::IsDummyPointerValid, 0x532730: inclusive upper bound and no
// occupancy test. The host resolves the original pointer into a signed slot.
bool IsDummySlotValid(std::optional<std::int32_t> resolvedSlot, std::int32_t poolSize) {
    return resolvedSlot && *resolvedSlot >= 0 && *resolvedSlot <= poolSize;
}

// CDummyObject::CDummyObject, 0x59EA00. Its extra vtable store is host metadata.
void InitializeDummyObject(DummyEntityState& dummy, const DummyLifecycleServices& services) {
    InitializeDummy(dummy, services);
}

// CDummyObject::CDummyObject(CObject*), 0x59EA20.
void CreateDummyFromObject(DummyEntityState& dummy, DummyEntityState& object,
    const DummyLifecycleServices& services) {
    InitializeDummy(dummy, services);
    services.setModel(dummy, object.model);
    if (object.renderObject) services.attachRender(dummy, object.renderObject, true);
    services.detachRender(object);
    dummy.ipl = object.ipl;
    dummy.area = object.area;
    services.registerIpl(dummy.ipl, dummy);
}

// CDummyObject::UpdateFromObject, 0x59EB70.
void UpdateDummyFromObject(DummyEntityState& dummy, DummyEntityState& object,
    const DummyLifecycleServices& services) {
    dummy.flags |= 0x81u;
    object.flags |= 0x2000u;
    services.attachRender(dummy, object.renderObject, false);
    // Cleared unconditionally, even if it was set before the call.
    object.flags &= ~0x2000u;
    if (dummy.renderObject) {
        if (dummy.hasMatrix) services.copyMatrix(dummy, *dummy.renderObject);
        else services.copySimpleTransform(dummy, *dummy.renderObject);
    }
    services.detachRender(object);
    if (object.ipl != 0 && services.iplCopiesFlags(object.ipl)) {
        dummy.flags = (dummy.flags & ~0x281u) | (object.flags & 0x281u);
    }
    dummy.referenceChain = object.referenceChain;
    object.referenceChain.reset();
}

} // namespace sa
