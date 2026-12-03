#pragma once
#include "SaCoreExport.h"
#include <array>
#include <cstdint>

namespace sa::smoothfades {
using Identity = std::uint32_t; // Host buffer/thread identities, never encoded native pointers.
struct Request {
    Identity buffer{};
    float start{}, finish{}, difference{}, current{};
    bool stop{};
    std::uint16_t duration{};
    std::int32_t state{}; // 0 idle, 1 active, 2 cancelled
    std::uint32_t time{};
};
struct Fader;
struct SA_CORE_API Services {
    virtual ~Services() = default;
    virtual std::uint32_t Status(Identity buffer) = 0;
    virtual void Volume(Identity buffer, std::int32_t& volume) = 0;
    virtual void SetVolume(Identity buffer, std::int32_t volume) = 0;
    virtual void StopBuffer(Identity buffer) = 0;
    virtual void AddRef(Identity buffer) = 0;
    virtual void Release(Identity buffer) = 0;
    // Must create a suspended worker whose entry calls context.Run(*this); identity -1 fails.
    // The host owns worker lifetime and serialization. A live worker's context cannot move.
    virtual Identity CreateSuspendedWorker(Fader& context, std::uint32_t& id) = 0;
    virtual void SetNormalPriority(Identity thread) = 0;
    virtual void Resume(Identity thread) = 0;
    virtual void Wait(Identity thread, std::uint32_t milliseconds) = 0;
    virtual void Sleep(Fader& context, std::uint32_t milliseconds) = 0;
    virtual std::uint32_t Milliseconds() = 0;
};
struct SA_CORE_API Fader {
    Identity thread{0xffffffffu};
    std::uint32_t threadId{};
    std::array<Request,64> requests;
    bool initialized{}, active{};
    std::uint16_t numRequests{}, lastRequest{}, oldestRequest{};
    std::uint32_t time{};
    bool disabled{};
    std::int32_t limit{};
    std::int32_t usedChannels{}; // The EXE's shared counter, supplied/observed as explicit context state.

    void InitialiseRequestSlots(); // 0x4EE9F0; only buffer/state are cleared, no Release
    void Start(Services& services); // 0x4EEA10
    void Stop(); // 0x4EEA30
    void WaitForExit(Services& services); // 0x4EEA40
    void CancelFade(Identity buffer); // 0x4EEA50
    bool RequestFade(Identity buffer, float finish, std::int16_t duration, bool stop, Services& services); // 0x4EEAA0
    void SetBufferVolume(Identity buffer, float volume, Services& services); // 0x4EEC80
    void Service(Services& services); // 0x4EED10
    std::uint32_t Run(Services& services); // 0x4EEE90
    bool Initialise(Services& services); // 0x4EEEC0
};
}
