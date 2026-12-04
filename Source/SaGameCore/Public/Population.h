#pragma once

#include "PathFind.h"
#include "PedAttractors.h"
#include "ShelterAttractor.h"
#include "PedStats.h"
#include "PopCycle.h"
#include "SaCoreExport.h"
#include "Weather.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace sa {

// What the population code asks of the world: CCamera::IsSphereVisible and
// CWorld::FindGroundZFor3DCoord (z of the first surface below the point, if any).
struct PopulationWorld {
    std::function<bool(const Vector3& centre, float radius)> isSphereVisible;
    std::function<std::optional<float>(const Vector3& point)> groundZ;
    // CPedPlacement::IsPositionClearForPed (0x616860) with this radius, already resolved from
    // -1 (sa::IsPositionClearForPed over the host's entities).
    std::function<bool(const Vector3& point, float radius)> isPositionClearForPed;
    // CPopulation::IsSkateable (0x6114C0), asked for skater models (stat 40). Without it the
    // place counts as skateable and Population::unported has kUnportedSkateable.
    std::function<bool(const Vector3& point)> isSkateable;
    // The bounding sphere radius of a ped model's collision (CColModel of ms_colModelPed1), which
    // the couple path passes to IsPositionClearForPed.
    float pedColRadius{1.0f};
    // GeneratePedsAtAttractors (0x615970): CWorld::FindObjectsInRange over the buildings and
    // objects (3D, at most 512) with their 2dfx effects. Without it no ped is made at attractors
    // and Population::unported has kUnportedAttractors.
    std::function<void(const Vector3& centre, float radius, std::vector<AttractorEntity>& out)> findAttractorEntities;
    // CPedPlacement::FindZCoorForPed (0x616920) for PlacePedAtEffect; without it z stays.
    std::function<void(Vector3& position)> findZCoorForPed;
    // The peds of the pool besides Peds() (the player on foot or in a car, peds in vehicles):
    // AddPedAtAttractor keeps 0.35 m from every ped.
    std::function<void(std::vector<Vector3>& out)> otherPedPositions;
};

struct PedCreationCoors {
    Vector3 position{};
    PathNodeAddress first, second;
    float fraction{};
};

// CPathFind::GeneratePedCreationCoors (0x44E790), read in the gta_sa.exe 1.0 US disassembly:
// 300 attempts at a random pedestrian node of the region of (x, y) within maxDist + 30, both
// ends of one of its links denser than a random threshold (0..15), one end inside maxDist;
// five random points along the link, on screen between minDist and maxDist, off screen
// between minDistOffscreen and maxDistOffscreen on a coin flip; the ground 2 m above must be
// found within 3 m.
SA_CORE_API std::optional<PedCreationCoors> GeneratePedCreationCoors(
    const PathFind& paths, float x, float y, float minDist, float maxDist, float minDistOffscreen,
    float maxDistOffscreen, bool allowSwitchedOff, const PopulationWorld& world, CrtRandom& random,
    bool* failedOnGround = nullptr);

// CPathFind::TakeWidthIntoAccountForCoors (0x44DA30): a random sideways offset of up to
// 7 x the narrower node width x 0.00775 in x and y.
SA_CORE_API void TakeWidthIntoAccountForCoors(const PathFind& paths, PathNodeAddress first, PathNodeAddress second,
                                              std::uint16_t randomValue, float& x, float& y);

// CFileLoader::LoadPedObject (0x5B7420) lines of the peds section of an IDE file as the
// population reads them: id, name, ped type, stat, cars-can-drive mask (bit 0x1000: may
// walk) and the race CPopulation::FindPedRaceFromName (0x5B6D40) takes from the name.
SA_CORE_API void LoadPedModels(std::string_view ideText, const PedStats& stats, std::vector<PopulationModel>& out);

