#pragma once

#include "ColModel.h"
#include "Collision.h"
#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

// CGarages and CGarage as gta_sa.exe 1.0 US runs them: the 50 garages of the IPL `grge`
// sections (CGarages::AddOne 0x4471E0, aGarages 0x96C048, 0xD8 bytes each), their door
// state machines (CGarage::Update 0x44AA50, called by CGarages::Update 0x44C8C0), Pay'n'Spray,
// the bomb shops, mission garages, the mod shop doors, the safehouse and impound garages that
// keep cars (CStoredCar 0x40 bytes, aCarsInSafeHouse 0x96ABD8, 20 x 4) and the save block
// (CGarages::Save 0x5D3160 / Load 0x5D3270). Entities are explicit handles; what the garage
// code reads from vehicles, peds, objects and the player comes through GarageWorld.
// docs/notes/garages.ru.md lists the addresses, where gta-reversed differs and what is left out.
namespace sa::garages {

// eGarageType.
namespace type {
inline constexpr std::uint8_t Invalid = 0, OnlyTargetVehicle = 1, BombShopTimed = 2, BombShopEngine = 3,
    BombShopRemote = 4, PayNSpray = 5, ClosesOnTouch = 11, Thirteen = 13, OpenForTargetFreezePlayer = 14,
    ScriptOnlyOpen = 15, SafehouseGanton = 16, SafehouseSantaMaria = 17, SafehouseRockshore = 18,
    ScriptControlled = 19, StayOpenWithCarInside = 20, CloseWithCarDontOpenAgain = 21,
    ScriptOpenFreezeWhenClosing = 23, SafehouseFortCarson = 24, SafehouseMulholland = 32, ImpoundLs = 33,
    ImpoundSf = 34, ImpoundLv = 35, LocoLowCo = 36, WheelArchAngels = 37, TransFender = 38,
    SafehouseCaltonHeights = 39, SafehouseHashbury = 42, Burglary = 43, HangarAt400 = 44,
    HangarAbandonedAirport = 45;
}

// eGarageDoorState.
namespace door {
inline constexpr std::uint8_t Closed = 0, Open = 1, Closing = 2, Opening = 3, WaitingPlayerToExit = 4,
    ClosedDroppedCar = 5;
}

// CGarage::m_nFlags (+0x4E).
namespace flag {
inline constexpr std::uint8_t LeaveCarInside = 0x01, Inactive = 0x02, UsedRespray = 0x04, DoorOpensUp = 0x08,
    DoorGoesIn = 0x10, CameraFollowsPlayer = 0x20, DoorClosed = 0x40, RespraysAlwaysFree = 0x80;
}

// Garage handles: 0 is no entity (the executable's null pointer).
using Handle = std::int32_t;
inline constexpr Handle kNone = 0;
inline constexpr std::int32_t kMaxGarages = 50;
inline constexpr std::int32_t kMaxSafehouses = 20;
inline constexpr std::int32_t kCarsPerSafehouse = 4;

// CGarage (0xD8 bytes; the audio entity at +0x50 is the host's).
struct Garage {
    Vector3 position{};             // +0x00 the first corner
    float dirAx{}, dirAy{};          // +0x0C towards the second corner, normalised
    float dirBx{}, dirBy{};          // +0x14 towards the third corner, normalised
    float topZ{};                    // +0x1C
    float width{}, height{};         // +0x20, +0x24 the lengths of A and B
    float left{}, right{};           // +0x28, +0x2C the bounding x range
    float front{}, back{};           // +0x30, +0x34 the bounding y range
    float doorPosition{};            // +0x38 0 closed .. 1 open
    std::uint32_t timeToOpen{};      // +0x3C
    Handle targetCar{kNone};         // +0x40 (a registered reference)
    std::array<char, 8> name{};      // +0x44
    std::uint8_t type{};             // +0x4C
    std::uint8_t doorState{};        // +0x4D
    std::uint8_t flags{};            // +0x4E
    std::uint8_t originalType{};     // +0x4F

