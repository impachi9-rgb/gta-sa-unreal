#include "VehicleRecording.h"
#include "PedPhysicsInternal.h"

#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace sa {
namespace {

// 0x859BCC, 0x858EAC, 0x858C28, 0x858C58: 1/127, 1/16383.5, 0.05 and 0.01 as the executable stores them.
constexpr float kAxis = 0.007874015718698502f;
constexpr float kVelocity = 6.103701889514923e-05f;
constexpr float kSteer = 0.05f;
constexpr float kPedal = 0.01f;
constexpr std::int32_t kFrameBytes = static_cast<std::int32_t>(sizeof(VehicleRecordingFrame));

// fild of an unsigned value: a negative int32 gains 2^32 (rounded to single precision).
float UnsignedToFloat(std::uint32_t value) {
    double v = static_cast<double>(static_cast<std::int32_t>(value));
    if (static_cast<std::int32_t>(value) < 0) {
        v = static_cast<double>(static_cast<float>(v + 4294967296.0));
    }
    return static_cast<float>(v);
}

// sscanf(name, "<prefix>%d", &number): the prefix exactly, then an optionally signed decimal
// after white space; number is left as it was when nothing converts.
bool ScanNumber(const std::string& name, const char* prefix, std::int32_t& number) {
    const std::size_t length = std::strlen(prefix);
    if (name.compare(0, length, prefix) != 0) {
        return false;
    }
    const char* start = name.c_str() + length;
    char* end = nullptr;
    const long value = std::strtol(start, &end, 10);
    if (end == start) {
        return false;
    }
    number = static_cast<std::int32_t>(value);
    return true;
}

const VehicleRecordingFrame& FrameAt(const VehicleRecording::Playback& p, std::int32_t byteOffset) {
    return (*p.buffer)[static_cast<std::size_t>(byteOffset / kFrameBytes)];
}

}

void VehicleRecording::Init() {
    // 0x459390
    for (Playback& p : playbacks_) {
        p.goingOn = false;
        p.paused = false;
        p.buffer = nullptr;
        p.car = nullptr;
    }
    for (Path& path : paths_) {
        path.frames.clear();
        path.loaded = false;
        path.refCount = 0;
    }
}

// Adapted from gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Control/record.cpp; protected entries checked at their original jump targets.
void VehicleRecording::InitAtStartOfGame() {
    // 0x45A1B0: initial pointer clearing is repeated by Init.
    Init();
}

void VehicleRecording::ShutDown() {
    // 0x459400
    for (std::int32_t i = 0; i < kFiles; ++i) {
        if (paths_[i].loaded) {
            RemovePath(i);
        }
    }
}

void VehicleRecording::RemoveAllRecordingsThatArentUsed() {
    // 0x45A160
    for (std::int32_t i = 0; i < kFiles; ++i) {
        if (paths_[i].loaded && paths_[i].refCount == 0) {
            RemovePath(i);
        }
    }
}

void VehicleRecording::RenderLineSegment(std::int32_t& points, VehicleRecordingLineRenderer& renderer) {
    // 0x459F00
    if (points > 65536) {
        throw std::out_of_range("Recording line index exceeds uint16");
    }
    if (points > 1) {
        std::vector<std::uint16_t> indices(static_cast<std::size_t>(points - 1) * 2);
        for (std::int32_t i = 0; i < points - 1; ++i) {
            indices[i * 2] = static_cast<std::uint16_t>(i);
            indices[i * 2 + 1] = static_cast<std::uint16_t>(i + 1);
        }
        if (renderer.Transform(points, indices)) {
            renderer.Draw(indices);
            renderer.End();
        }
    }
    points = 0;
}

void VehicleRecording::Render() {} // 0x459F70: RET

