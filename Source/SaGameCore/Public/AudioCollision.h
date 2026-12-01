#pragma once

#include "AudioSoundManager.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <vector>

// The collision sounds of the world, from the gta_sa.exe 1.0 US disassembly (gta-reversed as the
// map of names only): CAECollisionAudioEntity (0x4DA050..0x4DBDF0) behind CAudioEngine::ReportCollision
// (0x506EB0). A contact the physics reports picks a sound surface for each of its two entities,
// plays a one-shot hit from the collision bank, and turns into a looped scrape while the same pair
// keeps reporting. docs/notes/collision-audio.ru.md.
namespace sa {

class AudioEngine;
class SurfaceInfos;

// What ReportCollision reads from a CEntity, taken when the physics reports the contact.
struct AudioCollisionBody {
    std::uint64_t handle{};      // identity of the CEntity pointer the list compares; never 0
    std::uint8_t type{};         // eEntityType (+0x36 & 7): 1 building, 2 vehicle, 3 ped, 4 object
    std::int16_t modelId{};      // m_nModelIndex (+0x22)
    bool physicalFlag80{};       // byte +0x40 bit 7 (PedPhysicalFlag::kDisableZ, 0x80; gta-reversed
                                 // reads it as bMakeMassTwiceAsBig): the pool ball surface
    bool bmx{};                  // CVehicle::m_nVehicleType (+0x594) == VEHICLE_TYPE_BMX (10)
    Vector3 up{0.f, 0.f, 1.f};   // the matrix's up vector (+0x14 -> +0x20)
    Vector3 moveSpeed{};         // m_vecMoveSpeed (+0x44)
    Vector3 turnSpeed{};         // m_vecTurnSpeed (+0x50)
};

// CAudioEngine::ReportCollision's arguments (CPhysical::ApplyCollision and its siblings).
struct AudioCollisionReport {
    AudioCollisionBody a, b;
    std::uint8_t surfaceA{}, surfaceB{}; // CColPoint +0x20 / +0x23 as passed (A's first)
    Vector3 position{};
    bool hasNormal{true};
    Vector3 normal{};
    float impulse{};             // the impulse over the effective mass
    float relVelSq{1.f};         // 1.0, or 0.0 for a body resting (no sound)
    bool forceOneShot{}, forceLooping{};
};

// The executable's model ids of these sounds; the four ModelIndices are loaded at run time
// (CModelInfo::GetModelInfo by name) and stay -1 when the model does not exist.
struct AudioCollisionModels {
    std::int16_t basketball{-1};   // MI_BASKETBALL (0x8CD774)
    std::int16_t punchbag{-1};     // MI_PUNCHBAG (0x8CD77C)
    std::int16_t grasshouse{-1};   // MI_GRASSHOUSE (0x8CD6F4)
    std::int16_t grayCrate{-1};    // MI_IMY_GRAY_CRATE (0x8CD780)
};

// What CAECollisionAudioEntity asks of the rest of the game. A sound is a handle the sink gives
// out (0 for none), as the executable keeps CAESound pointers.
class AudioCollisionSink {
public:
    virtual ~AudioCollisionSink() = default;
    virtual bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) = 0;   // 0x4D88C0
    virtual std::int32_t RandomInt(std::int32_t min, std::int32_t max) = 0;    // 0x4D9C10
    virtual std::int8_t EventVolume(std::int32_t event) = 0;                   // EventVol.dat's byte
    virtual std::uint32_t TimeMs() = 0;                                        // CTimer::m_snTimeInMilliseconds
    virtual std::uint32_t FrictionEffect(std::uint8_t surface) = 0;            // 0x55E650
    virtual bool IsAudioGrass(std::uint8_t surface) = 0;                       // 0x55EA50
    virtual bool IsAudioWater(std::uint8_t surface) = 0;                       // 0x55EAD0
    virtual bool IsAudioMetal(std::uint8_t surface) = 0;                       // 0x55EAF0
    // CAESoundManager::RequestNewSound of the sound CAESound::Initialise made (entity and
    // position filled); returns the sound or 0.
    virtual std::uint64_t RequestSound(const AudioPlayParams& params) = 0;
    virtual void StopSoundAndForget(std::uint64_t sound) = 0;                  // 0x4EF850
    virtual float SoundVolume(std::uint64_t sound) = 0;                         // CAESound +0x14
    virtual float SoundSpeed(std::uint64_t sound) = 0;                          // CAESound +0x1C
    // UpdateLoopingCollisionSound's writes: the volume, the speed, then CAESound::SetPosition.
    virtual void UpdateSound(std::uint64_t sound, float volume, float speed, const Vector3& position) = 0;
};

// CAECollisionAudioEntity's state (0x1978 bytes in the executable).
struct AudioCollisionState {
    static constexpr std::size_t kEntries = 300;
    static constexpr std::size_t kSurfaces = 0xC3;
    enum Status : std::uint8_t { kInactive, kOneShot, kLooping };
    struct Entry {                          // tCollisionSound (0x14 bytes from +0x208)
        std::uint64_t entityA{}, entityB{};
        std::uint64_t sound{};
        std::uint32_t loopStopTimeMs{};
        std::uint8_t status{kInactive};
        std::uint8_t surfaceA{0xC3}, surfaceB{0xC3};
    };
    std::array<std::int16_t, kSurfaces> soundIdHistory{}; // +0x7C, -1 after Initialise
    std::int16_t lastBulletHitSoundId{-1};                // +0x202
    std::int32_t numActive{};                             // +0x204
    std::array<Entry, kEntries> entries{};

    AudioCollisionState() { soundIdHistory.fill(-1); }
};

// The gCollisionLookup row of a sound surface (0x8AD908).
struct AudioCollisionLookup {
    std::int32_t minSoundId, maxSoundId, maxStartPercent, impulseFactor;
};
SA_CORE_API const AudioCollisionLookup& AudioCollisionLookupRow(std::uint8_t surface);

// CAECollisionAudioEntity::ReportCollision (0x4DBA10).
SA_CORE_API void AudioReportCollision(AudioCollisionState& state, AudioCollisionSink& sink,
                                      const AudioCollisionModels& models, const AudioCollisionReport& report);
// CAECollisionAudioEntity::Service (0x4DA2C0): a scrape no report kept alive for 100 ms stops.
SA_CORE_API void AudioCollisionService(AudioCollisionState& state, AudioCollisionSink& sink);
// CAECollisionAudioEntity::UpdateParameters (0x4DA370) for the collision sounds: one that ended
// (play position -1) leaves the list.
SA_CORE_API void AudioCollisionSoundUpdate(AudioCollisionState& state, std::uint64_t sound, std::int16_t position);
// CAECollisionAudioEntity::Reset (0x4DA320): every scrape stops.
SA_CORE_API void AudioCollisionReset(AudioCollisionState& state, AudioCollisionSink& sink);

// CAudioEngine's m_CollisionAudioEntity on the ported engine: its sounds are the engine's.
class SA_CORE_API AudioCollisionEntity final : public AudioEntity {
public:
    void Initialise(AudioEngine& engine) { engine_ = &engine; state_ = {}; }
    void Report(const AudioCollisionReport& report);
    void Service();
    void Reset();
    void UpdateParameters(AudioSound& sound, std::int16_t position) override;
    AudioCollisionModels models{};
    const AudioCollisionState& State() const { return state_; }
    // Sounds requested since start (for the host's log).
    std::uint32_t RequestedSounds() const { return requested_; }

private:
    friend class AudioCollisionEngineSink;
    AudioEngine* engine_{};
    AudioCollisionState state_{};
    std::uint32_t requested_{};
};

}
