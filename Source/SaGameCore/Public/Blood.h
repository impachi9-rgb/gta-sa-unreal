#pragma once

// Blood (docs/notes/blood.ru.md): Fx_c::AddBlood's particles and stains on the ground, the pool
// CTaskSimpleDead leaves under a dead ped, and the CShadows lists that hold the stains.
// gta_sa.exe 1.0 US is the reference; gta-reversed only names things.

#include "Fx.h"
#include "PedPhysics.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>

namespace sa {

// CShadows' shadow types (eShadowType).
namespace shadow_type {
constexpr std::uint8_t None = 0;
constexpr std::uint8_t Default = 1;   // SHADOW_DEFAULT: SRCALPHA / INVSRCALPHA, the colour at the intensity
constexpr std::uint8_t Additive = 2;  // SHADOW_ADDITIVE: ONE / ONE (light pools)
}

// The textures a shadow is drawn with; the host maps them to its own.
namespace shadow_texture {
constexpr std::int32_t BloodPool = 1; // gpBloodPoolTex (0xC40400, "bloodpool_64")
}

// A shadow as CShadows::StoreStaticShadow (0x70BA00) takes it. id tells the sources apart (the
// executable's is an address: the permanent shadow's or the task's).
struct StaticShadowStore {
    std::uint64_t id{};
    std::uint8_t type{};
    std::int32_t texture{};
    Vector3 position{};
    float frontX{}, frontY{}, sideX{}, sideY{};
    std::int16_t intensity{};
    std::uint8_t red{}, green{}, blue{};
    float zDistance{}, scale{}, drawDistance{};
    bool temporary{};
    float upDistance{};
};

// StoreStaticShadow's distance part (0x70BA00..0x70BB18): false when the shadow is farther than
// drawDistance from the camera in 2D (the executable then returns true without storing it);
// otherwise the intensity and colour fade over the last quarter of the distance.
SA_CORE_API bool FadeStaticShadow(StaticShadowStore& shadow, const Vector3& camera);

// CShadows::aStaticShadows (0xC4A030, 48 of 0x40 bytes): the shadows projected on the ground,
// kept by the id of their source while it stores them again.
class SA_CORE_API StaticShadows {
public:
    static constexpr std::int32_t kCount = 48;
    struct Slot {
        StaticShadowStore shadow;
        bool used{};             // m_pPolyBunch != nullptr
        std::uint32_t time{};    // +0x08: the last store
        bool rendered{};         // +0x3A: stored since the last UpdateStaticShadows
    };

    // CShadows::GeneratePolysForStaticShadow (0x70B730): true when the shadow lies on any
    // polygon of the buildings' collision. The host's (the polygons are its drawing).
    std::function<bool(std::int32_t slot, const StaticShadowStore&)> generatePolys;

    // CShadows::StoreStaticShadow (0x70BA00): true unless a new or moved shadow lies on nothing.
    bool Store(const StaticShadowStore& shadow, const Vector3& camera, std::uint32_t timeInMilliseconds);
    // CShadows::UpdateStaticShadows (0x707F40, after the frame is drawn): the shadows not stored
    // since the last call are freed; a temporary one stays five seconds after its last store.
    void Update(std::uint32_t timeInMilliseconds);

    std::array<Slot, kCount> slots{};
};

// One of CShadows::aPermanentShadows (0xC4AC30, 48 of 0x38 bytes).
struct PermanentShadow {
    Vector3 position{};           // +0x00
    float frontX{}, frontY{};     // +0x0C
    float sideX{}, sideY{};       // +0x14
    float zDistance{};            // +0x1C
    float scale{};                // +0x20
    std::uint32_t creationTime{}; // +0x24
    std::uint32_t lifeTime{};     // +0x28
    std::int32_t texture{};       // +0x2C
    std::int16_t intensity{};     // +0x30
    std::uint8_t type{};          // +0x32, 0 free
    std::uint8_t red{}, green{}, blue{}; // +0x33
};

class SA_CORE_API PermanentShadows {
public:
    static constexpr std::int32_t kCount = 48;

    // CShadows::AddPermanentShadow (0x706F60): the first free slot; when none is free the
    // oldest one smaller than 0.5 m each way is replaced; otherwise nothing.
    void Add(std::uint8_t type, std::int32_t texture, const Vector3& position, float frontX, float frontY, float sideX,
             float sideY, std::int16_t intensity, std::uint8_t red, std::uint8_t green, std::uint8_t blue,
             float zDistance, std::uint32_t lifeTime, float scale, std::uint32_t timeInMilliseconds);

    // CShadows::UpdatePermanentShadows (0x70C950, CGame::Process) for the shadows this port
    // creates: each one past its life is freed; the others are stored for this frame (the last
    // quarter of the life fades), and one that lies on nothing is freed. The petrol trail types
    // (4..8, CFireManager) are not created by the port.
    void Update(std::uint32_t timeInMilliseconds, const Vector3& camera, StaticShadows& stored);