// One random ped of CPopulation's pool.
struct PopulationPed {
    std::int32_t id{};
    std::int32_t model{-1};
    std::int32_t pedType{};
    Vector3 position{};
    float heading{};
    std::uint32_t timeTillWeNeedThisPed{};
    float removalDistMultiplier{1.0f}; // CPed::m_fRemovalDistMultiplier
    bool cullExtraFarAway{};
    bool fadeOut{};                // CPed::bFadeOut
    // CVisibilityPlugins::GetClumpAlpha of the ped's clump: CClumpModelInfo::CreateInstance
    // leaves 255, AddToPopulation sets 0 (0x614D3D), StepPedClumpAlpha moves it each frame.
    std::int32_t alpha{255};
    bool onScreen{};               // CEntity::GetIsOnScreen, set by the host each frame
    // CPedGroupMembership::IsFollower of the player's group: CPed::CanBeDeleted (0x5DF100) says
    // no, and CPopulation::ManagePed keeps the ped (0x611FD7). Set by the host.
    bool playerGroupFollower{};
    // The attractor AddPedAtAttractor (0x614210) made the ped at: the host's entity and the
    // effect index, -1 for a ped AddToPopulation made.
    std::int32_t attractorEntity{-1};
    std::int32_t attractorEffect{-1};
    // A seat, step or shelter attractor's ped CTaskComplexGoToAttractor put at its slot at once
    // (InstantAttractorArrival, PedAttractorUse.h): the host runs its CTaskComplexUseAttractor
    // and calls LeaveAttractor when it ends. attractorPosition: the attractor's m_vPos.
    bool usingAttractor{};
    std::int8_t attractorType{-1};
    Vector3 attractorPosition{};
};

// CPed::ProcessControl (0x5E8E49..0x5E8E84): the ped's clump alpha after this frame. A ped
// fading out loses 8 down to 0, any other gains 16 up to 255 (from 0: 16 frames).
SA_CORE_API std::int32_t StepPedClumpAlpha(std::int32_t alpha, bool fadeOut);

// An entity CWorld::FindObjectsKindaColliding finds: CEntity::GetBoundCentre and the radius of
// its model's collision bounding sphere.
struct PlacementEntity {
    Vector3 boundCentre{};
    float boundRadius{};
};

// CPedPlacement::IsPositionClearForPed (0x616860) as CPopulation::AddToPopulation calls it
// (0x614C8F): FindObjectsKindaColliding (0x568B80, per sector list 0x565000) in 2D for the
// vehicles, peds and objects; clear when no entity's bound centre is closer than its own
// radius plus `radius` (a radius of -1, 0x858C1C, becomes 0.75).
SA_CORE_API bool IsPositionClearForPed(const Vector3& point, float radius, const std::vector<PlacementEntity>& entities);

struct PopulationInputs {
    Vector3 playerCentre{};       // FindPlayerCentreOfWorld
    std::uint32_t timeInMs{};
    std::uint8_t currArea{};      // CGame::currArea
    float vehicleSpeed2D{-1.0f};  // the player vehicle's m_vecMoveSpeed.Magnitude2D(), -1 on foot
    float generationDistMultiplier{1.0f}; // TheCamera.m_fGenerationDistMultiplier
    float pedDensityMultiplier{1.0f};     // CPopulation::PedDensityMultiplier
    Vector3 playerPedPosition{};  // FindPlayerPed()->GetPosition(): the couple path's distance
    bool fewerPeds{};             // CCullZones::FewerPeds (0x72DD90): player cull flag 0x400
    std::int32_t wantedLevel{};   // FindPlayerWanted()->m_nWantedLevel: above 0 cops may use switched-off nodes
    std::uint8_t hour{};          // CClock::ms_nGameClockHours: sunbathers only from 8 to 19
    bool dontCreateCivilians{};   // CGameLogic::DontCreateCivilians and its global switch
    bool cutscene{};
    bool reducedTraffic{};        // CCheat::m_aCheatsActive[74] (0x96917A): AddToPopulation makes no ped
    bool cameraLookingAround{};   // sniper/camera modes or looking left/right/behind
    PedSelectionInputs selection; // what PopCycle::FindNewPedType reads besides the zones
    bool inPoliceStation{};       // CPopulation::bInPoliceStation (0xC0FCB6, CEntryExit::GenerateAmbientPeds)
    std::int32_t defaultCopModel{-1}; // CStreaming::GetDefaultCopModel (0x407C00), asked in a police station
    std::uint32_t extraPeds{};     // Live in-vehicle peds owned by the host, included in total.
};

