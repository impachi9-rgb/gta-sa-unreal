#pragma once

// CBulletTraces (0x721D50..0x726AF0) of gta_sa.exe 1.0 US: the pale streaks a shot leaves along
// its line, and the bullet-pass sound when a line crosses the camera. Read from the executable;
// docs/notes/bullet-traces.ru.md.

#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <array>
#include <cstdint>
#include <functional>

namespace sa {

// CBulletTrace (0x2C bytes at aTraces 0xC7C748).
struct BulletTrace {
    Vector3 start{};                 // +0x00
    Vector3 end{};                   // +0x0C
    bool existent{};                 // +0x18
    std::uint32_t createdMs{};       // +0x1C, CTimer::m_snTimeInMilliseconds
    std::uint32_t lifetimeMs{};      // +0x20
    float radius{};                  // +0x24
    std::uint8_t transparency{};     // +0x28
};

// TheCamera as AddTrace reads it: GetPosition (0xB6F02C or its matrix) and the rows of
// m_mCameraMatrix (right 0xB6F99C, forward 0xB6F9AC, up 0xB6F9BC).
struct BulletTraceCamera {
    Vector3 position{};
    Vector3 right{1, 0, 0};
    Vector3 forward{0, 1, 0};
    Vector3 up{0, 0, 1};
};

// The bullet-pass frontend event AddTrace reports (-1 none): 27 left rear, 28 left front, 29 right
// rear, 30 right front (CAEFrontendAudioEntity's positions), with its volume change in dB.
struct BulletTraceSound {
    std::int32_t event{-1};
    float volume{};
};

// What the DoBulletImpact overload (0x726AF0) asks about the shot's firer: whether it is the
// player's ped or the player's vehicle, Cams[ActiveCam].m_nMode, and the m_vecMoveSpeed of
// FindPlayerVehicle, or of FindPlayerPed without one.
struct BulletTraceFirer {
    bool playerOrPlayerVehicle{};
    std::int16_t activeCameraMode{};
    Vector3 playerMoveSpeed{};
};

// The six vertices Render (0x723C10) gives RwIm3DTransform: the tail (where the visible part
// starts), the tail to either side, the end, the end to either side. Colours are ARGB; only the
// end is opaque.
struct BulletTraceVertices {
    std::array<Vector3, 6> positions{};
    std::array<std::uint32_t, 6> argb{};
};

// The index list of RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, indices, 12) (0x723C10).
inline constexpr std::array<std::uint16_t, 12> kBulletTraceIndices{4, 1, 3, 1, 0, 3, 0, 2, 3, 3, 5, 2};

class SA_CORE_API BulletTraces {
public:
    static constexpr int kCount = 16;

    // Init (0x721D50): every trace off.
    void Init();
    // AddTrace(start, end, radius, lifetime, transparency) (0x723750): the first free trace of
    // the 16 (none: nothing is stored), its lifetime a quarter with 10 traces alive or more and
    // half with 5..9; then the bullet-pass sound when the line crosses the camera's plane within
    // 2 m of the camera.
    BulletTraceSound AddTrace(const Vector3& start, const Vector3& end, float radius, std::uint32_t lifetimeMs,
                              std::uint8_t transparency, std::uint32_t nowMs, const BulletTraceCamera& camera);
    // AddTrace(start, end, weaponType, firer) (0x726AF0), what DoBulletImpact calls: nothing for
    // the player's own shot in the aiming and first-person camera modes while the player (or his
    // vehicle) moves slower than 0.05; otherwise a random part of the line, 2..5 m long, with
    // radius 0.01, 300 ms and transparency 70. rand is the CRT rand (0..0x7FFF), called two or three times.
    BulletTraceSound AddTrace(const Vector3& start, const Vector3& end, const BulletTraceFirer& firer,
                              std::uint32_t nowMs, const BulletTraceCamera& camera,
                              const std::function<std::int32_t()>& rand);
    // Update (0x723FB0): a trace whose lifetime has passed (unsigned) goes off.
    void Update(std::uint32_t nowMs);
    int Alive() const;

    std::array<BulletTrace, kCount> traces{};
};

// Render's geometry of one existent trace (0x723C10) at nowMs, for a camera at cameraPosition.
SA_CORE_API BulletTraceVertices BulletTraceGeometry(const BulletTrace& trace, const Vector3& cameraPosition,
                                                    std::uint32_t nowMs);

} // namespace sa
