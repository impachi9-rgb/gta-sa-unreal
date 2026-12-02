#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// CTrain from gta_sa.exe 1.0 US (docs/notes/trains.ru.md): the four tracks of data/paths, the
// stations, a carriage's place on its track and CTrain::ProcessControl on the rails. Floats
// follow the x87 code at 24-bit precision, operation by operation.
namespace sa {

// CTrainNode (10 bytes).
struct TrainNode {
    std::int16_t x{}, y{}, z{};   // eighths of a metre
    std::uint16_t distance{};     // thirds of a metre from the first node (read unsigned)
    std::uint8_t lighting{};      // tColLighting of the ground below, once looked up
    bool lightingFound{};
};

// Original node initialization retains coordinates, distance and lighting;
// unlike value-initializing TrainNode, it only resets lightingFound.
SA_CORE_API void InitializeTrainNode(TrainNode& node);
SA_CORE_API void SetTrainNodeX(TrainNode& node, float value);
SA_CORE_API void SetTrainNodeY(TrainNode& node, float value);
SA_CORE_API void SetTrainNodeZ(TrainNode& node, float value);
SA_CORE_API float GetTrainNodeX(const TrainNode& node);
SA_CORE_API float GetTrainNodeY(const TrainNode& node);
SA_CORE_API float GetTrainNodeZ(const TrainNode& node);
SA_CORE_API Vector3 GetTrainNodePosition(const TrainNode& node);
SA_CORE_API void SetTrainNodeDistance(TrainNode& node, float value);
SA_CORE_API float GetTrainNodeDistance(const TrainNode& node);

struct TrainTrack {
    std::vector<TrainNode> nodes; // pTrackNodes (0xC38024), NumTrackNodes (0xC38014)
    float totalLength{};          // arrTotalTrackLength (0xC37FEC)
};

// What CTrain reads from its model and handling line.
struct TrainModelInfo {
    float boundMinY{}, boundMaxY{}, boundMinZ{}; // CColModel bounding box (+0x04, +0x10, +0x08)
    float suspensionLowerLimit{};                // tHandlingData +0xBC
};

constexpr std::int32_t kModelTram = 449;
constexpr std::int32_t kModelFreight = 537;
constexpr std::int32_t kModelStreak = 538;
constexpr std::int32_t kModelFreightFlat = 569;
constexpr std::int32_t kModelStreakCarriage = 570;

// CTrain::m_nTrainFlags (+0x5B8, +0x5B9).
namespace train_flags {
constexpr std::uint8_t kInitialised = 0x01;          // set by the constructor
constexpr std::uint8_t kStoppedAtStation = 0x02;
constexpr std::uint8_t kPassengersCanEnterAndLeave = 0x04;
constexpr std::uint8_t kFrontCarriage = 0x08;
constexpr std::uint8_t kLastCarriage = 0x10;
constexpr std::uint8_t kMissionTrain = 0x20;
constexpr std::uint8_t kClockwise = 0x40;
constexpr std::uint8_t kStopsAtStations = 0x80;
constexpr std::uint8_t kNotOnARailRoad = 0x01;       // second byte
constexpr std::uint8_t kForceSlowDown = 0x02;
constexpr std::uint8_t kStreakModel = 0x04;
}

// The CTrain (and CVehicle / CPhysical / CEntity) fields the train code reads and writes.
struct Train {
    std::int32_t modelId{};
    TrainModelInfo model{};
    Matrix matrix{};
    Vector3 moveSpeed{};             // +0x44
    Vector3 turnSpeed{};             // +0x50
    float movingSpeed{};             // +0xD4 distance moved by the last step
    float contactBrightness{};       // +0x12C m_fContactSurfaceBrightness
    std::uint32_t entityFlags{};     // +0x1C
    std::uint32_t physicalFlags{};   // +0x40
    std::uint8_t status{};           // m_nStatus: 0 player, 4 as CreateMissionTrain leaves it
    std::uint8_t cruiseSpeed{};      // m_autoPilot.m_nCruiseSpeed (+0x3D0)
    bool locked{};                   // vehicleFlags +0x428 bit 3
    bool flag42A2{};                 // vehicleFlags +0x42A bit 1, set on pulled carriages
    bool warnedPeds{};               // vehicleFlags +0x429 bit 5
    std::uint16_t nodeIndex{};       // +0x5A0
    float speed{};                   // +0x5A4 metres per time step unit; above 1 a player's train derails
    float railDistance{};            // +0x5A8
    float length{};                  // +0x5AC offset from the carriage in front
    float gas{};                     // +0x5B0
    float brake{};                   // +0x5B4
    std::uint8_t flags{};            // +0x5B8
    std::uint8_t flags2{};           // +0x5B9
    std::uint32_t timeStoppedAtStation{}; // +0x5BC
    std::uint8_t trackId{};          // +0x5C0
    std::uint32_t timeCreated{};     // +0x5C4
    std::uint8_t passengerState{};   // +0x5CA
    std::uint8_t passengerCounts{};  // +0x5CB: low nibble to leave, high nibble to enter
    Train* prev{};                   // +0x5D0
    Train* next{};                   // +0x5D4
    // What the host takes from a step: AE_TRAIN_CLACK events and the player's pad/camera shake.
    std::uint32_t clacks{};
    bool shake{};
    // Set by the step that takes the train off the rails; the body's free physics is not ported.
    bool derailedThisStep{};
};

// The game state the train code reads, and the services it calls.
struct TrainWorld {
    float timeStep{};                   // CTimer::ms_fTimeStep
    std::uint32_t timeMs{};             // CTimer::m_snTimeInMilliseconds
    std::uint32_t previousTimeMs{};     // CTimer::m_snPreviousTimeInMilliseconds
    float dnBalance{1.f};               // 0x8D12C0
    float cityUnlocked{};               // CStats::GetStatValue(181)
    std::int16_t accelerate{}, brake{}; // CPad::GetAccelerate / GetBrake of the driver's pad
    Vector3 playerPosition{};           // FindPlayerCoors
    Vector3 cameraPosition{};           // TheCamera's position
    const Train* playerVehicle{};       // FindPlayerVehicle / the player ped's vehicle
    std::int16_t weatherRegion{};       // CWeather::WeatherRegion (2 is San Fierro)
    // CWorld::ProcessVerticalLine against buildings from a point to a height: whether it hit,
    // and the hit's CColPoint::m_nLightingB.
    std::function<bool(const Vector3& from, float toZ, std::uint8_t& lighting)> verticalLine;
    std::function<int()> rand;                                    // the CRT rand
    std::function<int(const Vector3&)> levelFromPosition;         // CTheZones::GetLevelFromPosition
    std::function<std::uint32_t(const Vector3&)> tunnelAttributes; // CCullZones::FindTunnelAttributesForCoors
    std::function<bool(std::int32_t)> modelLoaded;                // CStreaming's load state is 1
    std::function<void(std::int32_t)> requestModel;               // CStreaming::RequestModel(model, 8)
    std::function<void(std::int32_t)> releaseModel;               // SetModelIsDeletable + SetMissionDoesntRequireModel
    std::function<TrainModelInfo(std::int32_t)> modelInfo;        // bounds and handling of a model
    std::function<void(Train&)> removeRandomPassenger;            // CTrain::RemoveRandomPassenger
    std::function<void(Train&)> addNearbyPedAsRandomPassenger;    // CTrain::AddNearbyPedAsRandomPassenger
    std::function<void(Train&)> created;                          // a carriage entered the world
    std::function<void(Train&)> removing;                         // a carriage is about to be deleted
};

class SA_CORE_API Trains {
public:
    // dllexport instantiates every special member of an exported class; the copy ones would copy
    // move-only members (editor targets build SaGameCore as a DLL). Not copyable, movable.
    Trains() = default;
    Trains(const Trains&) = delete;
    Trains& operator=(const Trains&) = delete;
    Trains(Trains&&) = default;
    Trains& operator=(Trains&&) = default;
    static constexpr int kTracks = 4;
    static constexpr int kStations = 6;
    // The track files in the order CTrain::InitTrains reads them.
    static constexpr const char* kTrackFiles[kTracks] = {"tracks.dat", "tracks3.dat", "tracks2.dat", "tracks4.dat"};
    // The carriage models of the sixteen train types (0x8D44F8), zero-terminated.
    static const std::array<std::array<std::int32_t, 16>, 16> kTrainTypes;