void VehicleRecording::SkipForwardInRecording(VehicleRecordingCar* car, float distance,
    const std::function<void(VehicleRecordingCar&)>& collisionCheck) {
    // 0x459D10
    const auto slot = FindVehicleRecordingIndex(car);
    if (slot < 0) {
        return; // native indexes beyond its arrays; outside the supported domain
    }
    auto& p = playbacks_[slot];
    if (!p.buffer || p.size < kFrameBytes) {
        throw std::invalid_argument("Empty recording playback");
    }
    using pedphys::Round24;
    double remaining = distance;
    while (true) {
        const auto oldIndex = p.index;
        if (remaining > 0.0) {
            if (p.index >= p.size - kFrameBytes) { break; }
            p.index += kFrameBytes;
        } else {
            // Zero distance also takes this branch; backwards never reaches frame zero.
            if (p.index <= kFrameBytes) { break; }
            p.index -= kFrameBytes;
        }
        const auto& a = FrameAt(p, oldIndex).position;
        const auto& b = FrameAt(p, p.index).position;
        const auto dx = Round24(static_cast<double>(a.x) - b.x);
        const auto dy = Round24(static_cast<double>(a.y) - b.y);
        const auto length = Round24(std::sqrt(Round24(Round24(dx * dx) + Round24(dy * dy))));
        if (remaining > 0.0) {
            remaining = Round24(remaining - length);
            if (remaining <= 0.0) { break; }
        } else {
            remaining = Round24(remaining + length);
            if (!(remaining < 0.0)) { break; }
        }
    }
    p.runningTime = UnsignedToFloat(FrameAt(p, p.index).time);
    if (p.useCarAI) {
        RestoreInfoForCar(*p.car, FrameAt(p, p.index), false);
        collisionCheck(*p.car);
    }
}

void VehicleRecording::SkipToEndAndStopPlaybackRecordedCar(VehicleRecordingCar* car,
    const std::function<void(VehicleRecordingCar&)>& collisionCheck) {
    // 0x45A4A0
    const auto slot = FindVehicleRecordingIndex(car);
    if (slot < 0) { return; }
    auto& p = playbacks_[slot];
    if (!p.buffer || p.size < kFrameBytes) {
        throw std::invalid_argument("Empty recording playback");
    }
    car->physics->physicalFlags &= ~VehiclePhysicalFlag::kDisableCollisionForce;
    RestoreInfoForCar(*car, FrameAt(p, p.size - kFrameBytes), false);
    collisionCheck(*car);
    // The collision call sees the live slot, before the final reference is released.
    p.car = nullptr;
    p.buffer = nullptr;
    p.size = 0;
    p.goingOn = false;
    car->recordingId = -1;
    auto& path = paths_[p.streamingIndex];
    path.refCount = std::bit_cast<std::int8_t>(
        static_cast<std::uint8_t>(static_cast<std::uint8_t>(path.refCount) - 1u));
    if (path.refCount == 0) {
        RemovePath(p.streamingIndex);
    }
}

std::int32_t VehicleRecording::RegisterRecordingFile(const std::string& name) {
    // 0x459F80
    std::int32_t number = 850;
    if (!ScanNumber(name, "carrec", number)) {
        ScanNumber(name, "CARREC", number);
    }
    if (numFiles_ >= kFiles) {
        return -1;
    }
    paths_[numFiles_].number = number;
    paths_[numFiles_].frames.clear();
    paths_[numFiles_].loaded = false;
    return numFiles_++;
}

void VehicleRecording::Load(std::int32_t recordId, const std::vector<std::uint8_t>& bytes) {
    // 0x45A8F0
    Path& path = paths_[recordId];
    const std::size_t count = bytes.size() / sizeof(VehicleRecordingFrame);
    path.frames.resize(count);
    if (count) {
        std::memcpy(path.frames.data(), bytes.data(), count * sizeof(VehicleRecordingFrame));
    }
    for (std::size_t i = 1; i < path.frames.size(); ++i) {
        if (path.frames[i].time == 0) {
            path.frames.resize(i);
            break;
        }
    }
    path.loaded = true;
    SmoothRecording(recordId);
}

void VehicleRecording::SmoothRecording(std::int32_t recordId) {
    // 0x45A0F0: frame i-1 becomes the mean of i-2 and i, from i = 2 on, in place: each mean
    // reads the one written before it. x87 PC=24 rounds the half to single precision, _ftol
    // truncates.
    std::vector<VehicleRecordingFrame>& frames = paths_[recordId].frames;
    if (frames.size() <= 2) {
        return;
    }
    for (std::size_t i = 2; i < frames.size(); ++i) {
        const std::uint32_t sum = frames[i - 2].time + frames[i].time;
        // fild is exact; the unsigned fix-up (+2^32) and the product round to single precision.
        double loaded = static_cast<double>(static_cast<std::int32_t>(sum));
        if (static_cast<std::int32_t>(sum) < 0) {
            loaded = static_cast<double>(static_cast<float>(loaded + 4294967296.0));
        }
        const float half = static_cast<float>(loaded * 0.5);
        frames[i - 1].time = static_cast<std::uint32_t>(static_cast<std::int64_t>(half));
    }
}

