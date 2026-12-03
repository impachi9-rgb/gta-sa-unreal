#pragma once

#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <cstdint>
#include <optional>

// The shadows of peds (docs/notes/ped-shadows.ru.md): the decision of CPed::PreRenderAfterTest,
// the "blob" of CShadows::StoreShadowForPedObject, CRealTimeShadowManager's pool and fade, and
// the projected quad of CShadows::StoreRealTimeShadow. Drawing (the shadow camera's raster, the
// polygons cast onto the world) belongs to the host.
namespace sa::shadows {

// CShadows::CalcPedShadowValues (0x7076C0): the quad of a ped shadow for a light direction; only
// x and y of `sun` are read. CTimeCycle::CalcColoursForPoint (0x5612AA) stores it per stored
// value from CTimeCycle::m_VectorToSun (TimeCycle::PedShadow).
SA_CORE_API PedShadowValues CalcPedShadowValues(const Vector3& sun);

// SHADOW_DEFAULT and SHADOW_INVCOLOR, the two types ped shadows are stored with. Their render
// states (CShadows::SetRenderModeForShadowType, 0x707460): 1 blends source alpha over inverse
// source alpha; 3 multiplies the frame by the inverse source colour (source blend zero).
constexpr std::uint8_t kShadowDefault = 1;
constexpr std::uint8_t kShadowInvColour = 3;

// One entry of CShadows::asShadowsStored as CShadows::StoreShadowToBeRendered (0x707390) keeps
// it; the texture is shad_ped for the blob and the shadow's own raster for a real-time one.
struct StoredShadow {
    std::uint8_t type{};
    bool realTime{};
    Vector3 position{};
    float frontX{}, frontY{}, sideX{}, sideY{};
    std::int16_t intensity{};
    std::uint8_t red{}, green{}, blue{};
    float zDistance{};
    bool drawOnWater{};
    float scale{};
    bool drawOnBuildings{};
};

// What CShadows::StoreShadowForPedObject (0x707B40) reads.
struct PedObjectShadowInputs {
    Vector3 rootBone{};          // CPed::GetBonePosition(BONE_ROOT)
    Vector3 camera{};            // TheCamera's position
    bool isPlayer{};             // FindPlayerPed(-1) is this ped
    // TheCamera.IsSphereVisible(ped position, 2.0) (0x420D40), read only for other peds.
    bool sphereVisible{};
    std::int16_t shadowStrength{};  // CTimeCycle::m_CurrentColours.m_nShadowStrength
    PedShadowValues values{};       // the time cycle's of this stored value
};
SA_CORE_API std::optional<StoredShadow> StoreShadowForPedObject(const PedObjectShadowInputs& in);

// The frame of CRealTimeShadow::m_pLight after CRealTimeShadow::SetLightProperties (0x705900)
// with the angles StoreRealTimeShadow (0x707E09) takes from the vector to the sun: RwFrameRotate
// about y by atan2(-x, -y), then post-concatenated about x by -90 degrees. CShadowCamera::SetLight
// gives the shadow camera this frame: it looks along `at` (the sun's bearing, level) with `up`
// pointing down.
struct ShadowLightFrame {
    Vector3 right{}, up{}, at{};
};
SA_CORE_API ShadowLightFrame RealTimeShadowLight(const Vector3& vectorToSun);

// What CShadows::StoreRealTimeShadow (0x707CA0) reads.
struct RealTimeShadowInputs {
    // The owner's matrix position, or for a ped CPed::GetBonePosition(BONE_ROOT).
    Vector3 position{};
    Vector3 camera{};
    bool isPlayer{};
    // TheCamera.IsSphereVisible(position, 2.0), read only for other peds.
    bool sphereVisible{};
    std::int16_t shadowStrength{};
    std::int8_t fade{};             // CRealTimeShadow::m_nIntensity, 0..100
    Vector3 vectorToSun{};
};
// `light`, when given, receives the light frame (the host's shadow camera) whether or not a
// shadow is stored.
SA_CORE_API std::optional<StoredShadow> StoreRealTimeShadow(const RealTimeShadowInputs& in,
                                                            ShadowLightFrame* light = nullptr);

// CPed::PreRenderAfterTest from 0x5E66D8: which shadow a ped asks for this frame.
struct PedPreRenderInputs {
    bool visible{};                   // m_bIsVisible
    std::int16_t shadowStrength{};
    std::int32_t fxQuality{};         // g_fx.GetFxQuality(): 0 low .. 3 very high
    bool isPlayer1{};                 // m_nPedType == PED_TYPE_PLAYER1
    bool inVehicle{};                 // bInVehicle
    // In a vehicle: TASK_COMPLEX_LEAVE_CAR or TASK_COMPLEX_DRAG_PED_FROM_CAR is active.
    bool leavingCar{};
    // On foot: TASK_COMPLEX_ENTER_CAR_AS_DRIVER is active, and its target car if any.
    bool enteringCarAsDriver{};
    bool enterTargetCar{};
    std::int32_t enterTargetSubType{};
    bool vehicle{};                   // m_pVehicle is set
    std::int32_t vehicleSubType{};    // m_pVehicle->m_nVehicleSubType
    Vector3 rootBone{};               // GetBonePosition(BONE_ROOT)
    Vector3 camera{};
    bool submerged{};                 // physicalFlags.bSubmergedInWater
    bool alive{};                     // CPed::IsAlive
    float positionZ{};                // GetPosition().z
    float spine1Z{};                  // GetBonePosition(BONE_SPINE1).z
    bool ducking{};                   // bIsDucking
};
struct PedPreRenderShadow {
    // CRealTimeShadowManager::DoShadowThisFrame(ped) is called.
    bool realTimeRequested{};
    // StoreShadowForPedObject runs, after the request, when the ped holds no real-time shadow.
    bool blobUnlessRealTime{};
    // StoreShadowForPedObject runs whatever the ped holds (the path below very high quality,
    // which reads no m_pShadowData).
    bool blob{};
};
SA_CORE_API PedPreRenderShadow PedPreRenderShadowRequest(const PedPreRenderInputs& in);
// The vehicle part of that request (0x5E6789..0x5E6864): a ped in a vehicle (bInVehicle), or on
// its way to a driver's seat (TASK_COMPLEX_ENTER_CAR_AS_DRIVER), keeps a real-time shadow only
// on a BMX, a bike or a quad (subtypes 10, 9 and 2, 0x5E681B). Reads inVehicle, vehicle, vehicleSubType,
// enteringCarAsDriver, enterTargetCar and enterTargetSubType. The host also turns the ped's
// Unreal shadow off with it under the Unreal sun (bug 343, docs/notes/ped-shadows.ru.md).
SA_CORE_API bool PedVehicleAllowsShadow(const PedPreRenderInputs& in);

// CRealTimeShadowManager (0xC40350): sixteen shadows, the first kept for the player. Owners are
// the host's ped handles (CPhysical* there); -1 is free. CPhysical::m_pShadowData is the slot
// whose owner is the ped.
class SA_CORE_API RealTimeShadowManager {
public:
    static constexpr int kShadows = 16;
    struct Slot {
        std::int32_t owner{-1};
        bool renderedThisFrame{};   // m_bRenderedThisFrame
        std::int8_t intensity{};    // m_nIntensity, the fade 0..100
    };