    bool IsOpen() const { return doorState == door::Open || doorState == door::WaitingPlayerToExit; }
};

// CStoredCar (0x40 bytes), in the executable's byte layout.
struct StoredCar {
    Vector3 position{};                          // +0x00
    std::uint32_t handlingFlags{};               // +0x0C the vehicle's own m_nHandlingFlags
    std::uint16_t flags{};                       // +0x10 stored_flag
    std::uint16_t model{};                       // +0x12 0: the slot is empty
    std::array<std::int16_t, 15> upgrades{};     // +0x14 CVehicle::m_anUpgrades
    std::array<std::uint8_t, 4> colours{};       // +0x32
    std::uint8_t radioStation{};                 // +0x36
    std::array<std::uint8_t, 2> extras{};        // +0x37 CVehicle::m_anExtras
    std::uint8_t bombType{};                     // +0x39
    std::int8_t remap{};                         // +0x3A GetRemapIndex
    std::uint8_t nitroBoosts{};                  // +0x3B
    std::array<std::int8_t, 3> forward{};        // +0x3C the matrix's forward times 100, truncated
    std::uint8_t pad{};                          // +0x3F

    static constexpr std::size_t kSize = 0x40;
    void Write(std::uint8_t* out) const;
    static StoredCar Read(const std::uint8_t* in);
};

// CStoredCar::m_nFlags: the bits StoreCar (0x449760) takes from the vehicle.
namespace stored_flag {
inline constexpr std::uint16_t BulletProof = 0x01, FireProof = 0x02, ExplosionProof = 0x04, CollisionProof = 0x08,
    MeleeProof = 0x10, UpgradedStereo = 0x20, Hydraulics = 0x40, Nitro = 0x80;
}

// What StoreCar reads from a vehicle and RestoreCar (0x447E40) writes back.
struct VehicleSnapshot {
    std::uint16_t model{};
    Vector3 position{};
    Vector3 forward{};                           // the matrix's forward (+0x10)
    std::uint32_t handlingFlags{};
    // CPhysical m_nPhysicalFlags bits 0x40000, 0x80000, 0x800000, 0x100000, 0x200000 as StoreCar
    // tests them, in that order (bullet, fire, explosion, collision, melee proof).
    bool bulletProof{}, fireProof{}, explosionProof{}, collisionProof{}, meleeProof{};
    bool upgradedStereo{};
    std::array<std::uint8_t, 4> colours{};
    std::uint8_t radioStation{};
    std::array<std::uint8_t, 2> extras{};
    bool automobileOrBike{};                     // m_nVehicleClass 0 or 9: the bomb is kept
    std::uint8_t bombType{};
    std::array<std::int16_t, 15> upgrades{};
    std::int8_t remap{-1};
    std::uint8_t nitroBoosts{};
};

// CStoredCar::StoreCar (0x449760) into a slot that held `previous`: every field is written except
// the bomb of a vehicle that is neither an automobile nor a bike, and the last byte.
SA_CORE_API StoredCar StoreCar(const VehicleSnapshot& vehicle, const StoredCar& previous = {});
// RestoreCar's view of the stored car: matrix from the packed forward (right = (fy, -fx, 0),
// up = (0, 0, 1)), the hydraulics and nitro bits added to the handling flags, the bomb kept
// only for automobiles, then SetupUpgradesAfterLoad, SetRemap, engine off, colours and
// bDontSetColourWhenRemapping. The host creates the vehicle class from the model.
struct RestoredCar {
    VehicleSnapshot vehicle;
    Vector3 right{}, up{};
    bool hasBeenOwnedByPlayer{true};
};
SA_CORE_API RestoredCar RestoreCar(const StoredCar& stored);

// The executable's view of an entity for the garage tests: its matrix and the spheres of its
// collision model (CColModel::m_pColData, count and array), plus the bounding sphere radius of
// its model's collision (+0x24, IsEntityTouching3D).
struct EntityShape {
    Vector3 right{1.0f, 0.0f, 0.0f}, forward{0.0f, 1.0f, 0.0f}, up{0.0f, 0.0f, 1.0f}, position{};
    std::span<const ColSphere> spheres;
    float boundRadius{};
};

// What the garage code reads from a vehicle (CVehicle and its subclass fields it touches).
struct GarageVehicle {
    std::uint16_t model{};
    std::int32_t vehicleType{};      // +0x590 eVehicleType (0 automobile, 9 bike, ...)
    std::int32_t subclass{};         // +0x594 (9 bike, 10 BMX)
    std::uint8_t createdBy{};        // +0x4A4 (2 mission)
    bool wrecked{};                  // status STATUS_WRECKED
    bool locked{};                   // bIsLocked
    bool canBeDeleted{true};         // CVehicle::CanBeDeleted
    bool lawEnforcement{};           // IsLawEnforcementVehicle
    bool shouldNotChangeColour{};    // CAutomobile autoFlags 0x868 bit 1
    std::uint32_t modelHandlingFlags{}; // the model's handling data flags (+0xD0)
    std::int32_t appearance{};       // GetVehicleAppearance
    Vector3 moveSpeed{};             // CPhysical +0x44
};

// The calls and fields the garage code reaches outside CGarage. Pool walks list live entities
// in pool order (index ascending); the code walks them from the end as the executable does.
class SA_CORE_API GarageWorld {
public:
    virtual ~GarageWorld() = default;
    virtual Handle PlayerPed() = 0;
    virtual Handle PlayerVehicle() = 0;              // CWorld::FindPlayerVehicle(-1, false)
    virtual Vector3 PlayerCoors() = 0;
    virtual bool PlayerInVehicleFlag() = 0;          // CPed +0x46C bit 0x100
    virtual Handle PlayerPedVehicle() = 0;           // CPed +0x58C
    virtual bool PlayerLeavingCar() = 0;             // active TASK_COMPLEX_LEAVE_CAR (0x2C0)
    virtual EntityShape Shape(Handle entity) = 0;
    virtual GarageVehicle* Vehicle(Handle vehicle) = 0;
    virtual std::vector<Handle> Vehicles() = 0;      // the vehicle pool
    virtual std::int32_t PoolSlot(Handle vehicle) = 0; // the vehicle's index in the pool
    virtual std::int32_t& PlayerMoney() = 0;         // CPlayerInfo::m_nMoney
    virtual std::int32_t WantedLevel() = 0;          // CWanted +0x2C
    virtual void ClearWantedLevelAndGoOnParole() = 0;
    virtual void SetPoliceBackOffGarage(bool on) = 0; // CWanted +0x1E bit 2
    virtual void SetGarageControlsDisabled(bool on) = 0; // CPad(0) +0x10E bit 4
    virtual std::uint16_t PadMode() = 0;             // CPad(0) +0x10A
    virtual void ReportFrontendAudio(std::int32_t event) = 0;
    // CGarage::m_GarageAudio.AddAudioEvent(event, the first door's position, 0, 1) (CAEDoorAudioEntity).
    virtual void DoorAudio(std::int32_t garage, std::int32_t event, Vector3 position) = 0;
    virtual void HelpMessage(std::string_view key) = 0;   // CHud::SetHelpMessage(TheText.Get(key))
    virtual void IncrementStat(std::uint16_t stat, float value) = 0;
    virtual float GetStat(std::uint16_t stat) = 0;
    virtual void SetStat(std::uint16_t stat, float value) = 0;
    virtual void CallOffChaseForArea(float x1, float y1, float x2, float y2) = 0;
    virtual void RequestModel(std::int32_t model, std::int32_t flags) = 0;
    virtual bool ModelLoaded(std::int32_t model) = 0;
    virtual void GivePlayerDetonator() = 0;          // 0x448660
    virtual std::int32_t Rand() = 0;                 // rand(), 0..0x7FFF
    // CVehicleModelInfo::ChooseVehicleColour(.., 1) for the respray.
    virtual std::array<std::uint8_t, 4> ChooseVehicleColour(std::uint16_t model) = 0;
    virtual std::array<std::uint8_t, 4> Colours(Handle vehicle) = 0;
    virtual std::int32_t GetRemapIndex(Handle vehicle) = 0;
    // The respray's vehicle writes: health = max(1000, health) (and whether it was below 970),
    // the burn timer, Fix(), the up-side-down flip, colours, remap, dirt and flags.
    virtual float Health(Handle vehicle) = 0;
    virtual void SetHealth(Handle vehicle, float health) = 0;
    virtual void ClearBurnTimer(Handle vehicle, bool automobileOffset) = 0; // +0x8E4 or +0x7BC
    virtual void Fix(Handle vehicle) = 0;
    virtual void FlipUpright(Handle vehicle) = 0;    // up and right negated when up.z < 0
    virtual void SetColours(Handle vehicle, std::array<std::uint8_t, 4> colours) = 0;
    virtual void SetRemap(Handle vehicle, std::int32_t remap) = 0;
    virtual void SetDirt(Handle vehicle, float dirt) = 0;
    virtual void SetDisableParticles(Handle vehicle, bool on) = 0;  // +0x42E bit 0x80
    virtual void SetHasBeenResprayed(Handle vehicle) = 0;           // +0x42F bit 1
    virtual void SetBomb(Handle vehicle, std::uint8_t type, Handle owner) = 0; // +0x4A8, +0x4CC
    virtual std::uint8_t Bomb(Handle vehicle) = 0;
    virtual void RespraySmoke(Vector3 position, Vector3 velocity, std::uint8_t colour) = 0;
    virtual void SetMoveSpeed(Handle vehicle, Vector3 speed) = 0;
    virtual void DestroyVehicleAndDriverAndPassengers(Handle vehicle) = 0;
    virtual void RemoveVehicle(Handle vehicle) = 0;  // CWorld::Remove + delete
    virtual void CancelPlayerEnteringCars(Handle vehicle) = 0;
    virtual VehicleSnapshot Snapshot(Handle vehicle) = 0;
    // RestoreCar: creates the vehicle (null when the model or an upgrade is not loaded: RestoreCar
    // requests them first) and CWorld::Add; impounded sets bImpounded (+0x42D bit 0x20).
    virtual Handle CreateStoredCar(const RestoredCar& car, bool impounded) = 0;
    virtual void PlaceOnRoadProperly(Handle vehicle) = 0;
    // The door objects of a garage (CObject +0x147 == the garage index), object pool order.
    virtual std::vector<std::pair<Handle, Vector3>> DoorsOf(std::int32_t garage) = 0;
    // CWorld::FindObjectsIntersectingCube for vehicles, peds and objects, at most 16.
    virtual std::vector<Handle> EntitiesInCube(Vector3 min, Vector3 max) = 0;
};

class SA_CORE_API Garages {
public:
    // CGarages::Init (0x447120).
    void Init();
    // CGarages::Init_AfterRestart (0x448B60).
    void InitAfterRestart();
    // CGarages::AddOne (0x4471E0) for a `grge` line (CFileLoader::LoadGarage 0x5B4530); returns
    // the index.
    std::int32_t AddOne(float x1, float y1, float z1, float frontX, float frontY, float x2, float y2, float z2,
                        std::uint8_t garageType, std::string_view name, std::uint32_t lineFlags);
    // One `grge` line: "%f %f %f %f %f %f %f %f %d %d %s" after CFileLoader::LoadLine.
    bool LoadGarageLine(std::string_view line);
    // CGarages::Update (0x44C8C0) at its frame: the timer values the executable reads.
    void Update(GarageWorld& world, std::uint32_t timeMs, float timeStep, std::uint32_t frameCounter,
                Vector3 cameraPosition);
    void UpdateGarage(GarageWorld& world, std::int32_t index);   // CGarage::Update (0x44AA50)