struct PopulationSpawn {
    std::int32_t id{};
    std::int32_t model{-1};
    std::int32_t pedType{};
    Vector3 position{};
    float heading{};
};

// CStreaming's ped slots (ms_pedsLoaded, ms_numPedsLoaded) and CStreaming::StreamZoneModels
// (0x40A560): on a new zone type the slots are emptied and refilled with at least four models,
// afterwards one slot whose model has no references is replaced every 300 calls.
// CPopCycle::PickPedMIToStreamInForCurrentZone picks the models. The gang members:
// StreamZoneModels_Gangs (0x40AA10) requests two models of each gang the zone has, and every
// 551 calls StreamZoneModels moves each loaded gang on to the next two of its group.
// A model the exe only makes deletable (SetModelIsDeletable) stays loaded here: the port has no
// streaming memory limit that would remove it (CStreaming::RemoveLeastUsedModel).
class SA_CORE_API PedStreaming {
public:
    std::array<std::int32_t, 8> pedsLoaded{-1, -1, -1, -1, -1, -1, -1, -1};
    std::int32_t numPedsLoaded{};
    std::uint16_t loadedGangs{};    // CStreaming::ms_loadedGangs (0x8E4BAC)
    std::uint16_t loadedGangCars{}; // CStreaming::ms_loadedGangCars (0x8E4BA8)
    // The models to request this call; the slots already name them. themeCheat is
    // CCheat::IsZoneStreamingAllowed (0x407410), true while a cheat of themed peds is on: the
    // zone streams nothing then (0x40A575).
    std::vector<std::int32_t> StreamZoneModels(const PopCycle& cycle, const TheZones& zones,
                                               const PopulationGroups& groups, unsigned worldZone,
                                               CrtRandom& random, bool themeCheat = false);
    // CStreaming::StreamPedsIntoRandomSlots (0x40BDA0, body 0x15703E0): slot i takes models[i]
    // (>= 0), is emptied (-2) or kept (-1); returns the models to request (RequestModel flag 8).
    // The models a slot lets go are made deletable in the exe; here they stay loaded.
    std::vector<std::int32_t> StreamPedsIntoRandomSlots(const std::array<std::int32_t, 8>& models);
    // The ped half of StreamZoneModels_Gangs: the models to request. gangsControlStreets is the
    // cheat flag 0x96915B. CGangWars::TellStreamingWhichGangsAreNeeded is not ported (no gang
    // wars yet) and the gang car groups are not streamed by it.
    std::vector<std::int32_t> StreamZoneModelsGangs(const PopCycle& cycle, const TheZones& zones,
                                                    const PopulationGroups& groups,
                                                    bool gangsControlStreets);
    std::int32_t PickPedMIToStreamInForCurrentZone(const PopCycle& cycle, const TheZones& zones,
                                                   const PopulationGroups& groups, unsigned worldZone,
                                                   CrtRandom& random);

private:
    void StreamGangMembers(const PopulationGroups& groups, std::vector<std::int32_t>& requests);
    std::int64_t currentZoneType_{-1};       // CStreaming::ms_currentZoneType
    std::int32_t timeBeforeNextLoad_{};      // 0x9654CC
    std::int32_t timeBeforeNextGangLoad_{};  // 0x9654D0
    std::int32_t currentGangMemberToLoad_{}; // 0x9654D4 (CurrentGangMemberToLoad)
    std::array<std::int32_t, 18> nextPedToLoadFromGroup_{}; // CStreaming::ms_NextPedToLoadFromGroup
};

// CWorld::ClearExcitingStuffFromArea (0x56A0D0, CLEAR_AREA 0x0395): a ped or vehicle goes when
// (y - cy)^2 + (x - cx)^2 < radius^2, in floats; the height does not count.
SA_CORE_API bool IsInClearAreaRadius(const Vector3& position, const Vector3& centre, float radius);