std::int32_t VehicleRecording::FindIndexWithFileNameNumber(std::int32_t number) const {
    for (std::int32_t i = 0; i < numFiles_; ++i) {
        if (paths_[i].number == number) {
            return i;
        }
    }
    return 0;
}

bool VehicleRecording::HasRecordingFileBeenLoaded(std::int32_t number) const {
    // 0x45A060: an unknown number answers for file 0, as the search returns 0.
    return numFiles_ > 0 && paths_[FindIndexWithFileNameNumber(number)].loaded;
}

void VehicleRecording::RequestRecordingFile(std::int32_t number) {
    // 0x45A020
    if (numFiles_ > 0) {
        requests_.push_back(FindIndexWithFileNameNumber(number));
    }
}

void VehicleRecording::RemovePath(std::int32_t recordId) {
    Path& path = paths_[recordId];
    path.frames.clear();
    path.loaded = false;
    removed_.push_back(kFirstModelId + recordId);
}

void VehicleRecording::RemoveRecordingFile(std::int32_t number) {
    // 0x45A0A0: only an unused, loaded file.
    if (numFiles_ == 0) {
        return;
    }
    const std::int32_t id = FindIndexWithFileNameNumber(number);
    if (paths_[id].loaded && paths_[id].refCount == 0) {
        RemovePath(id);
    }
}

std::vector<std::int32_t> VehicleRecording::TakeRequests() {
    std::vector<std::int32_t> out;
    out.swap(requests_);
    return out;
}

std::vector<std::int32_t> VehicleRecording::TakeRemovedModels() {
    std::vector<std::int32_t> out;
    out.swap(removed_);
    return out;
}

int VehicleRecording::FindVehicleRecordingIndex(const VehicleRecordingCar* car) const {
    for (int i = 0; i < kPlaybacks; ++i) {
        if (playbacks_[i].goingOn && playbacks_[i].car == car) {
            return i;
        }
    }
    return -1;
}

void VehicleRecording::StartPlaybackRecordedCar(VehicleRecordingCar* car, std::int32_t number, bool useCarAI,
                                                bool looped) {
    // 0x45A980 (protected code; checked against its emulated run).
    int slot = -1;
    for (int i = 0; i < kPlaybacks; ++i) {
        if (!playbacks_[i].goingOn) {
            slot = i;
            break;
        }
    }
    if (slot < 0 || !car) {
        return; // sixteen playbacks at once: not seen in the game, not reproduced
    }
    const std::int32_t recordId = FindIndexWithFileNameNumber(number);
    Path& path = paths_[recordId];
    Playback& p = playbacks_[slot];
    p.car = car;
    p.looped = looped;
    p.streamingIndex = recordId;
    p.buffer = &path.frames;
    p.size = static_cast<std::int32_t>(path.frames.size()) * kFrameBytes;
    p.useCarAI = useCarAI;
    p.index = 0;
    p.runningTime = 0.f;
    p.speed = 1.f;
    p.goingOn = true;
    p.paused = false;
    ++path.refCount;
    if (useCarAI) {
        car->carMission = kMissionFollowRecordedPath;
        SetRecordingToPointClosestToCoors(slot, car->physics->matrix.position);
    } else {
        car->physics->physicalFlags |= VehiclePhysicalFlag::kDisableCollisionForce;
        car->physics->physicalFlags &= ~VehiclePhysicalFlag::kCollidable;
    }
    car->recordingId = static_cast<std::int8_t>(slot);
}

