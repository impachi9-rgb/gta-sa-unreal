#pragma once

#include "MapData.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace sa {

// CEntryExit::eFlags (m_nFlags, 16 bits).
constexpr std::uint16_t kEnexUnknownInterior = 1 << 0;
constexpr std::uint16_t kEnexUnknownPairing = 1 << 1;
constexpr std::uint16_t kEnexCreateLinkedPair = 1 << 2;
constexpr std::uint16_t kEnexRewardInterior = 1 << 3;
constexpr std::uint16_t kEnexUsedRewardEntrance = 1 << 4;
constexpr std::uint16_t kEnexCarsAndAircraft = 1 << 5;
constexpr std::uint16_t kEnexBikesAndMotorcycles = 1 << 6;
constexpr std::uint16_t kEnexDisableOnFoot = 1 << 7;
constexpr std::uint16_t kEnexAcceptNpcGroup = 1 << 8;
constexpr std::uint16_t kEnexFoodDate = 1 << 9;
constexpr std::uint16_t kEnexUnknownBurglary = 1 << 10;
constexpr std::uint16_t kEnexDisableExit = 1 << 11;
constexpr std::uint16_t kEnexBurglaryAccess = 1 << 12;
constexpr std::uint16_t kEnexEnteredWithoutExit = 1 << 13;
constexpr std::uint16_t kEnexEnableAccess = 1 << 14; // kept in EntryExit::enableAccess
constexpr std::uint16_t kEnexDeleteEnex = 1 << 15;

// CVehicle::m_nVehicleType values TransitionStarted lets in (0x440040).
constexpr std::int32_t kEnexVehicleAutomobile = 0;
constexpr std::int32_t kEnexVehicleBike = 9;

// CEntryExit (0x3C bytes): one marker of an enex line.
struct EntryExit {
    std::string name;    // m_szName, 7 characters at most
    float left{}, bottom{}, right{}, top{}; // m_recEntrance
    float entranceZ{};   // centre z + 1
    float entranceAngle{}; // radians
    Vector3 exitPosition{}; // exit + (0, 0, 1)
    float exitAngle{};   // degrees
    std::uint8_t area{};
    std::uint16_t flags{}; // without bEnableAccess, kept in enableAccess
    std::uint8_t skyColour{};
    std::uint8_t numPeds{};
    std::uint8_t timeOn{};
    std::uint8_t timeOff{24};
    bool enableAccess{};
    bool deleted{};        // CEntryExitManager::DeleteOne freed the pool slot
    std::int32_t link{-1}; // m_pLink
    Vector3 Position() const { return {(left + right) * 0.5f, (bottom + top) * 0.5f, entranceZ}; }
};

// What CEntryExit::TransitionFinished does to the player once the screen is black.
struct EntryExitTeleport {
    std::int32_t from{-1};        // the marker entered (CEntryExitManager::mp_Active)
    std::int32_t spawnPoint{-1};  // ms_spawnPoint
    Vector3 position{};           // ms_spawnPoint->m_vecExitPos (the camera jumps there too)
    float headingDegrees{};       // ms_spawnPoint->m_fExitAngle
    float headingRadians{};       // m_fExitAngle * 0.017453292 (0x8595EC)
    std::uint8_t area{};          // CGame::currArea afterwards, the ped's (and vehicle's) area code
    std::uint8_t skyColour{};     // StartExtraColour(sky - 1, false) when not 0, else StopExtraColour
    bool inVehicle{};             // the vehicle moves (z - 1 + its distance to the ground), not the ped
    bool foodDate{};              // bFoodDateFlag: the transition ends without a teleport
    bool rubbishVisible{};        // CRubbish::SetVisibility(spawn bUnknownInterior)
    bool enexUsed{};              // ped->m_pEnex = entered marker when the new area is not 0
    // 0x4409E5: the spawn's bUsedRewardEntrance -> CShopping::RemoveLoadedShop (0x49AE30), else its
    // bRewardInterior -> CShopping::LoadShop(entered marker's name) (0x49BBE0).
    bool removeLoadedShop{};
    bool loadShop{};
    bool warpGang{};              // spawn bAcceptNpcGroup: WarpGangWithPlayer
    float fadeInSeconds{1.0f};    // TheCamera.Fade(1.0, FADE_OUT): back to the picture
};

