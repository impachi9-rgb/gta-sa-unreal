#include "VehicleRecordingScript.h"

#include <utility>

namespace sa {

VehicleRecordingScript::VehicleRecordingScript(VehicleRecording& recording, CarLookup cars)
    : recording_(recording), cars_(std::move(cars)) {}

void VehicleRecordingScript::Start(std::int32_t car, std::int32_t number, bool useCarAI, bool looped) {
    if (VehicleRecordingCar* c = cars_(car)) {
        recording_.StartPlaybackRecordedCar(c, number, useCarAI, looped);
    }
}

void VehicleRecordingScript::StartPlayback(std::int32_t car, std::int32_t number) { Start(car, number, false, false); }

void VehicleRecordingScript::StartPlaybackUsingAI(std::int32_t car, std::int32_t number) {
    Start(car, number, true, false);
}

void VehicleRecordingScript::StartPlaybackLooped(std::int32_t car, std::int32_t number) {
    Start(car, number, false, true);
}

void VehicleRecordingScript::StartPlaybackUsingAILooped(std::int32_t car, std::int32_t number) {
    Start(car, number, true, true);
}

void VehicleRecordingScript::StopPlayback(std::int32_t car) {
    if (VehicleRecordingCar* c = cars_(car)) {
        recording_.StopPlaybackRecordedCar(c);
    }
}

void VehicleRecordingScript::PausePlayback(std::int32_t car) {
    if (VehicleRecordingCar* c = cars_(car)) {
        recording_.PausePlaybackRecordedCar(c);
    }
}

void VehicleRecordingScript::UnpausePlayback(std::int32_t car) {
    if (VehicleRecordingCar* c = cars_(car)) {
        recording_.UnpausePlaybackRecordedCar(c);
    }
}

bool VehicleRecordingScript::IsPlaybackGoingOn(std::int32_t car) {
    const VehicleRecordingCar* c = cars_(car);
    return c && recording_.IsPlaybackGoingOnForCar(c);
}

void VehicleRecordingScript::SetPlaybackSpeed(std::int32_t car, float speed) {
    if (VehicleRecordingCar* c = cars_(car)) {
        recording_.SetPlaybackSpeed(c, speed);
    }
}

void VehicleRecordingScript::RequestCarRecording(std::int32_t number) { recording_.RequestRecordingFile(number); }

bool VehicleRecordingScript::HasCarRecordingBeenLoaded(std::int32_t number) {
    return recording_.HasRecordingFileBeenLoaded(number);
}

void VehicleRecordingScript::RemoveCarRecording(std::int32_t number) { recording_.RemoveRecordingFile(number); }

void VehicleRecordingScript::CleanUpVehicle(std::int32_t car) { StopPlayback(car); }

}