    std::int16_t GetGarageNumberByName(std::string_view name) const; // 0x447680
    void ChangeGarageType(std::int16_t garage, std::uint8_t garageType); // 0x4476D0
    void ActivateGarage(std::int16_t garage);        // 0x447CD0
    void DeActivateGarage(std::int16_t garage);      // 0x447CB0
    void SetTargetCarForMissionGarage(std::int16_t garage, Handle vehicle); // 0x447C40
    bool IsGarageOpen(std::int16_t garage) const;    // 0x447D00
    bool IsGarageClosed(std::int16_t garage) const;  // 0x447D30
    void OpenThisGarage(std::int16_t garage);        // 0x447D50
    void CloseThisGarage(std::int16_t garage);       // 0x447D70
    bool HasResprayHappened(std::int16_t garage);    // 0x447E10
    bool HasCarBeenDroppedOffYet(std::int16_t garage) const; // 0x447C90
    void AllRespraysCloseOrOpen(bool open);          // 0x448B30
    void PlayerArrestedOrDied();                     // 0x449E60
    void CloseHideOutGaragesBeforeSave(GarageWorld& world); // 0x44A170
    std::int32_t CountCarsInHideoutGarage(std::uint8_t garageType) const; // 0x44A210
    bool IsPointInAGarageCameraZone(Vector3 point) const; // 0x449BA0
    // CGarages::TriggerMessage (0x447B80).
    void TriggerMessage(std::string_view key, std::int16_t a, std::uint16_t time, std::int16_t b);
    // CGarages::PrintMessages (0x447790): whether a message shows now; the key and numbers.
    bool MessageShowing(std::uint32_t timeMs);

