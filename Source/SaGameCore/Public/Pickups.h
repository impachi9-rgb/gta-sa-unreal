#pragma once

#include "PedWeapons.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

// CPickups and CPickup as gta_sa.exe 1.0 US runs them: the pool of 620 pickups (0x9788C0, 0x20
// bytes each), GenerateNewOne (0x456F20), GenerateNewOne_WeaponType (0x457380), CPickup::Update
// (0x457410), CPickups::Update (0x458DE0), CPickup::Remove (0x4556C0), RemovePickUp (0x4573D0),
// IsPickUpPickedUp (0x454B40), GivePlayerGoodiesWithPickUpMI (0x4564F0), ExtractAmmoFromPickup
// (0x454BE0), the state part of GiveUsAPickUpObject (0x4567E0), PickUpShouldBeInvisible
// (0x454D20), IsVisible (0x454C70), WeaponForModel (0x454AE0), CreateSomeMoney (0x458970) and
// the pool maintenance calls. On the player's side: CPlayerPed::DoesPlayerWantNewWeapon
// (0x609710), CPed::GiveDelayedWeapon (0x5E89B0) with its model wait (0x5E8910) and
// CPed::GrantAmmo (0x5DF220). docs/notes/pickups.ru.md lists the addresses, where the executable
// differs from gta-reversed and what is left out.
namespace sa {

// ePickupType.
namespace pickup_type {
inline constexpr std::uint8_t None = 0, InShop = 1, OnStreet = 2, Once = 3, OnceTimeout = 4, OnceTimeoutSlow = 5,
    Collectable1 = 6, InShopOutOfStock = 7, Money = 8, MineInactive = 9, MineArmed = 10, NauticalMineInactive = 11,
    NauticalMineArmed = 12, FloatingPackage = 13, FloatingPackageFloating = 14, OnStreetSlow = 15,
    AssetRevenue = 16, PropertyLocked = 17, PropertyForSale = 18, MoneyDoesntDisappear = 19, Snapshot = 20,
    TwoPlayer = 21, OnceForMission = 22;
}

// CPickup::m_nFlags (+0x1D).
namespace pickup_flag {
inline constexpr std::uint8_t Disabled = 0x01, Empty = 0x02, HelpMessageDisplayed = 0x04, Visible = 0x08,
    TextIndexMask = 0x70;
inline constexpr int TextIndexShift = 4;
}

// CObject::objectFlags (+0x140) bits GiveUsAPickUpObject sets.
namespace pickup_object_flag {
inline constexpr std::uint32_t IsPickup = 0x1, Empty = 0x2, PropertyForSale = 0x4, InShopOutOfStock = 0x8,
    DoNotRender = 0x2000000;
}

// eAudioEvents of AudioEngine.ReportFrontendAudioEvent.
namespace pickup_audio {
inline constexpr std::int32_t Weapon = 6, Money = 7, Health = 8, Adrenaline = 9, BodyArmour = 10, Info = 11,
    Drugs = 12, Snapshot = 13;
}

// The ModelIndices the pickup code compares with (0x8CD59C..0x8CD754), as 16-bit values the way
// the executable stores them; 0xFFFF is a model that data/maps did not name. Defaults are the
// ids of the stock IDE files.
struct PickupModels {
    std::uint16_t money{1212};               // MI_MONEY "Money"
    std::uint16_t adrenaline{1241};          // "adrenaline"
    std::uint16_t bodyArmour{1242};          // "bodyarmour"
    std::uint16_t info{1239};                // "info"
    std::uint16_t health{1240};              // "health"
    std::uint16_t bonus{1248};               // "bonus"
    std::uint16_t bribe{1247};               // "bribe"
    std::uint16_t killFrenzy{1254};          // "killfrenzy"
    std::uint16_t camera{1253};              // "camerapickup"
    std::uint16_t revenue{1274};             // "bigdollar"
    std::uint16_t saveGame{1277};            // "pickupsave"
    std::uint16_t property{1272};            // "property_locked"
    std::uint16_t propertyForSale{1273};     // "property_fsale"
    std::uint16_t clothes{1275};             // "clothesp"
    std::uint16_t twoPlayerKillFrenzy{1313}; // "killfrenzy2plyr"
    std::uint16_t twoPlayerCoop{1314};       // "2player"
    std::uint16_t oyster{953};               // MI_OYSTER
    std::uint16_t horseshoe{954};            // MI_HORSESHOE
    static constexpr std::int32_t kJetpack = 0x172, kFireExtinguisher = 0x16E;
};

// CPickup (0x20 bytes).
struct SA_CORE_API Pickup {
    float revenueValue{};              // +0x00
    std::uint32_t ammo{};              // +0x08 (money, price or the revenue limit by type)
    std::uint32_t regenerationTime{};  // +0x0C
    std::array<std::int16_t, 3> pos{}; // +0x10 CompressedVector, 1/8 m
    std::uint16_t moneyPerDay{};       // +0x16
    std::int16_t model{};              // +0x18
    std::uint16_t referenceIndex{1};   // +0x1A
    std::uint8_t type{};               // +0x1C ePickupType
    std::uint8_t flags{};              // +0x1D