    std::array<TrainTrack, kTracks> tracks;
    // aStationCoors (0x8D48F8): replaced by the flagged nodes of tracks.dat.
    std::array<Vector3, kStations> stationCoors{{{1741.f, -1954.f, 15.f}, {1297.f, -1898.f, 3.f},
                                                 {-1945.f, 128.f, 29.f},  {1434.f, 2632.f, 13.f},
                                                 {2783.f, 1758.f, 12.f},  {2865.f, 1281.f, 12.f}}};
    std::array<float, kStations> stationDist{}; // StationDist (0xC38034)

    // GenTrain_* (0xC37FFC..0xC38010), the type counter (0xC38064) and the station flag (0xC38068).
    std::uint32_t genTrack{}, genTrainConfig{}, genNode{}, genStatus{}, genCounter{};
    std::uint8_t genDirection{};
    bool disableRandomTrains{};
    bool nearStation{};

    // The trains of the vehicle pool in slot order (the exe walks the pool from its last slot).
    std::vector<std::unique_ptr<Train>> pool;

    // CTrain::ReadAndInterpretTrackFile (0x6F55D0): the file's bytes into a track; with
    // recordStations (the first track) the flagged nodes replace the station coordinates.
    void ReadAndInterpretTrackFile(const std::string& bytes, int track, bool recordStations);
    // CTrain::InitTrains (0x6F7440) with the four files' bytes in kTrackFiles order.
    void InitTrains(const std::array<std::string, kTracks>& files);