    // CGarages::Save (0x5D3160) / Load (0x5D3270). Both run CloseHideOutGaragesBeforeSave first
    // in the exe; Save here is const, so the caller runs it (SaveGame::SaveGarages). Each garage
    // goes through a CSaveGarage local (CopyGarageIntoSaveGarage 0x5D3020): byte 3, the name
    // after its NUL (a strcpy) and bytes 0x4D..0x4F are stack there. The port writes what the
    // last loaded block held in those bytes (zeros otherwise), so a loaded file comes back bit
    // for bit. A name without a NUL in its 8 bytes overruns into the type byte in the exe; the
    // port copies 8 bytes.
    std::vector<std::uint8_t> Save() const;
    bool Load(std::span<const std::uint8_t> block, GarageWorld* world);

    std::array<Garage, kMaxGarages> garages{};
    std::int32_t numGarages{};
    std::array<std::array<StoredCar, kCarsPerSafehouse>, kMaxSafehouses> carsInSafehouse{};
    bool bombsAreFree{}, respraysAreFree{}, noResprays{};
    std::int32_t carsCollected{}, bankVansCollected{}, policeCarsCollected{};
    std::array<std::int32_t, 4> carTypesCollected{};
    std::uint32_t lastTimeHelpMessage{};
    std::int32_t lastGaragePlayerWasIn{-1};
    std::int32_t crushedCarId{-1};
    bool playerInGarage{};
    // TheCamera.m_pToGarageWeAreIn (0xB6F844), m_pToGarageWeAreInForHackAvoidFirstPerson (0xB6F848),
    // CGarages::pOldToGarageWeAreIn (0x96BFD8) and bCamShouldBeOutside (0x96BFE4); -1 is none.
    std::int32_t garageWeAreIn{-1}, garageForHackAvoidFirstPerson{-1}, oldGarageWeAreIn{-1};
    bool camShouldBeOutside{};
    std::uint32_t lastUpdatedGarage{};               // 0x96EA78
    // The message: MessageIDString 0x96C014, the numbers 0x96C010 (a) and 0x96C00C (b), the times.
    std::array<char, 8> messageKey{};
    std::array<std::array<std::uint8_t, 0x50>, kMaxGarages> saveRecords{}; // the loaded CSaveGarage bytes
    std::int32_t messageA{-1}, messageB{-1};
    std::uint32_t messageStart{}, messageEnd{};