    Vector3 Position() const; // GetPosn (0x4549A0)
    // SetPosn (0x454960): each coordinate times 8, _ftol, the low 16 bits.
    void SetPosn(float x, float y, float z);
};

// What the pickup code writes into the CObject it creates for a pickup (+0x04 m_pObject).
struct PickupObject {
    bool present{};
    std::int16_t model{};        // CEntity::m_nModelIndex (+0x22)
    Vector3 position{};          // the matrix position
    Vector3 moveSpeed{};         // CPhysical::m_vecMoveSpeed (+0x44), floating packages
    std::uint32_t objectFlags{}; // +0x140, the pickup_object_flag bits
    std::uint8_t bonusValue{};   // +0x13D
    std::uint16_t costValue{};   // +0x13E
    bool underwater{};           // entity flag 0x100000 (oysters)
    bool scorched{};             // physical flag 0x20000000 (out of stock in a shop)
};

// The player CPickup::Update runs for: fields of CPlayerPed, CPlayerPedData and CPlayerInfo.
struct PickupPlayer {
    Vector3 position{};                 // the ped's own position
    Vector3 coors{};                    // FindPlayerCoors (0x56E010): the vehicle's when driving
    bool inVehicle{};                   // FindPlayerVehicle() != nullptr
    float health{100.0f};               // CPed::m_fHealth (+0x540)
    float armour{};                     // CPed::m_fArmour (+0x548)
    std::int32_t pedType{};             // +0x598; 0 and 1 have a pad
    std::int32_t pedState{1};           // +0x530; 54 and 55 are dead (IsAlive 0x5E0170)
    PedWeapons* weapons{};              // m_aWeapons, the active slot and CPlayerPedData's chosen slot and flags
    std::int32_t delayedWeapon{55};     // CPed::m_nDelayedWeapon (+0x710), 55 for none
    std::uint32_t delayedWeaponAmmo{};  // +0x714
    std::uint32_t adrenalineEndTime{};  // CPlayerPedData +0x3C
    float sprintEnergy{};               // CPlayerPedData +0x18
    std::uint32_t lastHSMissileLOSTime{}; // CPlayerPedData +0x6C
    std::int32_t wantedLevel{};         // CWanted::m_nWantedLevel (+0x2C), read only here
    std::int32_t money{};               // CPlayerInfo::m_nMoney (+0xB8)
    std::uint8_t maxHealth{100};        // CPlayerInfo +0x14F
    std::uint8_t maxArmour{100};        // CPlayerInfo +0x150
    bool canStartMission{true};         // CPlayerPed::CanPlayerStartMission (0x609590)
    bool jetPack{};                     // CPedIntelligence::GetTaskJetPack() != nullptr
    bool controlsDisabled{};            // the pad's DisablePlayerControls (+0x10E) != 0
    float sprintEnergyReset{};          // what ResetSprintEnergy (0x60A530) stores: CStats 0x559AF0(7)
    // The owner description CPed::GiveWeapon needs for a weapon type (skill, reload animation).
    std::function<WeaponOwner(std::int32_t)> ownerFor;

