#pragma once

#include "CarAI.h"
#include "PathFind.h"
#include "PoliceCars.h"
#include "PopCycle.h"
#include "SaCoreExport.h"
#include "Weather.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

namespace sa {

// CFileLoader::LoadVehicleObject (0x5B6F30) lines of the cars section of vehicles.ide as the
// population reads them: id, name, type, class (CVehicleModelInfo::m_nVehicleClass, -1 for
// "ignore") and frequency (left 0 for "ignore").
struct VehicleModelLine {
    std::int32_t id{-1};
    std::string name, type;
};
SA_CORE_API void LoadVehicleModels(std::string_view ideText, std::vector<PopulationModel>& models,
                                   std::vector<VehicleModelLine>& lines);

// CCarPathLink::OneWayLaneOffset (0x44DB00): where lane 0 starts, in lanes of 5.4 m from the
// navigation node, for a link with `toward` lanes in one direction and `away` in the other.
SA_CORE_API float OneWayLaneOffset(const PathNavigationNode& navigation);

// CPathFind::ThisNodeWillLeadIntoADeadEnd (0x44D310): walking on from `start` away from
// `previous`, the road ends before it branches. Links to nodes whose type nibble (flags bits
// 20..23) is 1..10 do not count as ways on.
SA_CORE_API bool ThisNodeWillLeadIntoADeadEnd(const PathFind& paths, PathNodeAddress start,
                                              PathNodeAddress previous);

// What CCarCtrl asks of the world.
struct CarCreationWorld {
    // TheCamera.IsSphereVisible.
    std::function<bool(const Vector3& centre, float radius)> isSphereVisible;
    // CWorld::FindObjectsKindaColliding(point, radius, 2D, vehicles and peds) found nothing.
    std::function<bool(const Vector3& point, float radius)> isAreaClear;
    // The length of a model's bounding box (max.y - min.y), for the slower big vehicles.
    std::function<float(std::int32_t model)> modelLength;
    // The radius of a model's bounding sphere (CColModel +0x24): the placed car's GetIsOnScreen
    // and its clearance (FindObjectsKindaColliding at its own radius). Null skips that clearance.
    std::function<float(std::int32_t model)> modelRadius;
    // CVehicle::GetVehicleAppearance == 2 (a bike) and the handling's transmission m_fMaxVelocity,
    // for the police cars (0x430861, FindPoliceCarSpeedForWantedLevel). Null: a car, 0.
    std::function<bool(std::int32_t model)> modelIsBike;
    std::function<float(std::int32_t model)> modelMaxVelocity;
};

struct CarCreationInputs {
    Vector3 playerCentre{};          // FindPlayerCentreOfWorld
    float cameraFrontXNorm{0.f}, cameraFrontYNorm{1.f}; // TheCamera.m_fCamFrontXNorm/YNorm
    float cameraFrontZ{};            // the camera matrix's forward z
    std::optional<Vector3> playerVehicleMoveSpeed; // FindPlayerVehicle()->m_vecMoveSpeed
    Vector3 playerSpeed{};           // FindPlayerSpeed: the player's vehicle's or ped's move speed
    std::optional<Vector3> cameraPosition; // TheCamera's position (null skips its distance test)
    std::uint32_t frameCounter{};    // CTimer::m_FrameCounter
    std::uint32_t timeInMs{};
    float generationDistMultiplier{1.f}; // TheCamera.m_fGenerationDistMultiplier
    float carDensityMultiplier{1.f};     // CCarCtrl::CarDensityMultiplier
    bool fewerCars{};                    // CCullZones::FewerCars
    bool moreCarsAndFewerPeds{};         // CPopulation::m_bMoreCarsAndFewerPeds
    bool cutsceneRunning{};              // CCutsceneMgr::ms_running (0xB5F851)
    CarSelectionInputs selection;        // what CPopCycle's car choice reads besides the zones
    // The police half (PoliceCars.h): the wanted level and pursuit limits; numLawEnforcerCars and
    // lastTimePoliceCarCreated are filled from CarCtrl by GenerateOneRandomCar itself.
    police::PoliceCarGeneration police;
    bool laRiotsActiveHere{};            // CGameLogic::LaRiotsActiveHere
    bool noRiotCops{};                   // 0xB72959
};

// CWorld::ClearCarsFromArea (0x566610, CLEAR_AREA_OF_CARS 0x03BA): a vehicle goes when
// min <= position <= max on each axis (a NaN coordinate keeps it).
SA_CORE_API bool IsInClearCarsBox(const Vector3& position, const Vector3& min, const Vector3& max);

// One car GenerateOneRandomCar decided to create: the model and where it stands. The car
// travels from `from` towards `to`; `position` is on the lane (`lane` of `lanes`) of the link.
struct CarCreation {
    std::int32_t model{-1};
    std::int32_t type{};             // the popcycle car type ChooseModel returned
    Vector3 linkPoint{};             // GenerateCarCreationCoors2's point on the link
    Vector3 position{};
    Vector3 forward{};
    Vector3 moveSpeed{};             // the speed of its curve, per frame (0x4318B2)
    PathNodeAddress from, to;
    float fraction{};
    std::int32_t lane{}, lanes{};
    AutoPilot pilot;                 // the car's CAutoPilot as GenerateOneRandomCar sets it
};

// The CCarCtrl state that outlives a call: the counters of cars in the world and
// GenerateCarCreationCoors2's cached start nodes.
class SA_CORE_API CarCtrl {
public:
    // CCarCtrl::MaxNumberOfCarsInUse (0x8A5B24).
    static constexpr std::int32_t kMaxNumberOfCarsInUse = 12;