void VehicleRecording::StopPlaybackWithIndex(int playback) {
    // 0x459440: the last reference frees the data and removes the streamed model.
    Playback& p = playbacks_[playback];
    if (p.car) {
        p.car->recordingId = -1;
        p.car->physics->physicalFlags &= ~VehiclePhysicalFlag::kDisableCollisionForce;
    }
    p.car = nullptr;
    p.buffer = nullptr;
    p.size = 0;
    p.goingOn = false;
    Path& path = paths_[p.streamingIndex];
    if (--path.refCount == 0) {
        RemovePath(p.streamingIndex);
    }
}

void VehicleRecording::StopPlaybackRecordedCar(VehicleRecordingCar* car) {
    // 0x45A280
    if (const int i = FindVehicleRecordingIndex(car); i != -1) {
        StopPlaybackWithIndex(i);
    }
}

void VehicleRecording::PausePlaybackRecordedCar(VehicleRecordingCar* car) {
    // 0x459740
    if (const int i = FindVehicleRecordingIndex(car); i != -1) {
        playbacks_[i].paused = true;
    }
}

void VehicleRecording::UnpausePlaybackRecordedCar(VehicleRecordingCar* car) {
    // 0x459850
    if (const int i = FindVehicleRecordingIndex(car); i != -1) {
        playbacks_[i].paused = false;
    }
}

void VehicleRecording::SetPlaybackSpeed(VehicleRecordingCar* car, float speed) {
    // 0x459660
    if (const int i = FindVehicleRecordingIndex(car); i != -1) {
        playbacks_[i].speed = speed;
    }
}

bool VehicleRecording::IsPlaybackGoingOnForCar(const VehicleRecordingCar* car) const {
    // 0x4594C0: checked on synthetic playback slots by the recording query oracle.
    return FindVehicleRecordingIndex(car) != -1;
}

void VehicleRecording::ChangeCarPlaybackToUseAI(VehicleRecordingCar* car) {
    // 0x45A360. The executable writes playback 16 (past the arrays) when the car has none; the
    // port does nothing then.
    const int i = FindVehicleRecordingIndex(car);
    if (i == -1) {
        return;
    }
    playbacks_[i].useCarAI = true;
    car->carMission = kMissionFollowRecordedPath;
    SetRecordingToPointClosestToCoors(i, car->physics->matrix.position);
    car->physics->physicalFlags &= ~VehiclePhysicalFlag::kDisableCollisionForce;
    car->physics->status = 3; // STATUS_PHYSICS; then ProcessControlCollisionCheck(false), the host's
}

void VehicleRecording::SetRecordingToPointClosestToCoors(int playback, const Vector3& position) {
    // 0x45A1E0: the byte offset of the nearest frame; (dz² + dy²) + dx², strictly nearer wins.
    Playback& p = playbacks_[playback];
    float best = 999999.9375f; // 0x497423FE
    for (std::int32_t offset = 0; offset < p.size; offset += kFrameBytes) {
        const Vector3& f = FrameAt(p, offset).position;
        const float dx = position.x - f.x;
        const float dy = position.y - f.y;
        const float dz = position.z - f.z;
        const float d = std::sqrt(dz * dz + dy * dy + dx * dx);
        if (d < best) {
            best = d;
            p.index = offset;
        }
    }
}

void VehicleRecording::RestoreInfoForMatrix(Matrix& m, const VehicleRecordingFrame& frame) {
    // 0x459960: up = CrossProduct(right, forward) (0x59C730).
    m.right = {frame.right[0] * kAxis, frame.right[1] * kAxis, frame.right[2] * kAxis};
    m.forward = {frame.top[0] * kAxis, frame.top[1] * kAxis, frame.top[2] * kAxis};
    const Vector3& r = m.right;
    const Vector3& f = m.forward;
    m.up = {f.z * r.y - r.z * f.y, r.z * f.x - f.z * r.x, r.x * f.y - f.x * r.y};
    m.position = frame.position;
}