    static constexpr std::uint32_t kAdrenalineFlag = 0x2; // CPlayerPedData::m_nPlayerFlags bit 1
};

// What the pickup code reads from the rest of the game during one frame.
struct PickupFrame {
    std::uint32_t timeInMilliseconds{}; // CTimer::m_snTimeInMilliseconds (0xB7CB84)
    std::uint32_t frameCounter{};       // CTimer::m_FrameCounter (0xB7CB4C)
    float timeStep{};                   // CTimer::ms_fTimeStep (0xB7CB5C)
    Vector3 cameraPosition{};           // TheCamera's position
    bool replayPlayback{};              // CReplay::Mode == 1 (0xA43088)
    bool cutsceneLoaded{};              // CCutsceneMgr load status == 2 (0xB5F84C): no objects are made
    bool cutsceneRunning{};             // 0xB5F851
    bool widescreen{};                  // TheCamera.m_bWideScreenOn (0xB6F065)
    bool onMission{};                   // CTheScripts::IsPlayerOnAMission (0x464D50)
    bool frenzyOnGoing{};               // CDarkel::FrenzyOnGoing (0x43D1F0)
    bool killFrenzyAllowed{true};       // CLocalisation::KillFrenzy (0x56D2A0)
    bool germanGame{};                  // CLocalisation::GermanGame (0x56D200)
    bool coopGame{};                    // CGameLogic::IsCoopGameGoingOn (0x441390)
    bool secondPlayer{};                // FindPlayerPed(1) != nullptr
    bool collectPickupJustDown{};       // CPad::CollectPickupJustDown (0x540A70) of pad 0
    bool padTarget{};                   // CPad::GetTarget (0x540670) of pad 0
    std::uint16_t padMode{};            // CPad::Mode (+0x10A) of pad 0
    bool playerBusy{};                  // player 0 has task 0x2BD (enter car as driver) or 0x640 (use phone)
    bool helpMessageDisplayed{};        // CHud::HelpMessageDisplayed (0x588B50)
    std::uint32_t pad2TouchedDelta{0xFFFFFFFFu}; // CPad::GetTouchedTimeDelta of pad 1 (2 player pickup)
};

// The world queries of the pickup code.
class SA_CORE_API PickupWorld {
public:
    virtual ~PickupWorld() = default;
    // CStreaming::ms_aInfoForModel[model].m_nLoadState == 1 and CStreaming::RequestModel(model, 8).
    virtual bool ModelLoaded(std::int32_t) { return true; }
    virtual void RequestModel(std::int32_t) {}
    // Whether CObject::Create has room for the pickup's object.
    virtual bool CanCreateObject() { return true; }
    // CVehicle::IsSphereTouchingVehicle (0x6D84D0) for the player's vehicle and for any vehicle
    // of the pool (mines).
    virtual bool PlayerVehicleTouchesSphere(const Vector3&, float) { return false; }
    virtual bool AnyVehicleTouchesSphere(const Vector3&, float) { return false; }
    // CWaterLevel::GetWaterLevel(x, y, z, &level, true, nullptr) (0x6EB690).
    virtual bool WaterLevel(float, float, float, float&) { return false; }
    // CWorld::FindGroundZFor3DCoord (0x5696C0) and the CRT rand (0x821B1E), for CreateSomeMoney.
    virtual bool GroundZ(float, float, float, float&) { return false; }
    virtual std::int32_t Rand() { return 0; }
    // CWorld::GetIsLineOfSightClear(from, to, buildings, vehicles, no peds, objects, no dummies,
    // no see-through, no ignore-some-objects) (0x56A490), for CreatePickupCoorsCloseToCoors.
    virtual bool LineOfSightClear(const Vector3&, const Vector3&, bool /*vehicles*/, bool /*objects*/) { return true; }
    // CWorld::TestSphereAgainstWorld(centre, radius, nullptr, vehicles only) (0x569E20) != nullptr.
    virtual bool SphereTouchesVehicle(const Vector3&, float) { return false; }
};

// What the pickup code asks of other systems, in the executable's order.
enum class PickupEventKind : std::uint8_t {
    Audio,            // ReportFrontendAudioEvent(a) (pickup_audio)
    Say,              // CPed::Say(a) (0xAC CTX_GLOBAL_PICKUP_CASH)
    Help,             // CHud::SetHelpMessage(TheText.Get(text), a = quick, false, b = add to brief)
    HelpWithNumber,   // ... of the text with number a inserted (CMessages::InsertNumberInString)
    ClearHelp,        // CHud::SetHelpMessage(nullptr, true, false, false)
    Shake,            // CPad::StartShake(120, 100, 0) of pad 0
    ClearBlip,        // CRadar::ClearBlipForEntity(BLIP_PICKUP, a = handle)
    AddToHealthStat,  // CStats::UpdateStatsAddToHealth(a)
    IncrementStat,    // CStats::IncrementStat(a, 1.0)
    SetWantedLevel,   // CPlayerPed::SetWantedLevel(a)
    Explosion,        // CExplosion::AddExplosion(nullptr, nullptr, EXPLOSION_MINE, position, 0, true, -1, false)
    JetPack,          // CTaskSimpleJetPack through CEventScriptCommand
    Oyster,           // CPickups::PickedUpOyster (0x4552D0)
    Horseshoe,        // CPickups::PickedUpHorseShoe (0x455390)
    PickupCamera,     // bPickUpcamActivated with StaticCamCoors = position, StaticCamStartTime = a
    TwoPlayerStart,   // CHud::m_Wants_To_Draw_Hud and CGameLogic's two player start location
    GarageMessage,    // CGarages::TriggerMessage(text, a, 5000, b) (0x447B80); -1 for no number
};

struct PickupEvent {
    PickupEventKind kind{};
    std::int32_t a{};
    std::int32_t b{};
    Vector3 position{};
    const char* text{};
};

// What CPickups::DoPickUpEffects (0x455720) reads besides the pickup: it runs in
// CEntity::PreRender (0x536541) of each pickup object, every drawn frame.
struct PickupEffectsFrame {
    std::int16_t activeCameraMode{};    // TheCamera.Cams[ActiveCam].Mode (0xB6F1A8); 46 is MODE_CAMERA
    std::uint8_t clockHours{12};        // CClock::ms_nGameClockHours (0xB70153)
    bool visionFxActive{};              // CPostEffects::IsVisionFXActive (0x7034F0)
    std::uint32_t timeInMilliseconds{}; // CTimer::m_snTimeInMilliseconds (0xB7CB84)
};

// The corona DoPickUpEffects registers for a snapshot outside the camera's view, the arguments
// of CCoronas::RegisterCorona (0x6FC580) at 0x45584E. The executable passes as the id the
// address of a stack slot, the same for every call, so all snapshots share one corona and the
// last one drawn in a frame holds it.
struct PickupCorona {
    static constexpr std::uint32_t kId = 0x45584E;   // a fixed id in place of the stack address
    std::uint8_t red{}, green{}, blue{};
    static constexpr std::uint8_t kIntensity = 0xFF;
    Vector3 position{};                              // the object's matrix position
    float size{};
    static constexpr float kRange = 100.0f;
    static constexpr std::int32_t kTexture = 1;      // gpCoronaTexture[1] (coronastar)
    static constexpr float kPullTowardsCamera = 1.5f;
    static constexpr float kFadeSpeed = 15.0f;       // every other argument is 0
};

// What CPickups::PictureTaken (0x456A70) reads of the camera.
struct PictureCamera {
    Vector3 position{};   // TheCamera's position
    float fov{70.0f};     // CCamera::FindCamFOV (0x50AD20): the active CCam's FOV
    // CCamera::IsSphereVisible (0x420C40) with the view matrix (0xB6FA74) and, while the mirror
    // is active (0xB6F998), with the mirror's (0xB6FABC); a null mirror test is no mirror.
    std::function<bool(const Vector3&, float)> sphereVisible;
    std::function<bool(const Vector3&, float)> mirrorSphereVisible;
};

// CStats as PictureTaken uses it: it reads the counters right after it increments one.
class SA_CORE_API PickupStats {
public:
    virtual ~PickupStats() = default;
    virtual void IncrementStat(std::int32_t stat, float value) = 0; // 0x55C180
    virtual float GetStatValue(std::int32_t stat) = 0;              // 0x558E40
};

class SA_CORE_API Pickups {
public:
    static constexpr int kCount = 620;
    static constexpr int kCollectedCount = 20;