// Fields read by CEntryExit::ProcessStealableObjects (0x43E990).
struct EntryExitCarriedObject {
    std::uint8_t entityType{};
    std::uint32_t objectFlags{};
    std::uint8_t objectType{};
    std::uint8_t areaCode{};
};
// Return the boolean argument for the carry-object manager call, when one is required.
SA_CORE_API std::optional<bool> ProcessStealableObject(EntryExitCarriedObject* object,
                                                       std::uint8_t destinationArea, bool registered);

// Restore the tracked entities' area bytes. The returned list count is -1, even if empty.
// Each pointer must identify a live entity's area byte; list size is at most 32.
SA_CORE_API std::int32_t ResetVisibleObjectAreas(std::span<std::uint8_t*> areas,
                                               std::uint8_t previousArea);

struct EntryExitSearchBounds {
    float left{}, bottom{}, right{}, top{};
};

struct EntryExitObjectRequest {
    Vector3 position{};
    float headingDegrees{};
    std::uint32_t flags{};
};

struct EntryExitPedGeneration {
    Vector3 position{};
    bool inPoliceStation{};
    std::int32_t interiorPedBudget{};
    // Outside: invoke exterior population generation with this heading. Inside: create interior peds.
    std::optional<float> exteriorHeadingRadians;
};

struct EntryExitPedModels {
    bool exteriorDefaults{};
    std::optional<std::array<std::int32_t, 8>> interiorModels;
};

struct EntryExitGangOffset {
    float x{}, y{};
};

// Positions/headings are resolved by the host, independently of matrix/placement storage.
struct EntryExitGangPed {
    Vector3 position{};
    float rotation{}, targetRotation{}, heading{};
    std::uint8_t area{};
    std::int32_t entryExitHandle{};
};

SA_CORE_API void WarpGangWithPlayer(std::int32_t playerHandle, std::span<EntryExitGangPed> peds,
    const std::array<std::int32_t, 7>& members, const std::array<EntryExitGangOffset, 8>& offsets,
    bool groupActive, bool playerIsLeader,
    const std::function<bool(const Vector3&, const Vector3&)>& placementClear,
    const std::function<void(std::int32_t, const Vector3&, bool)>& teleport,
    const std::function<void(std::int32_t, std::int32_t)>& restartAnimation);

SA_CORE_API EntryExitPedModels RequestAmbientPeds(const EntryExit& entry, std::int32_t currentArea);

SA_CORE_API EntryExitObjectRequest RequestObjectsInFrustum(const EntryExit& entry,
                                                         const EntryExit& spawnPoint);
SA_CORE_API EntryExitPedGeneration PrepareAmbientPeds(const EntryExit& entry,
    const EntryExit& spawnPoint, const EntryExit* linkedEntry, const Vector3& position,
    std::int32_t currentArea);

// What the host does in the step of CEntryExitManager::Update.
struct EntryExitFrame {
    // C3dMarkers::PlaceMarkerCone(id, centre + (0, 0, 1), 2.0, 255, 255, 0, 255, 1024, 1.0, 5, 0)
    // for the markers in front of the camera (0x440F2E); id is the pool index.
    struct Cone {
        std::int32_t index{};
        Vector3 position{};
    };
    std::vector<Cone> cones;

    // TransitionStarted succeeded this step (mp_Active set).
    std::int32_t started{-1};
    // CTaskComplexGotoDoorAndOpen without a door: CTaskSimpleGoToPoint(PEDMOVE_WALK, target, 0.5)
    // as the player's primary task, for at most 1000 ms (ControlSubTask aborts it).
    std::optional<Vector3> walkTarget;
    // CCamera::SetCamPositionForFixedMode(position) + TakeControlNoEntity(lookAt, JUMP_CUT, 1).
    std::optional<Vector3> fixedCameraPosition;
    Vector3 fixedCameraLookAt{};
    // CPad::bPlayerOnInteriorTransition (pad +0x10E bit 8) set: the pad is off until the teleport.
    bool controlsDisabled{};
    // The teleport cleared it (pad +0x10E bit 8) and CCamera::RestoreWithJumpCut ran.
    bool controlsRestored{};