    // The timer values of the current CGarages::Update.
    std::uint32_t now{};
    float timeStep{1.0f};
    std::uint32_t frameCounter{};
};

// CGarages::FindSafeHouseIndexForGarageType (0x4489F0).
SA_CORE_API std::int32_t FindSafeHouseIndexForGarageType(std::uint8_t garageType);
SA_CORE_API bool IsHideOut(std::uint8_t garageType);
// The geometry of CGarage, exact to the executable's float operations.
SA_CORE_API float CalcDistToGarageRectangleSquared(const Garage& g, float x, float y); // 0x447D80
SA_CORE_API bool IsPointInsideGarage(const Garage& g, Vector3 point);                   // 0x448740
SA_CORE_API bool IsPointInsideGarage(const Garage& g, Vector3 point, float radius);     // 0x4487D0
SA_CORE_API bool IsEntityEntirelyInside3D(const Garage& g, const EntityShape& e, float radius); // 0x448BE0
SA_CORE_API bool IsEntityEntirelyOutside(const Garage& g, const EntityShape& e, float radius);  // 0x448D30
SA_CORE_API bool IsEntityTouching3D(const Garage& g, const EntityShape& e);                     // 0x448EE0
SA_CORE_API bool EntityHasASphereWayOutsideGarage(const Garage& g, const EntityShape& e, float radius); // 0x449050
// CGarages::IsCarSprayable (0x4479A0, body 0x156B1C0).
SA_CORE_API bool IsCarSprayable(const GarageVehicle& vehicle);
// CGarage::RightModTypeForThisGarage (0x447720, body 0x1565260): the model's handling flags
// LOW_RIDER (0x2000000) for Loco Low Co, STREET_RACER (0x4000000) for Wheel Arch Angels, neither
// for TransFender.
SA_CORE_API bool RightModTypeForThisGarage(std::uint8_t garageType, const GarageVehicle* vehicle);
// CVehicle::IsLawEnforcementVehicle (0x6D2370): enforcer, predator, rhino, barracks, fbiranch,
// copbike, fbitruck, copcarla, copcarsf, copcarvg, copcarru, swatvan.
SA_CORE_API bool IsLawEnforcementVehicle(std::int32_t model);
// SlideDoorOpen (0x44A660) / SlideDoorClosed (0x44A750) without the door sound: the door
// position moves by the time step times 0.011 (0.0011 for the hangars 44 and 45) up, 0.013
// (0.0013) down; true when it reached 1 / 0. The sound is 0xA0 / 0xA2 then, 0x9F / 0xA1 before.
SA_CORE_API bool SlideDoorOpen(Garage& g, float timeStep);
SA_CORE_API bool SlideDoorClosed(Garage& g, float timeStep);
SA_CORE_API void InitDoorsAtStart(Garage& g);       // 0x447600
SA_CORE_API void PlayerArrestedOrDied(Garage& g);   // 0x4486C0
// CMatrix * CVector (0x59C890) in its order of additions.
SA_CORE_API Vector3 TransformPoint(const EntityShape& e, Vector3 v);

// CGarages::FindGarageForObject (0x44A240): of the garages whose box grown by 7 m holds the
// object's position, the one whose centre (the first corner plus half of A and half of B, at the
// floor) is nearest; -1 for none.
SA_CORE_API std::int32_t FindGarageForObject(const Garages& garages, Vector3 objectPosition);
// CGarage::BuildRotatedDoorMatrix (0x4479F0): the forward row stays; up becomes
// (-s * forward.y, s * forward.x, c) and right forward x up, with s and c of doorPosition * -pi/2.
SA_CORE_API void BuildRotatedDoorMatrix(Matrix& matrix, float doorPosition);
// CObject::ProcessGarageDoorBehaviour (0x44A4D0) once the door's garage is known: the door object's
// matrix from its dummy's position, the height of its model's collision box minus 0.1 and the
// garage's door position, and m_bUsesCollision from the garage's DoorClosed flag.
struct GarageDoorPose {
    Matrix matrix;
    bool usesCollision{};
};
SA_CORE_API GarageDoorPose ProcessGarageDoorBehaviour(const Garage& g, const Matrix& object, Vector3 dummyPosition,
                                                      float modelMinZ, float modelMaxZ);

} // namespace sa::garages