    std::array<Pickup, kCount> pickups{};       // aPickUps (0x9788C0)
    std::array<PickupObject, kCount> objects{}; // the CObject of each pickup
    std::array<std::int32_t, kCollectedCount> collected{}; // aPickUpsCollected (0x978628)
    std::uint16_t collectedIndex{};             // CollectedPickUpIndex (0x978624)
    std::uint8_t displayHelpMessage{10};        // DisplayHelpMessage (0x8A5F48)
    std::int32_t playerOnWeaponPickup{};        // PlayerOnWeaponPickup (0x97D640)
    std::int32_t collectPickupBuffer{};         // CollectPickupBuffer (0x97D644)
    PickupModels models{};

    void Init();                                               // 0x454A70
    void ReInit(std::vector<PickupEvent>& events);             // 0x456E60

    // GenerateNewOne: the handle (reference index << 16 | index) or -1 without a free slot.
    // message is the text label of a property pickup, nullptr for none.
    std::int32_t GenerateNewOne(const WeaponInfoTable& table, const PickupFrame& frame, PickupWorld& world,
                                Vector3 coors, std::uint32_t model, std::uint8_t type, std::uint32_t ammo,
                                std::uint32_t moneyPerDay = 0, bool empty = false, const char* message = nullptr);
    std::int32_t GenerateNewOneWeaponType(const WeaponInfoTable& table, const PickupFrame& frame, PickupWorld& world,
                                          Vector3 coors, std::int32_t weaponType, std::uint8_t type,
                                          std::uint32_t ammo, bool empty = false, const char* message = nullptr);
    // CreateSomeMoney: up to seven wads around coors.
    void CreateSomeMoney(const WeaponInfoTable& table, const PickupFrame& frame, PickupWorld& world, Vector3 coors,
                         std::int32_t amount);

