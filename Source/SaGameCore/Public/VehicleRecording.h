#pragma once

#include "SaCoreExport.h"
#include "VehiclePhysics.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace sa {

struct SA_CORE_API VehicleRecordingLineRenderer {
    virtual ~VehicleRecordingLineRenderer() = default;
    // The host owns the vertex buffer; indices are already prepared when Transform is called.
    virtual bool Transform(std::int32_t points, std::span<const std::uint16_t> indices) = 0;
    virtual void Draw(std::span<const std::uint16_t> indices) = 0;
    virtual void End() = 0;
};

// CVehicleStateEachFrame (0x20 bytes), the record of carrecNNN.rrr as the executable reads it:
// the byte fields are signed (movsx at 0x459A91..0x459AC1).
struct VehicleRecordingFrame {
    std::uint32_t time{};
    std::int16_t velocity[3]{};  // / 16383.5
    std::int8_t right[3]{};      // / 127
    std::int8_t top[3]{};        // / 127 (the forward axis)
    std::int8_t steer{};         // * 0.05
    std::int8_t gas{};           // * 0.01
    std::int8_t brake{};         // * 0.01
    std::uint8_t handbrake{};
    Vector3 position{};
};
static_assert(sizeof(VehicleRecordingFrame) == 0x20);

// The CVehicle fields CVehicleRecording reads and writes besides the physics state.
struct VehicleRecordingCar {
    VehiclePhysicsState* physics{};
    std::int32_t vehicleType{};    // +0x590: 9 a bike (its +0x614 bits 3 and 4 are cleared)
    std::int32_t vehicleSubType{}; // +0x594: 6 a train (FindPositionOnTrackFromCoors after a frame)
    std::uint8_t bikeFlags{};      // CBike +0x614
    std::int8_t recordingId{-1};   // m_autoPilot.m_vehicleRecordingId (+0x424)
    std::uint8_t carMission{};     // m_autoPilot.m_nCarMission (+0x3BA): 34 follow the recorded path
    bool renderScorched{};         // physicalFlags bRenderScorched (0x20000000): the playback stops
};

// CVehicleRecording (0x459390..0x45A980) from the executable: the streamed recordings and the
// sixteen playbacks that replay them on their cars.
class SA_CORE_API VehicleRecording {
public:
    static constexpr int kPlaybacks = 16;
    static constexpr int kFiles = 475;           // TOTAL_RRR_MODEL_IDS
    static constexpr std::int32_t kFirstModelId = 25755; // RRRToModelId(0)
    static constexpr std::uint8_t kMissionFollowRecordedPath = 34;

    struct Path {
        std::int32_t number{};
        std::vector<VehicleRecordingFrame> frames; // m_pData (empty: not loaded)
        bool loaded{};
        std::int8_t refCount{};
    };

    // Init (0x459390).
    void Init();
    void InitAtStartOfGame(); // 0x45A1B0; clears recording data then performs Init
    void ShutDown(); // 0x459400; unloads all present buffers, not active playback metadata
    void RemoveAllRecordingsThatArentUsed(); // 0x45A160
    static void RenderLineSegment(std::int32_t& points, VehicleRecordingLineRenderer& renderer); // 0x459F00
    static void Render(); // 0x459F70; PC no-op
    // RegisterRecordingFile (0x459F80): "carrec%d" / "CARREC%d", 850 when neither matches.
    std::int32_t RegisterRecordingFile(const std::string& name);
    // Load (0x45A8F0): the streamed bytes, cut at the first later frame of time 0, then smoothed.
    void Load(std::int32_t recordId, const std::vector<std::uint8_t>& bytes);
    // SmoothRecording (0x45A0F0).
    void SmoothRecording(std::int32_t recordId);
    // FindIndexWithFileNameNumber (0x459FF0): 0 when no file has the number.
    std::int32_t FindIndexWithFileNameNumber(std::int32_t number) const;
    bool HasRecordingFileBeenLoaded(std::int32_t number) const;
    // RequestRecordingFile (0x45A020): CStreaming::RequestModel of the file's model; the host
    // streams it in (TakeRequests, then Load).
    void RequestRecordingFile(std::int32_t number);
    void RemoveRecordingFile(std::int32_t number);
    std::vector<std::int32_t> TakeRequests();
    // The CStreaming::RemoveModel calls made (model ids), for the host.
    std::vector<std::int32_t> TakeRemovedModels();