    // The car counters GenerateOneRandomCar adds up (0x969094 .. 0x9690AC).
    std::int32_t numRandomCars{}, numLawEnforcerCars{}, numMissionCars{};
    std::int32_t numAmbulancesOnDuty{}, numFireTrucksOnDuty{};
    // CCarCtrl::CountDownToCarsAtStart: frames before the hundred attempts of a new game.
    std::int32_t countDownToCarsAtStart{2};
    std::uint32_t lastTimePoliceCarCreated{};  // 0x9690B8
    // Models whose vehicles.ide type is "bmx" (CVehicleModelInfo::m_nVehicleType 10).
    std::vector<std::int32_t> bmxModels;

    // The budget test at the head of GenerateOneRandomCar (0x430056..0x430164): there is
    // room for one more car.
    bool HasRoomForCar(const CarCreationInputs& inputs, const PopCycle& cycle) const;

    // CPathFind::Find2NodesForCarCreation (0x452090): the car node closest to the point and
    // the first of the next three closest that is not linked to it.
    static void Find2NodesForCarCreation(PathFind& paths, const Vector3& point, PathNodeAddress& first,
                                         PathNodeAddress& second, bool avoidSwitchedOff);

    // CCarCtrl::GenerateCarCreationCoors2 (0x424210): a walk of up to 30 car nodes (230 m of
    // links) from a node near the player for a link crossing the visible ring `visibleDist`
    // where a 5 m sphere is on screen, or the ring `invisibleDist` where it is not; the point
    // must lie on the side of `direction` that `inFront` asks for.
    struct Coors {
        Vector3 point{};
        PathNodeAddress first, second;
        float fraction{};
    };
    std::optional<Coors> GenerateCarCreationCoors2(PathFind& paths, const Vector3& centre, float directionX,
                                                   float directionY, float threshold, bool inFront,
                                                   float visibleDist, float invisibleDist, bool safeNodes,
                                                   bool noWater, std::uint32_t timeInMs,
                                                   const CarCreationWorld& world, CrtRandom& random);

    // CCarCtrl::GenerateOneRandomCar (0x430050) up to the choice of lane: the budget, the
    // model (CPopCycle's car choice), the direction the car should appear in, the creation
    // point, the nodes' traffic density, the clearance around the point and the lanes.
    std::optional<CarCreation> GenerateOneRandomCar(const CarCreationInputs& inputs, const PopCycle& cycle,
                                                    const TheZones& zones, const PopulationGroups& groups,
                                                    PathFind& paths, const CarCreationWorld& world,
                                                    CrtRandom& random);

    // CCarCtrl::GenerateRandomCars (0x4341C0) without trains, planes and emergency services:
    // a hundred attempts once the start countdown runs out, then two attempts a frame while
    // fewer than 45 random cars exist. `create` makes each car at once (so the next attempt's
    // clearance test sees it) and returns false when it could not; returns the cars made.
    int GenerateRandomCars(const CarCreationInputs& inputs, const PopCycle& cycle, const TheZones& zones,
                           const PopulationGroups& groups, PathFind& paths, const CarCreationWorld& world,
                           CrtRandom& random, const std::function<bool(const CarCreation&)>& create);