    // CPickups::Update for one player. Returns nothing; collected pickups go to `collected`.
    void Update(const WeaponInfoTable& table, const PickupFrame& frame, PickupPlayer& player, PickupWorld& world,
                std::vector<PickupEvent>& events);
    // CPickup::Update: whether the pickup was collected this frame.
    bool UpdatePickup(int index, const WeaponInfoTable& table, const PickupFrame& frame, PickupPlayer& player,
                      PickupWorld& world, std::vector<PickupEvent>& events);

    static std::int32_t ActualIndex(const std::array<Pickup, kCount>& pool, std::int32_t handle); // 0x4552A0
    std::int32_t GetActualPickupIndex(std::int32_t handle) const { return ActualIndex(pickups, handle); }
    std::int32_t UniqueIndex(int index) const;                 // GetUniquePickupIndex (0x455280)
    bool IsPickUpPickedUp(std::int32_t handle);                // 0x454B40
    void RemovePickUp(std::int32_t handle, std::vector<PickupEvent>& events); // 0x4573D0
    void Remove(int index, std::vector<PickupEvent>& events);  // CPickup::Remove
    void RemoveMissionPickUps(std::vector<PickupEvent>& events);              // 0x456DE0
    void RemovePickUpsInArea(float minX, float maxX, float minY, float maxY, float minZ, float maxZ,
                             std::vector<PickupEvent>& events);               // 0x456D30
    void RemoveUnnecessaryPickups(const Vector3& centre, float radius, std::vector<PickupEvent>& events); // 0x4563A0
    void RemovePickupObjects();                                // 0x455470
    // CPickup::GetRidOfObjects (0x454CF0) of one slot: the object leaves the world and is
    // deleted; the Visible flag stays. True when there was an object.
    bool GetRidOfObjects(int index);
    // CPickup::ProcessGunShot (0x4588B0) of one slot for a shot from start to end: a pickup
    // object within 4 m of the line explodes like a mine and the pickup is removed. True on a hit.
    bool ProcessGunShot(int index, const Vector3& start, const Vector3& end, std::vector<PickupEvent>& events);
    bool TestForPickupsInBubble(const Vector3& centre, float radius) const;   // 0x456450
    // CreatePickupCoorsCloseToCoors (0x458A80): a free spot 1.5 m around near, on the ground,
    // not within 2 m of the player (playerCoors, CWorld::FindPlayerCoors(-1)) for the first 17
    // tries; near raised by 0.4 after 32 tries.
    Vector3 CreatePickupCoorsCloseToCoors(const Vector3& near, const Vector3& playerCoors, PickupWorld& world) const;
    bool TryToMergeWeaponType(const WeaponInfoTable& table, const Vector3& centre, std::int32_t weaponType,
                              std::uint8_t type, std::uint32_t ammo);         // 0x4555A0
    void PassTime(std::uint32_t milliseconds);                 // 0x455200
    void UpdateMoneyPerDay(std::int32_t handle, std::uint16_t money); // 0x455680
    void AddToCollectedPickupsArray(int index);                // 0x455240