    void StartPlaybackRecordedCar(VehicleRecordingCar* car, std::int32_t number, bool useCarAI, bool looped);
    void StopPlaybackRecordedCar(VehicleRecordingCar* car);
    void StopPlaybackWithIndex(int playback);
    void PausePlaybackRecordedCar(VehicleRecordingCar* car);
    void UnpausePlaybackRecordedCar(VehicleRecordingCar* car);
    void SetPlaybackSpeed(VehicleRecordingCar* car, float speed);
    void ChangeCarPlaybackToUseAI(VehicleRecordingCar* car);
    bool IsPlaybackGoingOnForCar(const VehicleRecordingCar* car) const;
    // IsPlaybackPausedForCar (0x4595A0) answers false whatever the state.
    bool IsPlaybackPausedForCar(const VehicleRecordingCar*) const { return false; }
    void SetRecordingToPointClosestToCoors(int playback, const Vector3& position);
    // Host collision work occurs at the native call boundary, before stop/unload bookkeeping.
    void SkipForwardInRecording(VehicleRecordingCar* car, float distance,
        const std::function<void(VehicleRecordingCar&)>& collisionCheck); // 0x459D10
    void SkipToEndAndStopPlaybackRecordedCar(VehicleRecordingCar* car,
        const std::function<void(VehicleRecordingCar&)>& collisionCheck); // 0x45A4A0

    // SaveOrRetrieveDataForThisFrame (0x45A610), once per game frame: timeMs is
    // CTimer::m_snTimeInMilliseconds, pppPreviousMs m_snPPPPreviousTimeInMilliseconds (four
    // frames back; the step is a quarter of that span). The cars a frame was restored into are
    // returned: the host runs ProcessControlCollisionCheck, RemoveAndAdd, the train track fit and
    // MarkSurroundingEntitiesForCollisionWithTrain for them.
    std::vector<VehicleRecordingCar*> SaveOrRetrieveDataForThisFrame(std::uint32_t timeMs, std::uint32_t pppPreviousMs,
                                                                     bool replayPlayback = false);

    static void RestoreInfoForMatrix(Matrix& matrix, const VehicleRecordingFrame& frame);
    static void RestoreInfoForCar(VehicleRecordingCar& car, const VehicleRecordingFrame& frame, bool pause);
    static void InterpolateInfoForCar(VehicleRecordingCar& car, const VehicleRecordingFrame& frame, float t);

    struct Playback {
        VehicleRecordingCar* car{};
        const std::vector<VehicleRecordingFrame>* buffer{};
        std::int32_t index{};   // PlaybackIndex: a byte offset, as the executable keeps it
        std::int32_t size{};    // PlaybackBufferSize in bytes
        float runningTime{};
        float speed{1.f};
        bool goingOn{}, looped{}, paused{}, useCarAI{};
        std::int32_t streamingIndex{};
    };
    const Playback& PlaybackAt(int i) const { return playbacks_[i]; }
    const Path& PathAt(std::int32_t recordId) const { return paths_[recordId]; }
    std::int32_t NumPlayBackFiles() const { return numFiles_; }

private:
    int FindVehicleRecordingIndex(const VehicleRecordingCar* car) const;
    void RemovePath(std::int32_t recordId);

    std::array<Path, kFiles> paths_{};
    std::int32_t numFiles_{};
    std::array<Playback, kPlaybacks> playbacks_{};
    std::vector<std::int32_t> requests_, removed_;
};

}