    // The slot the owner holds, or -1 (m_pShadowData).
    int SlotOf(std::int32_t owner) const;
    const Slot& At(int slot) const { return slots_[static_cast<std::size_t>(slot)]; }

    // GetRealTimeShadow's test of the focus player's vehicle (0x7069BC): its move speed
    // squared, (x^2 + y^2) + z^2, above 0.09.
    static bool DrivingFast(const Vector3& moveSpeed);
    // CRealTimeShadowManager::DoShadowThisFrame (0x706BA0) for an entity of the given kind.
    // `focusPlayerDrivingFast`: the player in focus is in a vehicle whose move speed squared
    // exceeds 0.09 (GetRealTimeShadow, 0x706970).
    void DoShadowThisFrame(std::int32_t owner, bool isPed, bool isPlayer1, std::int32_t fxQuality,
                           bool focusPlayerDrivingFast);
    // CRealTimeShadowManager::ReturnRealTimeShadow (0x705B30), when the owner is deleted.
    void ReturnRealTimeShadow(std::int32_t owner);

    // CRealTimeShadowManager::Update (0x706AB0) without the drawing: every held slot's fade
    // steps by 3 towards 100 (rendered this frame) or 0, a slot at 0 is freed, and `store`
    // is called for each slot still visible, in slot order. Then the rendered flags clear.
    template <typename Store>
    void Update(Store&& store) {
        for (int i = 0; i < kShadows; ++i) {
            Slot& slot = slots_[static_cast<std::size_t>(i)];
            if (slot.owner < 0) {
                continue;
            }
            StepFade(slot);
            if (slot.intensity == 0) {
                slot.owner = -1;
            } else {
                store(i, slot);
            }
        }
        for (Slot& slot : slots_) {
            slot.renderedThisFrame = false;
        }
    }

private:
    static void StepFade(Slot& slot);
    std::array<Slot, kShadows> slots_{};
};

}