    std::int32_t WeaponForModel(const WeaponInfoTable& table, std::int32_t model) const; // 0x454AE0
    bool IsVisible(const Pickup& pickup, const PickupFrame& frame) const;                // 0x454C70
    bool PickUpShouldBeInvisible(const WeaponInfoTable& table, const Pickup& pickup,
                                 const PickupFrame& frame) const;                        // 0x454D20
    // GiveUsAPickUpObject for a new object (slot index -1).
    void GiveUsAPickUpObject(int index, const WeaponInfoTable& table, const PickupFrame& frame, PickupWorld& world);
    bool GivePlayerGoodiesWithPickUpMI(std::uint16_t model, const PickupFrame& frame, PickupPlayer& player,
                                       std::vector<PickupEvent>& events);
    void ExtractAmmoFromPickup(int index, const WeaponInfoTable& table, PickupPlayer& player,
                               std::vector<PickupEvent>& events);

    // DoPickUpEffects, the part that decides whether the object is drawn: a snapshot's object
    // (model MI_PICKUP_CAMERA) is drawn only through the camera (MODE_CAMERA); outside it, at
    // hours 0..4 or with night or infrared vision, it registers a pink corona instead. Other
    // pickups take PickUpShouldBeInvisible. Writes the object's DoNotRender bit, which
    // CPickup::Update reads, and returns whether `corona` was filled. The turn and the scale of
    // the same function are the host's; the price text (RenderPickUpText) is not ported.
    bool DoPickUpEffects(int index, const WeaponInfoTable& table, const PickupFrame& frame,
                         const PickupEffectsFrame& effects, PickupWorld& world, PickupCorona& corona);
    // PictureTaken, called by CWeapon::TakePhotograph (0x73C1F0) in MODE_CAMERA: the nearest
    // snapshot closer than 20 * 90 / FOV whose 0.2 m sphere the camera sees is collected.
    // Returns its index or -1. money is CPlayerInfo::m_nMoney of player 0 and of the player
    // in focus (one player in the port).
    std::int32_t PictureTaken(const PictureCamera& camera, std::int32_t& money, PickupStats& stats,
                              std::vector<PickupEvent>& events);

    static std::uint8_t FindTextIndexForString(const char* message);     // 0x455500
    static const char* FindStringForTextIndex(std::int32_t index);       // 0x455540
    static std::uint16_t AmmoForWeaponOnStreet(std::int32_t weaponType); // the table at 0x8A5F50
};

// CPlayerPed::DoesPlayerWantNewWeapon(type, false).
SA_CORE_API bool DoesPlayerWantNewWeapon(const WeaponInfoTable& table, const PickupPlayer& player, std::int32_t type,
                                         bool onlyIfSlotIsEmpty);
// CPed::GiveDelayedWeapon for a player ped, and the wait for the weapon's models (0x5E8910),
// which the game repeats until they are loaded.
SA_CORE_API void GiveDelayedWeapon(const WeaponInfoTable& table, PickupPlayer& player, PickupWorld& world,
                                   std::int32_t type, std::uint32_t ammo);
SA_CORE_API void ProcessDelayedWeapon(const WeaponInfoTable& table, PickupPlayer& player, PickupWorld& world);
// CPed::GrantAmmo.
// The scale DoPickUpEffects (0x455C07..0x455CAC) gives a pickup object: the largest extent of
// the model's collision bounding box (CBaseModelInfo::m_pColModel, not the mesh), 1.2f divided
// by it, at least 1.0f, then (q - 1) * 0.6 + 1; the minigun (model 0x16A) 1.2f. The x87 runs at
// the 24-bit precision the game sets, so the float arithmetic is the executable's.
SA_CORE_API float PickupObjectScale(std::int32_t model, const Vector3& boxMin, const Vector3& boxMax);
// CTempColModels::ms_colModelWeapon (0x968FD0, set at 0x5BB808..0x5BB868): the box every
// weapon model of the IDE's weap section takes (CFileLoader::LoadWeaponObject 0x5B3FB0) until
// a record of WEAPONS.COL (COLFILE of default.dat) names it.
inline constexpr Vector3 kWeaponColBoxMin{-0.25f, -0.25f, -0.25f};
inline constexpr Vector3 kWeaponColBoxMax{0.25f, 0.25f, 0.25f};

SA_CORE_API void GrantAmmo(const WeaponInfoTable& table, PedWeapons& weapons, std::int32_t type, std::uint32_t ammo);

}