// What CPopulation::AddToPopulation (0x614720) asks of the rest of the game. Population::Update
// fills it from the popcycle, zones, groups and paths; the oracle test from its fixture.
struct AddToPopulationSteps {
    // CPopCycle::FindNewPedType (0x60FBD0).
    std::function<PopulationSelection(bool noGangs, bool noCops)> findNewPedType;
    // CPopulation::ChooseCivilianCoupleOccupations (0x613180): the two models, -1 when none.
    std::function<std::pair<std::int32_t, std::int32_t>()> chooseCoupleOccupations;
    // CPathFind::GeneratePedCreationCoors (0x44E790).
    std::function<std::optional<PedCreationCoors>(float minDist, float maxDist, float minDistOffscreen,
                                                  float maxDistOffscreen, bool allowSwitchedOff)>
        generateCoors;
    // The node's density (CPathNode byte 0x1A & 15).
    std::function<unsigned(PathNodeAddress)> nodeDensity;
    // CPathFind::TakeWidthIntoAccountForCoors (0x44DA30).
    std::function<void(PathNodeAddress, PathNodeAddress, std::uint16_t randomValue, float& x, float& y)> takeWidth;
};

// The ChooseCivilianCoupleOccupations (0x613180) half of AddToPopulation: in San Fierro (world
// zone 1) a rand() & 0x10 coin makes a same-sex couple (rand() & 0x20: two women), otherwise a man
// and a woman; the second model has to have stats compatible with the first; a skater (stat 40)
// pairs only with a skater. Returns -1, -1 when there is no couple.
SA_CORE_API std::pair<std::int32_t, std::int32_t> ChooseCivilianCoupleOccupations(
    const CivilianOccupationInputs& inputs, unsigned worldZone, const PopulationGroups& groups,
    const PopCycle& cycle, const TheZones& zones, CrtRandom& random);

// CPopulation's ambient ped creation and removal (CPopulation::Update without couples, gangs
// placed as groups and interiors; peds at attractors do not use them). Cars are CarCtrl's.
class SA_CORE_API Population {
public:
    // CPopulation::MaxNumberOfPedsInUse, NumberOfPedsInUseInterior (0x8D2538, 0x8D253C).
    static constexpr std::uint32_t kMaxNumberOfPedsInUse = 25;
    static constexpr std::uint32_t kNumberOfPedsInUseInterior = 40;

    // CPopulation::PedCreationDistMultiplier (0x6116C0).
    static float PedCreationDistMultiplier(float vehicleSpeed2D);
    // The ped budget AddToPopulation (0x614720) compares ms_nTotalPeds with: min(25, the
    // popcycle's other + cops + gangs + dealers), 40 inside, x 0.6 with fewer peds, x density.
    static float PedBudget(const PopCycleState& cycle, std::uint8_t currArea, bool fewerPeds, float density);

    // What AddToPopulation could not do as the exe does (bits of `unported`); the host logs each once.
    static constexpr std::uint32_t kUnportedCoupleSecondPed = 1; // only the couple's first ped is made
    static constexpr std::uint32_t kUnportedGangGroup = 2;       // PlaceGangMembers: one member, no group
    static constexpr std::uint32_t kUnportedSunbathing = 4;      // the sunbathing placement on a beach
    static constexpr std::uint32_t kUnportedSkateable = 8;       // IsSkateable without a world callback
    static constexpr std::uint32_t kUnportedAttractors = 16;     // no world for GeneratePedsAtAttractors
    static constexpr std::uint32_t kUnportedForcedCops = 32;     // the cops forced at wanted level > 2
    static constexpr std::uint32_t kUnportedAttractorUse = 64;   // CTaskComplexUseAttractor and its queue
    std::uint32_t unported{};

