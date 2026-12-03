#include "AudioSmoothFades.h"
#include "PedPhysicsInternal.h"
#include <bit>
#include <cmath>
#include <stdexcept>

// Adapted from Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Audio/AESmoothFadeThread.cpp. Native x87 widths and unsigned retarget test retained.
namespace sa::smoothfades {
namespace {
using pedphys::Round24;
void Add(std::int32_t& value, std::int32_t delta) {
    value = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(value)+static_cast<std::uint32_t>(delta));
}
float Db(std::int32_t value) { return static_cast<float>(Round24(static_cast<double>(value)*0.01f)); }
bool Close(float a, float b) { return a == b || std::fabs(Round24(static_cast<double>(a)-b)) < 0.01f; }
std::int32_t NativeVolume(double value) {
    value = Round24(value*100.0f);
    if (!std::isfinite(value) || value < -9223372036854775808.0 || value >= 9223372036854775808.0) { return 0; }
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int64_t>(value)));
}
}
void Fader::InitialiseRequestSlots() { // 0x4EE9F0
    for (auto& r : requests) { r.buffer = 0; r.state = 0; }
}
void Fader::Start(Services& s) { active = true; s.Resume(thread); } // 0x4EEA10
void Fader::Stop() { active = false; } // 0x4EEA30
void Fader::WaitForExit(Services& s) { s.Wait(thread,0xffffffffu); } // 0x4EEA40
void Fader::CancelFade(Identity buffer) { // 0x4EEA50
    if (disabled) { return; }
    for (auto& r : requests) { if (r.state == 1 && r.buffer == buffer) { r.state = 2; } }
}
bool Fader::RequestFade(Identity buffer, float finish, std::int16_t duration, bool stop, Services& s) { // 0x4EEAA0
    if (!initialized || disabled) { return false; }
    const auto status = s.Status(buffer);
    if (!(status&1u)) { return false; }
    std::int32_t volume{}; // Request requires a successful native GetVolume (otherwise its stack value is undefined).
    s.Volume(buffer,volume);
    const auto current = Db(volume);
    if (Close(current,finish)) { if (stop) { s.StopBuffer(buffer); } return true; }
    if (limit > 64) { throw std::out_of_range("Smooth fade request limit"); }
    std::int32_t slot = -1;
    for (std::int32_t i = 0; i < limit; ++i) {
        const auto& r = requests[i];
        if (r.state == 0) { if (slot < 0) { slot = i; } }
        else if (r.state == 1 && r.buffer == buffer &&
                 r.time-time+static_cast<std::uint32_t>(static_cast<std::int32_t>(duration)) > 1u) { slot = i; break; }
    }
    if (slot < 0) { return false; }
    auto& r = requests[slot];
    if (r.state == 1) { if (r.stop) { return true; } }
    else { Add(usedChannels,1); s.AddRef(buffer); r.buffer = buffer; }
    r.current = current; r.start = current; r.finish = finish;
    r.difference = static_cast<float>(Round24(static_cast<double>(finish)-current));
    r.stop = stop;
    if (duration == -1) { duration = (status&8u) ? 20 : 30; }
    else if (duration == -2) { duration = (status&8u) ? 20 : 28; }
    r.duration = static_cast<std::uint16_t>(duration);
    r.time = time; r.state = 1;
    return true;
}
void Fader::SetBufferVolume(Identity buffer, float volume, Services& s) { // 0x4EEC80
    if (!disabled) {
        for (auto& r : requests) {
            if (r.state == 1 && r.buffer == buffer) {
                if (r.stop || Close(r.finish,volume)) { return; }
                r.state = 2;
                break;
            }
        }
    }
    s.SetVolume(buffer,NativeVolume(volume));
}
void Fader::Service(Services& s) { // 0x4EED10
    std::int32_t volume{}; // shared across native GetVolume calls, including a failed/no-write call
    time = s.Milliseconds();
    for (auto& r : requests) {
        if (r.state == 1 && r.buffer) {
            if (time < r.time) { continue; }
            const auto elapsed = time-r.time;
            if (elapsed >= r.duration) {
                s.Volume(r.buffer,volume);
                if (r.stop || Close(Db(volume),r.current)) {
                    s.SetVolume(r.buffer,NativeVolume(r.finish));
                    if (r.stop) { s.StopBuffer(r.buffer); }
                }
                Add(usedChannels,-1);
                if (r.buffer) { s.Release(r.buffer); }
                r.buffer = 0; r.state = 0;
            } else {
                const auto exponent = Round24(static_cast<double>(r.difference)*0.05f);
                const auto linear = Round24(std::pow(10.0,exponent)-1.0);
                const auto progress = Round24(static_cast<double>(elapsed)/r.duration);
                const auto gain = Round24(Round24(progress*linear)+1.0);
                const auto decibels = Round24(std::log10(gain)*20.0);
                const auto current = Round24(decibels+r.start);
                r.current = static_cast<float>(current);
                s.SetVolume(r.buffer,NativeVolume(current));
            }
        } else if (r.state == 2) {
            Add(usedChannels,-1);
            if (r.buffer) { s.Release(r.buffer); }
            r.buffer = 0; r.state = 0;
        }
    }
}
std::uint32_t Fader::Run(Services& s) { // 0x4EEE90
    while (active) { Service(s); s.Sleep(*this,1); }
    return 0;
}
bool Fader::Initialise(Services& s) { // 0x4EEEC0
    InitialiseRequestSlots();
    thread = s.CreateSuspendedWorker(*this,threadId);
    if (thread == 0xffffffffu) { initialized = false; return false; }
    s.SetNormalPriority(thread);
    disabled = false; initialized = true;
    return true;
}
}