    // CTrain::FindClosestTrackNode (0x6F6BD0).
    std::int32_t FindClosestTrackNode(const Vector3& position, std::int32_t& track) const;
    // CTrain::FindCoorsFromPositionOnTrack (0x6F59E0): false (out untouched) when no segment holds it.
    bool FindCoorsFromPositionOnTrack(float railDistance, std::int32_t track, Vector3& out) const;
    // CTrain::FindNextStationPositionInDirection (0x6F5F00).
    void FindNextStationPositionInDirection(bool clockwise, float distance, float& stationDistance,
                                            std::int32_t& station) const;
    // CTrain::FindMaximumSpeedToStopAtStations (0x6F5BA0): true within 5 m of a station.
    bool FindMaximumSpeedToStopAtStations(const Train& train, float& speed) const;
    // CTrain::FindPositionOnTrackFromCoors (0x6F6CC0).
    void FindPositionOnTrackFromCoors(Train& train, TrainWorld& world);
    // CTrain::SetNewTrainPosition (0x6F7140).
    void SetNewTrainPosition(Train& train, const Vector3& position, TrainWorld& world);
    // CTrain::IsNextStationAllowed (0x6F7260) and SkipToNextAllowedStation (0x6F72F0, without its
    // CStreaming::LoadScene and clock advance, which the host does).
    bool IsNextStationAllowed(const Train& train, const TrainWorld& world) const;
    void SkipToNextAllowedStation(Train& train, const TrainWorld& world, std::int32_t* station = nullptr) const;

    // CTrain::ProcessControl (0x6F86A0) on the rails.
    void ProcessControl(Train& train, TrainWorld& world);

    // CTrain::CTrain (0x6F6030): the train fields of a new carriage.
    Train* NewTrain(std::int32_t modelId, TrainWorld& world);
    // CTrain::CreateMissionTrain (0x6F7550); nodeIndex < 0 takes the node closest to position.
    void CreateMissionTrain(const Vector3& position, bool clockwise, std::uint32_t trainType, Train** first,
                            Train** last, std::int32_t nodeIndex, std::int32_t trackId, bool missionTrain,
                            TrainWorld& world);
    // CTrain::DoTrainGenerationAndRemoval (0x6F7900).
    void DoTrainGenerationAndRemoval(TrainWorld& world);

    // 0x6F5E20, 0x6F5E50, 0x6F5E70, 0x6F5E90, 0x6F5EB0, 0x6F5CD0.
    static void SetTrainSpeed(Train& train, float speed);
    static void SetTrainCruiseSpeed(Train& train, float speed);
    static Train* FindCaboose(Train* train);
    static Train* FindEngine(Train* train);
    static Train* FindCarriage(Train* train, std::uint8_t carriage);
    static std::uint32_t FindNumCarriagesPulled(const Train& train);
    // 0x6F5DC0, 0x6F5DF0, 0x6F6A20, 0x6F6AA0, 0x6F6B60.
    void RemoveOneMissionTrain(Train* train, TrainWorld& world);
    static void ReleaseOneMissionTrain(Train* train);
    void RemoveMissionTrains(TrainWorld& world);
    void RemoveAllTrains(TrainWorld& world);
    void ReleaseMissionTrains(const TrainWorld& world);

    // CTrainNode::GetLightingFromCollision (0x6F5F80).
    std::uint8_t NodeLighting(TrainNode& node, TrainWorld& world) const;
    // CGameLogic::CalcDistanceToForbiddenTrainCrossing (0x4418E0).
    static float CalcDistanceToForbiddenTrainCrossing(const Vector3& point, const Vector3& moveSpeed,
                                                      bool ignoreMoveSpeed, Vector3& out, float cityUnlocked);

private:
    void Delete(Train* train, TrainWorld& world);
};

}