    std::array<PermanentShadow, kCount> shadows{};
};

// What Fx_c::AddBlood (0x49EB00) asks of the game.
struct BloodWorld {
    bool blood{true};                       // CLocalisation::Blood
    Vector3 camera{};                       // TheCamera's position
    std::uint32_t timeInMilliseconds{};     // CTimer::m_snTimeInMilliseconds
    std::function<std::int32_t()> rand;     // CRT rand, 0..0x7FFF
    // Fx_c::m_fxSysBlood->AddParticle(point, velocity, 0, mult, -1, brightness, 0.6, false):
    // fx::Manager::AddParticle on the prt_blood system, which takes a rand first.
    std::function<void(const Vector3& point, const Vector3& velocity, const fx::ParticleMult& mult, float brightness)>
        addParticle;
    PermanentShadows* shadows{};
};

// Fx_c (0xA9AE00): m_nBloodPoolsCount (+0x50).
struct BloodState {
    std::uint32_t bloodPoolsCount{};
};

// Fx_c::AddBlood (0x49EB00): count particles of prt_blood at the point flying along the
// direction, within 25 m of the camera; two calls in eight leave a stain on the ground near it.
SA_CORE_API void AddBlood(BloodState& state, const Vector3& point, const Vector3& direction, std::int32_t count,
                          float brightness, BloodWorld& world);

// CTaskSimpleDead's death time (+0x08) and flags (+0x0C) that its blood reads.
struct DeadPedBlood {
    std::uint32_t deathTime{};
    bool drowned{};              // bit 2
    bool poolDone{};             // bit 4: the pool is down (or the ped lies in water)
    bool firstFrame{true};       // bit 1
    bool wasStanding{};          // standing or was on the first frame (the slope IK, not ported)
};

// CTaskSimpleDead::ProcessPed's body (0x630600..0x630858, 0x630EB2..0x630EF8): on the first frame
// PEDSTATE_DEAD and health 0; a body that lies on the ground (not on a vehicle or object) and is
// not the target of a player loses bUsesCollision, so the living walk through it and nothing
// pushes it; while it is not drowned its move speed is zeroed every frame (bIsStanding and
// bWasStanding are cleared instead for a drowned one). targetedByPlayer is
// CPlayerPed::m_pPlayerTargettedPed of either player. The drowned body's GETUP blend
// (0x6307C9), the weapon pickups and CEventDeadPed are the host's or not ported.
SA_CORE_API void ProcessDeadPedBody(DeadPedBlood& task, PedPhysicsState& ped, bool targetedByPlayer);

// CTaskSimpleDead::ProcessPed's blood (0x630932..0x630AB2): two seconds after the death a pool
// grows under the ped for five seconds (a static shadow stored each frame), then stays as a
// permanent shadow for 40 s. A ped under water gets none: waterLevel is
// CWaterLevel::GetWaterLevelNoWaves, asked on the first frame past the two seconds.
// CPed::DeadPedMakesTyresBloody and the bloody tyres of nearby cars are not ported.
SA_CORE_API void ProcessDeadPedBlood(DeadPedBlood& task, std::uint64_t id, const Vector3& position,
                                     std::uint32_t timeInMilliseconds, std::uint32_t previousTimeInMilliseconds,
                                     bool blood, const std::function<bool(const Vector3&, float&)>& waterLevel,
                                     PermanentShadows& shadows, const Vector3& camera, StaticShadows& stored);

// Bloody footprints (docs/notes/blood.ru.md, "Кровавые следы"). The ped's bDoBloodyFootprints is
// PedFlag::kDoBloodyFootprints (+0x46C bit 28) and their count is PedPhysicsState::deathTime
// (+0x750, a union with m_nDeathTime in the executable).

// CTaskSimpleDead::ProcessPed (0x630939..0x630D1B): every ped of the dead ped's CPedScanner list
// (its sixteen nearest, holes allowed) closer to the body than the pool's radius gets bloody
// feet: bDoBloodyFootprints and a count of 200. The radius is 0 for two seconds after the death,
// then grows 0.15 m a second to 0.75 m (and stays there while the body lies). Nothing without
// CLocalisation::Blood or for a drowned body.
SA_CORE_API void MarkBloodyFootprints(const DeadPedBlood& task, const Vector3& body, std::uint32_t timeInMilliseconds,
                                      bool blood, std::span<PedPhysicsState* const> scanned);

// The head of CPed::PlayFootSteps (0x5E585D..0x5E588E), every frame of a ped's control: a count
// below 300 runs down by one; at zero the bloody feet are gone.
SA_CORE_API void TickBloodyFootprints(PedPhysicsState& ped);

// CPed::DoFootLanded's blood (0x5E5380..0x5E54FA): a foot that lands (CPed::PlayFootSteps) leaves
// a 3 s stain 0.2 m ahead of the foot bone and 0.1 m below it, and costs 20 of the count.
// footBone is the bone's position (BONE_L_FOOT 43 for the left, BONE_R_FOOT 53 for the right);
// prerendered is CPed's bCalledPreRender with CEntity's bOffscreen clear (the function's gate).
SA_CORE_API void BloodyFootprint(PedPhysicsState& ped, const Vector3& footBone, bool prerendered, bool blood,
                                 PermanentShadows& shadows, std::uint32_t timeInMilliseconds);

// CTaskSimpleJump::Launch's blood (0x679D63..0x67A00E): both feet (PED_NODE_LEFT_FOOT, then
// RIGHT_FOOT) leave a red stain at once; the count loses 40.
SA_CORE_API void JumpBloodyFootprints(PedPhysicsState& ped, const Vector3& leftFoot, const Vector3& rightFoot, bool blood,
                                      PermanentShadows& shadows, std::uint32_t timeInMilliseconds);

// CShadows::AffectColourWithLighting (0x707850), RenderStaticShadows' colour of a shadow:
// lighting is the CColLighting byte (day in the low nibble, night in the high one) the shadow's
// polygons were cast on; dnBalance is CCustomBuildingDNPipeline::m_fDNBalanceParam (1 night).
// Type 2 keeps the colour; the others scale it by min((1 - dn) * 0.6 + 0.4,
// (day / 30 * (1 - dn) + night / 30 * dn) * 0.7 + 0.3), truncated to bytes.
SA_CORE_API void AffectColourWithLighting(std::uint8_t type, std::uint8_t lighting, float dnBalance, std::uint8_t red,
                                          std::uint8_t green, std::uint8_t blue, std::uint8_t& outRed,
                                          std::uint8_t& outGreen, std::uint8_t& outBlue);

}