    // CCamera::SetFadeColour(0, 0, 0) and Fade(seconds, FADE_IN): towards black.
    std::optional<float> fadeToBlackSeconds;
    // CGame::currArea changes (on foot before the fade: SetAreaCodeForVisibleObjects keeps the
    // visible objects of the old area drawing until ResetAreaCodeForVisibleObjects).
    std::optional<std::uint8_t> newArea;
    // CHud::SetZoneName(TheText.Get(name)) from GetEntryExitToDisplayNameOf.
    std::string zoneNameKey;
    std::optional<EntryExitTeleport> teleport;
};

struct EntryExitInputs {
    Vector3 player{};          // FindPlayerEntity: the vehicle's position when the player drives
    std::uint8_t currArea{};
    std::uint8_t clockHours{};
    std::uint32_t timeMs{};    // CTimer::m_snTimeInMilliseconds
    bool inVehicle{};
    std::int32_t vehicleType{-1}; // m_nVehicleType (0 automobile, 9 bike, ...)
    bool vehicleIsBig{};       // the model's handling flag 8 (+0xCC)
    // bDontShowMarkers: CCutsceneMgr::ms_cutsceneProcessing, CPad::DisablePlayerControls,
    // CGameLogic::IsCoopGameGoingOn, replay playback, CEntryExitManager::ms_bDisabled.
    bool controlsDisabled{};
    bool canPlayerStartMission{true}; // CPlayerPed::CanPlayerStartMission
    bool fading{};             // CCamera::GetFading
    // The player's primary task is still CTaskComplexGotoDoorAndOpen (type 0x3A4): for the
    // core's own walk, WalkActive().
    bool gotoDoorTask{};
    // The camera for the cones: position, forward, and CCamera::IsSphereVisible(centre, 1).
    Vector3 cameraPosition{};
    Vector3 cameraForward{};
    std::function<bool(const Vector3&, float)> sphereVisible;
};

// CEntryExitManager (pool of 400) with CEntryExit::IsInArea, TransitionStarted (0x43FFD0) and
// TransitionFinished (0x4404A0) as the state machine the executable runs over several steps
// from CEntryExitManager::Update (0x440D10).
class SA_CORE_API EntryExitManager {
public:
    // CEntryExitManager::Init; randomBool(50) is CGeneral::RandomBool for burglary houses.
    void Init(std::function<bool()> randomHalf = {});
    // CFileLoader::LoadEntryExit -> CEntryExitManager::AddOne (with LinkEntryExit).
    std::int32_t AddOne(const IplEntryExit& line);
    // CEntryExitManager::PostEntryExitsCreation (0x43F0A0, CGame::Init2): links the pairs whose
    // partner was added later.
    void PostEntryExitsCreation();
    // SWITCH_ENTRY_EXIT (0x07FB): bEnableAccess of every marker with the name.
    void SwitchEntryExit(const std::string& name, bool enable);
    // CEntryExitManager::Update (0x440D10).
    EntryExitFrame Update(const EntryExitInputs& inputs);