void VehicleRecording::RestoreInfoForCar(VehicleRecordingCar& car, const VehicleRecordingFrame& frame, bool pause) {
    // 0x459A30: signed bytes; a pause clears the pedals, speed and handbrake but keeps the steer.
    VehiclePhysicsState& v = *car.physics;
    RestoreInfoForMatrix(v.matrix, frame);
    v.moveSpeed = {frame.velocity[0] * kVelocity, frame.velocity[1] * kVelocity, frame.velocity[2] * kVelocity};
    v.turnSpeed = {};
    v.steerAngle = frame.steer * kSteer;
    v.gasPedal = frame.gas * kPedal;
    v.brakePedal = frame.brake * kPedal;
    if (frame.handbrake != 0) {
        v.vehicleFlags |= VehicleFlag::kIsHandbrakeOn;
    } else {
        v.vehicleFlags &= ~VehicleFlag::kIsHandbrakeOn;
    }
    if (pause) {
        v.gasPedal = 0.f;
        v.brakePedal = 0.f;
        v.moveSpeed = {};
        v.vehicleFlags &= ~VehicleFlag::kIsHandbrakeOn;
    }
    if (car.vehicleType == 9) {
        car.bikeFlags &= 0xE7;
    }
}

void VehicleRecording::InterpolateInfoForCar(VehicleRecordingCar& car, const VehicleRecordingFrame& frame, float t) {
    // 0x459B30: the matrix becomes frame * t + matrix * (1 - t) row by row (0x459350 scales the
    // three axes, the position separately; 0x59BFA0 adds), without orthonormalising; the speed
    // the same way.
    VehiclePhysicsState& v = *car.physics;
    Matrix target;
    RestoreInfoForMatrix(target, frame);
    const float rest = 1.f - t;
    const auto mix = [&](const Vector3& b, const Vector3& a) {
        const Vector3 bt{b.x * t, b.y * t, b.z * t};
        const Vector3 ar{a.x * rest, a.y * rest, a.z * rest};
        return Vector3{bt.x + ar.x, bt.y + ar.y, bt.z + ar.z};
    };
    v.matrix.right = mix(target.right, v.matrix.right);
    v.matrix.forward = mix(target.forward, v.matrix.forward);
    v.matrix.up = mix(target.up, v.matrix.up);
    v.matrix.position = mix(target.position, v.matrix.position);
    v.moveSpeed = {frame.velocity[0] * kVelocity * t + rest * v.moveSpeed.x,
                   frame.velocity[1] * kVelocity * t + rest * v.moveSpeed.y,
                   frame.velocity[2] * kVelocity * t + rest * v.moveSpeed.z};
}

std::vector<VehicleRecordingCar*> VehicleRecording::SaveOrRetrieveDataForThisFrame(std::uint32_t timeMs,
                                                                                    std::uint32_t pppPreviousMs,
                                                                                    bool replayPlayback) {
    // 0x45A610
    std::vector<VehicleRecordingCar*> restored;
    if (replayPlayback) {
        return restored;
    }
    for (int i = 0; i < kPlaybacks; ++i) {
        Playback& p = playbacks_[i];
        if (!p.goingOn) {
            continue;
        }
        if (!p.car || p.car->renderScorched) {
            StopPlaybackWithIndex(i);
            continue;
        }
        if (p.useCarAI) {
            continue;
        }
        if (!p.paused) {
            // A quarter of the last four frames, at the playback's speed (paused: time stands).
            p.runningTime = UnsignedToFloat(timeMs - pppPreviousMs) * p.speed * 0.25f + p.runningTime;
        }
        // Forward while the next frame is earlier than the running time (the next frame's time is
        // read before the end test), back while the frame is later, down to the first frame.
        std::int32_t current = p.index;
        while (current + kFrameBytes < p.size && UnsignedToFloat(FrameAt(p, current + kFrameBytes).time) < p.runningTime) {
            current += kFrameBytes;
        }
        while (UnsignedToFloat(FrameAt(p, current).time) > p.runningTime && current > 0) {
            current -= kFrameBytes;
        }
        p.index = current;
        if (current + kFrameBytes >= p.size) {
            if (p.looped) {
                p.runningTime = 0.f;
                p.index = 0;
            } else {
                StopPlaybackRecordedCar(p.car);
            }
            continue;
        }
        const VehicleRecordingFrame& now = FrameAt(p, current);
        const VehicleRecordingFrame& next = FrameAt(p, current + kFrameBytes);
        RestoreInfoForCar(*p.car, now, false);
        const float t = (p.runningTime - UnsignedToFloat(now.time)) / UnsignedToFloat(next.time - now.time);
        InterpolateInfoForCar(*p.car, next, t);
        restored.push_back(p.car);
    }
    return restored;
}

}