    // CPopulation::Update(true): ManagePopulation, then while the start countdown runs (5 frames
    // after Initialise, 10 after a resurrection) nothing, when it ends GeneratePedsAtStartOfGame
    // (0x615C90: 100 AddToPopulation(10, 50.5 m x multiplier, 10, 50.5 m x multiplier)), and on
    // every other frame one AddToPopulation (0x614720) with the creation distances of 0x616650.
    // Returns the peds created this frame; removed peds leave Peds().
    // Every ped in Peds() holds one reference to its model (CBaseModelInfo::m_nRefCount):
    // Update adds it for the peds it creates and releases it for the peds it removes, so a ped
    // a host pushes into Peds() must hold one too.
    std::vector<PopulationSpawn> Update(const PopulationInputs& inputs, const PopCycle& cycle, const TheZones& zones,
                                          PopulationGroups& groups, const PathFind& paths,
                                          const PopulationWorld& world, CrtRandom& random);
    // CPopulation::AddToPopulation (0x614720) once: true when the ped count was below the budget
    // (the exe's return value); the peds it makes go into Peds() and `out`.
    bool AddToPopulation(const PopulationInputs& inputs, const PopCycleState& cycle, float minDist, float maxDist, float minDistOffscreen,
                         float maxDistOffscreen, const AddToPopulationSteps& steps, PopulationGroups& groups,
                         const PopulationWorld& world, CrtRandom& random, std::vector<PopulationSpawn>& out);
    // CPopulation::GeneratePedsAtAttractors (0x615970) with the population's own AddPedAtAttractor
    // (0x614210): the peds it makes go into Peds() and `out`. Returns how many.
    std::int32_t GeneratePedsAtAttractors(const PopulationInputs& inputs, const GenerateAtAttractorsInputs& at,
                                          PopulationGroups& groups, const PopCycle& cycle, const TheZones& zones,
                                          const PopulationWorld& world, CrtRandom& random,
                                          std::vector<PopulationSpawn>& out);
    // CPedAttractorManager::BroadcastDeparture (0x5EC980, 0x5EC660) for a ped whose use of a
    // seat, step or shelter attractor ended (usingAttractor): the shelter re-tasks the peds still
    // on their way (ShelterBroadcastDeparture), the ped leaves the attractor, an empty attractor
    // goes. False when the ped is not using one.
    bool LeaveAttractor(std::int32_t pedId, CrtRandom& random);
    const ShelterDisplacements& ShelterPool() const { return shelterDisplacements_; }
    PedAttractorRegistry& Attractors() { return attractors_; }
    const PedAttractorRegistry& Attractors() const { return attractors_; }
    // DAT_00C0EC23: Initialise sets 5, CGameLogic::ResetStuffUponResurrection (0x442A86) 10.
    void SetGenerationCountdown(std::uint8_t frames) { startCountdown_ = frames; }
    std::uint8_t GenerationCountdown() const { return startCountdown_; }

    // The ped part of CWorld::ClearExcitingStuffFromArea (0x56A0D0): every ambient ped within
    // the radius (IsInClearAreaRadius) goes through CPopulation::RemovePed unless `keep` says
    // it follows the player's group (CPedGroupMembership::IsFollower). The ambient peds are
    // random peds, which CPed::CanBeDeleted allows. Returns how many went; they leave Peds()
    // and are reported by TakeRemoved like the peds Update removes.
    std::int32_t ClearArea(const Vector3& centre, float radius, PopulationGroups& groups,
                           const std::function<bool(const PopulationPed&)>& keep = {});
    // CPopulation::ManagePed (0x611FC0) for one ped: false when it is removed.
    bool ManagePed(PopulationPed& ped, const PopulationInputs& inputs) const;

    std::vector<PopulationPed>& Peds() { return peds_; }
    const std::vector<PopulationPed>& Peds() const { return peds_; }
    std::uint32_t TotalPeds() const { return static_cast<std::uint32_t>(peds_.size()); }
    std::vector<std::int32_t> TakeRemoved() { return std::exchange(removed_, {}); }

private:
    // The ped leaves Peds(): its model reference and its attractor go (CPopulation::RemovePed).
    void ForgetPed(const PopulationPed& ped, PopulationGroups& groups);
    PedAttractorRegistry attractors_;
    ShelterDisplacements shelterDisplacements_; // CPedShelterAttractor::ms_displacements (0xC0986C)
    std::vector<PopulationPed> peds_;
    std::vector<std::int32_t> removed_;
    std::int32_t nextId_{1};
    std::uint8_t startCountdown_{5};
};

}