    const std::vector<EntryExit>& EntryExits() const { return pool_; }
    std::int32_t ExitEnterState() const { return exitEnterState_; }
    std::int32_t Active() const { return active_; }        // mp_Active
    std::int32_t SpawnPoint() const { return spawnPoint_; } // ms_spawnPoint
    bool Warping() const { return warping_; }              // ms_bWarping
    // The walk of CTaskComplexGotoDoorAndOpen: from the step it started until the host reports
    // the point reached (WalkFinished) or ControlSubTask's 1000 ms have passed.
    bool WalkActive(std::uint32_t timeMs) const;
    void WalkFinished() { walk_.active = false; }
    // CEntryExit::IsInArea (0x43E460).
    bool IsInArea(std::int32_t index, const Vector3& position) const;
    // CEntryExit::GetPositionRelativeToOutsideWorld (0x43EA00).
    Vector3 PositionRelativeToOutside(std::int32_t index, Vector3 position) const;
    // CEntryExitManager::GetPositionRelativeToOutsideWorld (0x43F150).
    Vector3 PositionRelativeToOutside(Vector3 position) const;
    // 0x43F4B0: the host supplies occupied pool indices in spatial-query traversal order.
    // The position's z component is ignored. Equal-distance candidates keep the first match.
    std::int32_t FindNearestEntryExit(const Vector3& position, float radius, std::int32_t excludedArea,
        const std::function<std::vector<std::int32_t>(const EntryExitSearchBounds&)>& query) const;
    // CEntryExitManager::GetEntryExitIndex (0x43EFD0): the pool walked from its end.
    std::int32_t GetEntryExitIndex(const std::string& name, std::uint16_t enabledFlags,
                                   std::uint16_t disabledFlags) const;
    // CEntryExitManager::DeleteOne (0x43FD50): the slot leaves the pool and the quad tree.
    void DeleteOne(std::int32_t index);
    // ms_entryExitStack / ms_entryExitStackPosn (4 entries at 0x96A720).
    std::int32_t StackPosition() const { return stackPosn_; }
    std::int32_t StackAt(std::int32_t i) const { return stack_[static_cast<std::size_t>(i)]; }
    // CEntryExitManager::EnableBurglaryHouses (0x43F180).
    void EnableBurglaryHouses(bool enable);
    // 0x440C40: keep permanent entries, remove temporary ones and clear restart state.
    // Store the returned visible-list count only when a transition was active.
    std::optional<std::int32_t> ShutdownForRestart(std::span<std::uint8_t*> visibleAreas,
        std::uint8_t previousArea,
        const std::function<void(std::int32_t)>& removeFromSpatialIndex = {});
    // 0x440B90: remove occupied slots, release pool storage, then release the host's spatial index.
    // Only stack depth is reset; call Init before using the manager again.
    void Shutdown(const std::function<void(std::int32_t)>& removeFromSpatialIndex = {},
                  const std::function<void()>& releaseSpatialIndex = {});
    bool burglaryHousesEnabled{};
    bool disabled{}; // ms_bDisabled, independent of temporary input/control restrictions.
    // The pool and the stack as a saved game or a test sets them.
    std::vector<EntryExit>& MutableEntryExits() { return pool_; }
    void SetStack(std::int32_t position, const std::array<std::int32_t, 4>& entries) {
        stackPosn_ = position;
        for (std::size_t i = 0; i < entries.size(); ++i) stack_[i] = entries[i];
    }

    // CEntryExitManager::Save (0x5D5970), block 25 of a saved game: ms_entryExitStackPosn (i32),
    // the stack as u16 pool indices, then for every used slot of the pool of 400 its index, its
    // flags (bEnableAccess as bit 14) and its link's index (-1 for none) as u16, and 0xFFFF.
    std::vector<std::uint8_t> Save() const;
    // CEntryExitManager::Load (0x5D55C0): the stack, then the flags and links of the slots named.
    // A free or missing slot is skipped (the executable resolves it to a null pointer). Returns
    // the bytes used, or 0 for a short block or a stack deeper than its four entries.
    std::size_t Load(const std::uint8_t* data, std::size_t size);

private:
    bool TransitionStarted(std::int32_t index, const EntryExitInputs& in, EntryExitFrame& out);
    bool TransitionFinished(std::int32_t index, const EntryExitInputs& in, EntryExitFrame& out);
    void AddEntryExitToStack(std::int32_t index);
    std::int32_t EntryExitToDisplayNameOf(std::int32_t index) const;
    std::int32_t LinkedOrThis(std::int32_t index) const;

    struct Walk {
        bool active{};
        std::uint32_t startMs{};
    };

    std::vector<EntryExit> pool_;
    // One more than the executable's 4: GetEntryExitToDisplayNameOf reads the slot at the
    // position, which can be one past the top.
    std::array<std::int32_t, 5> stack_{-1, -1, -1, -1, -1};
    std::int32_t stackPosn_{};
    std::int32_t exitEnterState_{};
    std::int32_t active_{-1};
    std::int32_t spawnPoint_{-1};
    bool warping_{};
    Walk walk_{};
    std::function<bool()> randomHalf_;
};

}
