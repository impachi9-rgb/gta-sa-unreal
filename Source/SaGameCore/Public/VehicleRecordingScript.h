#pragma once

#include "SaCoreExport.h"
#include "VehicleRecording.h"

#include <cstdint>
#include <functional>

namespace sa {

// The script commands that reach CVehicleRecording, for a script world: each takes the
// script's car handle, which the world resolves to its car (nullptr: no such car, nothing
// happens). START_PLAYBACK_RECORDED_CAR and its three variants differ only in the AI and loop
// arguments of StartPlaybackRecordedCar.
class SA_CORE_API VehicleRecordingScript {
public:
    using CarLookup = std::function<VehicleRecordingCar*(std::int32_t handle)>;
    VehicleRecordingScript(VehicleRecording& recording, CarLookup cars);

    void StartPlayback(std::int32_t car, std::int32_t number);                // 0x05EB
    void StartPlaybackUsingAI(std::int32_t car, std::int32_t number);         // 0x0705
    void StartPlaybackLooped(std::int32_t car, std::int32_t number);          // 0x085E
    void StartPlaybackUsingAILooped(std::int32_t car, std::int32_t number);   // 0x085F
    void StopPlayback(std::int32_t car);                                       // 0x05EC
    void PausePlayback(std::int32_t car);                                      // 0x05ED
    void UnpausePlayback(std::int32_t car);                                    // 0x05EE
    bool IsPlaybackGoingOn(std::int32_t car);                                  // 0x060E
    void SetPlaybackSpeed(std::int32_t car, float speed);                      // 0x06FD
    void RequestCarRecording(std::int32_t number);                             // 0x07C0
    bool HasCarRecordingBeenLoaded(std::int32_t number);                       // 0x07C1
    void RemoveCarRecording(std::int32_t number);                              // 0x0873
    // CTheScripts::CleanUpThisVehicle: a mission car's playback stops with the mission.
    void CleanUpVehicle(std::int32_t car);

private:
    void Start(std::int32_t car, std::int32_t number, bool useCarAI, bool looped);

    VehicleRecording& recording_;
    CarLookup cars_;
};

}