    // CCarCtrl::PossiblyRemoveVehicle's distance (0x424F80): beyond 170 m x the generation
    // multiplier on screen, 45 m off screen, 70 m with the camera looking straight down.
    static float RemovalDistance(bool onScreen, float cameraFrontZ, float generationDistMultiplier);
    // The second rule of PossiblyRemoveVehicle (0x425236..0x425373) for a car without an
    // owner: under real physics with a driving style that stops for cars (0 or 4), it has not
    // moved for more than 5 s (CAutoPilot +0x3B0, CarAI::UpdateCarAI), is off screen, more than
    // 22 m from the player and does not wait at a traffic light.
    static bool StuckCarIsRemoved(const AutoPilot& pilot, std::uint32_t timeInMs, bool onScreen,
                                  float distanceToPlayer, bool stopsForLight);

private:
    std::array<PathNodeAddress, 4> nodes_{};  // 0x969104, 0x969100, 0x9690FC, 0x9690F8
    Vector3 nodesCentre_{};                   // 0x9690EC
    std::uint32_t nodesTime_{};               // 0x9690E8
};

// CCarCtrl::apCarsToKeep / aCarsToKeepTime (0x969084 / 0x96907C): the two vehicles the player
// was in most recently, which CCarCtrl::PossiblyRemoveVehicle keeps out of range. The host
// names a vehicle by a nonzero handle of its own (0 is an empty entry, as the null pointer).
struct SA_CORE_API VehiclesOfInterest {
    std::array<std::uint32_t, 2> cars{};
    std::array<std::uint32_t, 2> times{};
    // CCarCtrl::RegisterVehicleOfInterest (0x423DE0), from CPlayerPed::ProcessControl (0x60F5B0)
    // each step the player is in a vehicle: the entry's time, else the first empty entry, else
    // the entry with the oldest time (the first of equal ones).
    void Register(std::uint32_t car, std::uint32_t timeInMs);
    // CCarCtrl::IsThisVehicleInteresting (0x423EA0).
    bool IsInteresting(std::uint32_t car) const;
    // CCarCtrl::RemoveFromInterestingVehicleList (0x423ED0 -> 0x1561040).
    void Remove(std::uint32_t car);
    // CCarCtrl::PruneVehiclesOfInterest (0x423F10), from CGame::Process (0x53C0B2): on frames
    // with (frameCounter & 63) == 19 and the player below z 950 (FCOMP, a NaN does not prune),
    // the entries registered more than 180000 ms ago (unsigned sum) are emptied.
    void Prune(std::uint32_t frameCounter, std::uint32_t timeInMs, float playerZ);
};

// The theme cheats that replace the zone's car groups, in the order CStreaming::StreamOneNewCar
// (body 0x1563B41..0x1563BAD) and IsCarModelNeededInCurrentZone (body 0x15704AF..0x15704549)
// test them: BeachParty (row 41) group 4, CountrysideInvasion (75) 3, AllCarsAreShit (46) 30,
// AllCarsAreGreat (47) 31, Ninja (44) 32, Funhouse (70) 33. -1 without a theme.
struct CarThemeCheats {
    bool beachParty{}, countrysideInvasion{}, allCarsAreShit{}, allCarsAreGreat{}, ninja{}, funhouse{};
};
SA_CORE_API int CheatCarGroup(const CarThemeCheats& cheats);
// CPopulation::DoesCarGroupHaveModelId (0x406F50, body 0x15642E0): the model among the
// group's first count entries.
SA_CORE_API bool CarGroupHasModel(const PopulationGroups& groups, int group, int model);

// CStreaming::StreamOneNewCar (0x40B4F0) without boats and the taxi preference: with a theme
// cheat's group (CheatCarGroup), a car of that group not loaded yet; else a car of a random
// popcycle group of the current zone not loaded yet.
SA_CORE_API std::int32_t StreamOneNewCar(const PopCycle& cycle, const TheZones& zones,
                                         const PopulationGroups& groups, CrtRandom& random, int cheatGroup = -1);

}
