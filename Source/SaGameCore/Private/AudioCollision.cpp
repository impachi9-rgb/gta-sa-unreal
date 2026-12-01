#include "AudioCollision.h"

#include "AudioEngine.h"
#include "ExeTablesInternal.h"
#include "SurfaceInfos.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace sa {
namespace {

// gCollisionLookup (0x8AD908), 16 bytes per surface: the first and last sound id of the collision
// bank, the highest start percentage and the impulse factor; read from the player's executable.
AudioCollisionLookup gLookup[AudioCollisionState::kSurfaces]{}; // per-process: read once by exe_tables::LoadAudioCollision

// eSoundBank / eSoundBankSlot of these sounds.
constexpr std::int16_t kBankCollisions = 0x27, kSlotCollisions = 2;
constexpr std::int16_t kBankPoolMinigame = 0x128, kBankBasketball = 0xA0, kBankGym = 0xE2, kSlotMission4 = 0x1D;
constexpr std::int32_t kGeneralCollisionEvent = 0x74; // AE_GENERAL_COLLISION's EventVol.dat row

// Sound surfaces (eSurfaceType and the audio-only AE_SURFACE_TYPE_* above it).
constexpr std::uint8_t kSurfaceUnbreakableGlass = 0x2B, kSurfaceGlass = 0x2D, kSurfacePed = 0x3E,
                       kSurfaceCar = 0x3F, kSurfaceRubber = 0x43, kSurfaceGrasshouse = 0xAF, kSurfaceBmx = 0xBC,
                       kSurfaceSatchel = 0xBE, kSurfaceGrenade = 0xBF, kSurfacePoolBall = 0xC0,
                       kSurfaceBasketball = 0xC1, kSurfacePunchbag = 0xC2, kSurfaceCount = 0xC3;
constexpr std::int16_t kModelGrenade = 0x156, kModelTeargas = 0x157, kModelMolotov = 0x158, kModelSatchel = 0x16B,
                       kModelBomb = 0x16C;

// Constants of these functions.
constexpr float kNormalUpLimit = 0.6f;                              // 0x858CC8
constexpr float kPoolBallImpulse = 5.0f;                            // 0x858C80
constexpr float kImpulsePercent = std::bit_cast<float>(0x3C23D70Au); // 0x858C58, 0.01
constexpr float kBmxOnPed = 10.0f;                                  // 0x85862C
constexpr float kImpulseScale = 500.0f;                             // 0x858B58
constexpr float kVolumeOffset = 3.0f;                               // 0x858B3C
constexpr float kDecibels = 20.0f;                                  // 0x858BA4
constexpr float kSilence = -100.0f;                                 // 0x859014
constexpr float kOneShotVariance = std::bit_cast<float>(0x3CA3D70Au); // 0.02
constexpr float kFactorScale = std::bit_cast<float>(0x38D1B717u);   // 0x858FC4, 0.0001
constexpr float kLoopSpeedFactor = 3.0f;                            // 0x858B3C
constexpr float kLoopStartCap = std::bit_cast<float>(0x3E99999Au);  // 0x858C24, 0.3
constexpr float kLoopUpdateCap = 1.0f;                              // 0x858624
constexpr float kForcedLoop = std::bit_cast<float>(0x3E2AAAABu);    // 0x85F0A0, 1/6
constexpr float kVolumeRatio = std::bit_cast<float>(0x3FAAAAABu);   // 0x85F09C, 4/3
constexpr float kMinLoopSpeed = 0.75f;                              // 0x858F34
constexpr float kLoopSpeedScale = std::bit_cast<float>(0x3F4CCCCDu); // 0x858C98, 0.8
constexpr float kVolumeStep = 1.0f;                                 // 0x858624
constexpr float kSpeedStep = std::bit_cast<float>(0x3DCCCCCDu);     // 0x858B1C, 0.1
constexpr std::uint32_t kLoopLifeMs = 100;

// FLDLG2, FYL2X: log10 kept at the x87's precision until the next arithmetic rounds it.
double Log10Ext(float value) { return std::log10(static_cast<double>(value)); }
// The x87 product of that log and 20 with the precision control at 24 bits.
float Decibels(float ratio) { return static_cast<float>(Log10Ext(ratio) * static_cast<double>(kDecibels)); }

// floor() then _ftol (0x821B40, FISTP qword) and the low 16 bits the caller compares.
std::int16_t FloorToInt16(float value) {
    const double f = std::floor(static_cast<double>(value));
    if (!(f >= -9223372036854775808.0 && f < 9223372036854775808.0)) {
        return 0; // the integer indefinite 0x8000000000000000
    }
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(f))));
}

// (x*x + y*y) + z*z, or (z*z + y*y) + x*x where the components were loaded the other way round.
float Squared(const Vector3& v, bool zyx) {
    return zyx ? v.z * v.z + v.y * v.y + v.x * v.x : v.x * v.x + v.y * v.y + v.z * v.z;
}
Vector3 Minus(const Vector3& a, const Vector3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

// The length of the larger of the move and turn speed vectors (the turn one unless the move one
// is longer).
float FasterLength(const Vector3& move, const Vector3& turn, bool zyx) {
    const float m = Squared(move, zyx);
    const float t = Squared(turn, zyx);
    return std::sqrt(Squared(t < m ? move : turn, zyx));
}

const AudioCollisionBody& BodyOf(const AudioCollisionReport& r, std::uint64_t handle) {
    return r.b.handle == handle && r.a.handle != handle ? r.b : r.a;
}

// CAECollisionAudioEntity::GetCollisionSoundStatus (0x4DA830): the status of the last entry of the
// pair, or the first looping one.
std::uint8_t GetCollisionSoundStatus(const AudioCollisionState& s, std::uint64_t a, std::uint64_t b, std::int32_t& index) {
    std::uint8_t status = AudioCollisionState::kInactive;
    for (std::size_t i = 0; i < AudioCollisionState::kEntries; ++i) {
        const auto& e = s.entries[i];
        if ((e.entityA == a && e.entityB == b) || (e.entityA == b && e.entityB == a)) {
            status = e.status;
            if (status == AudioCollisionState::kLooping) {
                index = static_cast<std::int32_t>(i);
                return status;
            }
        }
    }
    index = static_cast<std::int32_t>(AudioCollisionState::kEntries);
    return status;
}

// CAECollisionAudioEntity::AddCollisionSoundToList (0x4DAAC0): the first entry without a sound.
void AddCollisionSoundToList(AudioCollisionState& s, AudioCollisionSink& sink, std::uint64_t a, std::uint64_t b,
                             std::uint8_t surfaceA, std::uint8_t surfaceB, std::uint64_t sound, std::uint8_t status) {
    for (auto& e : s.entries) {
        if (e.sound != 0) {
            continue;
        }
        e.entityA = a;
        e.entityB = b;
        e.surfaceA = surfaceA;
        e.surfaceB = surfaceB;
        e.sound = sound;
        e.status = status;
        e.loopStopTimeMs = status == AudioCollisionState::kLooping ? sink.TimeMs() + kLoopLifeMs : 0;
        ++s.numActive;
        return;
    }
}

// CAECollisionAudioEntity::ChooseCollisionSoundID (0x4DAA50): not the last id of the surface.
std::int16_t ChooseCollisionSoundId(const AudioCollisionState& s, AudioCollisionSink& sink, std::uint8_t surface) {
    const AudioCollisionLookup& row = gLookup[surface];
    if (row.minSoundId == row.maxSoundId) {
        return static_cast<std::int16_t>(row.minSoundId);
    }
    std::int16_t id;
    do {
        id = static_cast<std::int16_t>(sink.RandomInt(row.minSoundId, row.maxSoundId));
    } while (id == s.soundIdHistory[surface]);
    return id;
}

// CAECollisionAudioEntity::PlayOneShotCollisionSound (0x4DB150): one hit per entity, A's surface
// first; the list entry names the entities in the order of the turn but the surfaces as A, B.
void PlayOneShotCollisionSound(AudioCollisionState& s, AudioCollisionSink& sink, std::uint64_t a, std::uint64_t b,
                               std::uint8_t surfaceA, std::uint8_t surfaceB, float impulse, const Vector3& position) {
    for (int turn = 0; turn < 2; ++turn) {
        const std::uint8_t surface = turn == 0 ? surfaceA : surfaceB;
        const std::uint8_t other = turn == 0 ? surfaceB : surfaceA;
        const std::uint64_t first = turn == 0 ? a : b;
        const std::uint64_t second = turn == 0 ? b : a;
        if (surface >= kSurfaceCount) {
            continue;
        }
        std::int16_t slot = kSlotCollisions;
        if (surface == kSurfacePoolBall) {
            // 0x4DB1F8: a pool ball sounds only against a pool ball, from the minigame bank.
            if (other != surface || !sink.IsSoundBankLoaded(kBankPoolMinigame, kSlotMission4)) {
                return;
            }
            impulse = impulse * kPoolBallImpulse; // kept for the other turn
            slot = kSlotMission4;
        } else {
            if (other == kSurfacePoolBall) {
                return;
            }
            if (surface == kSurfaceBasketball || surface == kSurfacePunchbag) {
                if (!sink.IsSoundBankLoaded(surface == kSurfaceBasketball ? kBankBasketball : kBankGym, kSlotMission4)) {
                    return;
                }
                slot = kSlotMission4;
            }
        }
        const std::int16_t soundId = ChooseCollisionSoundId(s, sink, surface);
        if (soundId == -1) {
            continue;
        }
        // 0x4DB293: the other surface's factor times the impulse, in percent of 500.
        float x = static_cast<float>(gLookup[other].impulseFactor) * impulse;
        x = x * kImpulsePercent;
        if (surface == kSurfaceBmx && other == kSurfacePed) {
            x = x * kBmxOnPed;
        }
        x = x * kImpulseScale;
        std::int16_t floored = FloorToInt16(x);
        const std::int32_t loud = floored > 100 ? 100 : static_cast<std::int32_t>(floored);
        const std::int32_t start = 100 - loud;
        if (static_cast<std::int16_t>(start) >= 100) {
            continue;
        }
        // 0x4DB307: AE_GENERAL_COLLISION's volume less 3 dB; a start past the surface's highest
        // starts there instead, quieter by the share of the sound it skips.
        const float base = static_cast<float>(sink.EventVolume(kGeneralCollisionEvent)) - kVolumeOffset;
        const std::int32_t maxStart = gLookup[surface].maxStartPercent;
        const std::int32_t start16 = static_cast<std::int16_t>(start);
        float volume = base;
        std::int16_t playTime = static_cast<std::int16_t>(start);
        if (start16 > maxStart) {
            const float ratio = static_cast<float>(100 - start16) / static_cast<float>(100 - maxStart);
            volume = base + Decibels(ratio);
            playTime = static_cast<std::int16_t>(maxStart);
        }
        if (volume <= kSilence) {
            continue;
        }
        AudioPlayParams p;
        p.bankSlot = slot;
        p.soundId = soundId;
        p.position = position;
        p.volume = volume;
        p.rollOff = 2.0f;
        p.speed = 1.0f;
        p.doppler = 1.0f;
        p.frameDelay = 0;
        p.flags = kSoundRolledOff | kSoundStartPercentage | kSoundRequestUpdates; // 0x424
        p.speedVariance = kOneShotVariance;
        p.playTime = playTime;
        const std::uint64_t sound = sink.RequestSound(p);
        s.soundIdHistory[surface] = soundId;
        if (sound != 0) {
            AddCollisionSoundToList(s, sink, first, second, surfaceA, surfaceB, sound, AudioCollisionState::kOneShot);
        }
    }
}

// The speed PlayLoopingCollisionSound and UpdateLoopingCollisionSound measure: the two cars'
// difference, or entity A's own when one of the surfaces is a car and the other not a ped. The
// update loads the two cars' difference x first (0x4DA567), so its sums run z, y, x.
bool LoopingSpeed(const AudioCollisionBody& a, const AudioCollisionBody& b, std::uint8_t surfaceA, std::uint8_t surfaceB,
                  bool update, float& magnitude) {
    if (surfaceA == kSurfaceCar && surfaceB == kSurfaceCar) {
        magnitude = FasterLength(Minus(a.moveSpeed, b.moveSpeed), Minus(a.turnSpeed, b.turnSpeed), update);
    } else if ((surfaceA == kSurfaceCar && surfaceB != kSurfacePed) ||
               (surfaceB == kSurfaceCar && surfaceA != kSurfacePed)) {
        magnitude = FasterLength(a.moveSpeed, a.turnSpeed, false);
    } else {
        return false;
    }
    return true;
}

// The loudness of a scrape at a speed (both functions after the speed itself).
void LoopVolumeAndSpeed(AudioCollisionSink& sink, float s, bool forceLooping, float& volume, float& speed) {
    if (forceLooping) {
        s = s * kForcedLoop;
    }
    float ratio = kVolumeRatio * s;
    ratio = ratio < 1.0f ? ratio : 1.0f;
    volume = static_cast<float>(static_cast<double>(Decibels(ratio)) +
                                static_cast<double>(sink.EventVolume(kGeneralCollisionEvent)));
    const float floor = s > kMinLoopSpeed ? s : kMinLoopSpeed;
    speed = floor * kLoopSpeedScale;
}

// CAECollisionAudioEntity::PlayLoopingCollisionSound (0x4DB450).
void PlayLoopingCollisionSound(AudioCollisionState& s, AudioCollisionSink& sink, const AudioCollisionBody& a,
                               const AudioCollisionBody& b, std::uint8_t surfaceA, std::uint8_t surfaceB,
                               const Vector3& position, bool forceLooping) {
    float volume = kSilence;
    float speed = kMinLoopSpeed * kLoopSpeedScale;
    float magnitude = 0.0f;
    if (LoopingSpeed(a, b, surfaceA, surfaceB, false, magnitude) && magnitude != 0.0f) {
        float x = static_cast<float>(gLookup[surfaceA].impulseFactor) * static_cast<float>(gLookup[surfaceB].impulseFactor);
        x = magnitude * x;
        x = x * kFactorScale;
        x = std::sqrt(x);
        x = x * kLoopSpeedFactor;
        const float capped = x < kLoopStartCap ? x : kLoopStartCap;
        LoopVolumeAndSpeed(sink, capped, forceLooping, volume, speed);
    }
    // 0x4DB693: grass, then water, then metal of either surface, else gravel.
    std::int16_t soundId = 1;
    if (sink.IsAudioGrass(surfaceA) || sink.IsAudioGrass(surfaceB)) {
        soundId = 0;
    } else if (sink.IsAudioWater(surfaceA) || sink.IsAudioWater(surfaceB)) {
        soundId = 3;
    } else if (sink.IsAudioMetal(surfaceA) || sink.IsAudioMetal(surfaceB)) {
        soundId = 2;
    }
    AudioPlayParams p;
    p.bankSlot = kSlotCollisions;
    p.soundId = soundId;
    p.position = position;
    p.volume = volume;
    p.rollOff = 2.0f;
    p.speed = speed;
    p.doppler = 1.0f;
    p.flags = kSoundRequestUpdates;
    const std::uint64_t sound = sink.RequestSound(p);
    if (sound != 0) {
        AddCollisionSoundToList(s, sink, a.handle, b.handle, surfaceA, surfaceB, sound, AudioCollisionState::kLooping);
    }
}

// The x87 compare-and-step of UpdateLoopingCollisionSound: towards the target by at most a step.
float StepTo(float current, float target, float step) {
    if (target > current) {
        const float next = current + step;
        return next < target ? next : target;
    }
    if (target < current) {
        const float next = current - step;
        return next > target ? next : target;
    }
    return current; // equal, or a NaN target
}

// CAECollisionAudioEntity::UpdateLoopingCollisionSound (0x4DA540): the speed is not square-rooted
// here and is capped at 1, a pair without a car measures zero.
void UpdateLoopingCollisionSound(AudioCollisionSink& sink, std::uint64_t sound, const AudioCollisionBody& a,
                                 const AudioCollisionBody& b, std::uint8_t surfaceA, std::uint8_t surfaceB,
                                 const Vector3& position, bool forceLooping) {
    float magnitude = 0.0f;
    if (!LoopingSpeed(a, b, surfaceA, surfaceB, true, magnitude)) {
        magnitude = 0.0f;
    }
    float x = static_cast<float>(gLookup[surfaceA].impulseFactor) * static_cast<float>(gLookup[surfaceB].impulseFactor);
    x = magnitude * x;
    x = x * kFactorScale;
    x = x * kLoopSpeedFactor;
    const float capped = x < kLoopUpdateCap ? x : kLoopUpdateCap;
    float volume, speed;
    LoopVolumeAndSpeed(sink, capped, forceLooping, volume, speed);
    const float newVolume = StepTo(sink.SoundVolume(sound), volume, kVolumeStep);
    const float newSpeed = StepTo(sink.SoundSpeed(sound), speed, kSpeedStep);
    sink.UpdateSound(sound, newVolume, newSpeed, position);
}

// The entry's looping sound kept alive and updated with the entities it was started with.
void KeepLooping(AudioCollisionState& s, AudioCollisionSink& sink, std::int32_t index, const AudioCollisionReport& r,
                 bool forceLooping) {
    auto& e = s.entries[static_cast<std::size_t>(index)];
    e.loopStopTimeMs = sink.TimeMs() + kLoopLifeMs;
    if (e.sound == 0) {
        return;
    }
    UpdateLoopingCollisionSound(sink, e.sound, BodyOf(r, e.entityA), BodyOf(r, e.entityB), e.surfaceA, e.surfaceB,
                                r.position, forceLooping);
}

// The sound surface of an entity (0x4DBA60..0x4DBC34).
std::uint8_t SurfaceToUse(const AudioCollisionBody& self, const AudioCollisionBody& other, std::uint8_t surface,
                          std::uint8_t otherSurface, const AudioCollisionReport& r, const AudioCollisionModels& models,
                          AudioCollisionSink& sink) {
    if (self.type != 2) {
        const std::int32_t model = self.modelId;
        if (model == kModelMolotov) {
            return kSurfaceGlass;
        }
        if (model == kModelSatchel) {
            return kSurfaceSatchel;
        }
        if (model == kModelGrenade || model == kModelBomb || model == kModelTeargas) {
            return kSurfaceGrenade;
        }
        // The model indices are compared zero-extended (MOVZX): -1 matches no model.
        const auto mi = [](std::int16_t v) { return static_cast<std::int32_t>(static_cast<std::uint16_t>(v)); };
        if (model == mi(models.basketball)) {
            return kSurfaceBasketball;
        }
        if (model == mi(models.punchbag)) {
            return kSurfacePunchbag;
        }
        if (model == mi(models.grasshouse)) {
            return kSurfaceGrasshouse;
        }
        if (model == mi(models.grayCrate)) {
            return kSurfaceUnbreakableGlass;
        }
        const bool physical = self.type > 1 && self.type < 5;
        if (physical && self.physicalFlag80) {
            return kSurfacePoolBall;
        }
        return surface;
    }
    // 0x4DBA81: a vehicle on a building, its up vector along the normal.
    if (other.type == 1 && r.hasNormal) {
        const Vector3& u = self.up;
        const Vector3& n = r.normal;
        const float dot = u.z * n.z + u.y * n.y + u.x * n.x;
        if (dot > kNormalUpLimit) {
            if (self.bmx) {
                return kSurfaceBmx;
            }
            if (sink.FrictionEffect(otherSurface) != 1) { // FRICTION_EFFECT_SPARKS
                return kSurfaceRubber;
            }
        }
    }
    return self.bmx ? kSurfaceBmx : kSurfaceCar;
}

}

const AudioCollisionLookup& AudioCollisionLookupRow(std::uint8_t surface) {
    return gLookup[surface < kSurfaceCount ? surface : 0];
}

void AudioReportCollision(AudioCollisionState& s, AudioCollisionSink& sink, const AudioCollisionModels& models,
                          const AudioCollisionReport& r) {
    // 0x4DBA10
    if (!sink.IsSoundBankLoaded(kBankCollisions, kSlotCollisions)) {
        return;
    }
    if (s.numActive == static_cast<std::int32_t>(AudioCollisionState::kEntries)) {
        return;
    }
    if (r.relVelSq <= 0.0f) {
        return; // a NaN goes on
    }
    // A's surface first; B's turn sees A's new one.
    std::uint8_t surfaceA = r.surfaceA, surfaceB = r.surfaceB;
    surfaceA = SurfaceToUse(r.a, r.b, surfaceA, surfaceB, r, models, sink);
    surfaceB = SurfaceToUse(r.b, r.a, surfaceB, surfaceA, r, models, sink);
    if (r.forceOneShot) {
        PlayOneShotCollisionSound(s, sink, r.a.handle, r.b.handle, surfaceA, surfaceB, r.impulse, r.position);
        return;
    }
    std::int32_t index = 0;
    const std::uint8_t status = GetCollisionSoundStatus(s, r.a.handle, r.b.handle, index);
    if (r.forceLooping) {
        if (status == AudioCollisionState::kLooping) {
            KeepLooping(s, sink, index, r, true);
        } else {
            PlayLoopingCollisionSound(s, sink, r.a, r.b, surfaceA, surfaceB, r.position, true);
        }
        return;
    }
    switch (status) {
    case AudioCollisionState::kOneShot:
        // Hit again while its hit still plays: the scrape starts.
        PlayLoopingCollisionSound(s, sink, r.a, r.b, surfaceA, surfaceB, r.position, false);
        break;
    case AudioCollisionState::kLooping:
        KeepLooping(s, sink, index, r, false);
        break;
    default:
        PlayOneShotCollisionSound(s, sink, r.a.handle, r.b.handle, surfaceA, surfaceB, r.impulse, r.position);
        break;
    }
}

void AudioCollisionService(AudioCollisionState& s, AudioCollisionSink& sink) {
    // 0x4DA2C0
    const std::uint32_t time = sink.TimeMs();
    for (auto& e : s.entries) {
        if (e.status != AudioCollisionState::kLooping || time < e.loopStopTimeMs) {
            continue;
        }
        if (e.sound != 0) {
            sink.StopSoundAndForget(e.sound);
        }
        const std::uint32_t stop = e.loopStopTimeMs; // left as it was
        e = {};
        e.loopStopTimeMs = stop;
        --s.numActive;
    }
}

void AudioCollisionSoundUpdate(AudioCollisionState& s, std::uint64_t sound, std::int16_t position) {
    // 0x4DA40D: the default case (the collision sounds carry no event).
    if (position != -1) {
        return;
    }
    for (auto& e : s.entries) {
        if (e.sound == sound) {
            const std::uint32_t stop = e.loopStopTimeMs;
            e = {};
            e.loopStopTimeMs = stop;
            --s.numActive;
            return;
        }
    }
}

void AudioCollisionReset(AudioCollisionState& s, AudioCollisionSink& sink) {
    // 0x4DA320
    for (auto& e : s.entries) {
        if (e.status != AudioCollisionState::kLooping) {
            continue;
        }
        if (e.sound != 0) {
            sink.StopSoundAndForget(e.sound);
        }
        const std::uint32_t stop = e.loopStopTimeMs;
        e = {};
        e.loopStopTimeMs = stop;
        --s.numActive;
    }
}

// --- on the ported engine -------------------------------------------------------------------------

class AudioCollisionEngineSink final : public AudioCollisionSink {
public:
    explicit AudioCollisionEngineSink(AudioCollisionEntity& entity) : entity_(entity), engine_(*entity.engine_) {}
    bool IsSoundBankLoaded(std::int16_t bank, std::int16_t slot) override {
        return engine_.Hardware().IsSoundBankLoaded(bank, slot);
    }
    std::int32_t RandomInt(std::int32_t min, std::int32_t max) override { return AudioRandomInt(engine_.Random(), min, max); }
    std::int8_t EventVolume(std::int32_t event) override { return static_cast<std::int8_t>(engine_.DefaultVolume(event)); }
    std::uint32_t TimeMs() override { return engine_.Clock().timeMs; }
    std::uint32_t FrictionEffect(std::uint8_t surface) override {
        const SurfaceInfos* s = engine_.Surfaces();
        return s ? s->GetFrictionEffect(surface) : 0;
    }
    bool IsAudioGrass(std::uint8_t surface) override { return Surfaces() && Surfaces()->IsAudioGrass(surface); }
    bool IsAudioWater(std::uint8_t surface) override { return Surfaces() && Surfaces()->IsAudioWater(surface); }
    bool IsAudioMetal(std::uint8_t surface) override { return Surfaces() && Surfaces()->IsAudioMetal(surface); }
    std::uint64_t RequestSound(const AudioPlayParams& planned) override {
        AudioPlayParams p = planned;
        p.entity = &entity_;
        ++entity_.requested_;
        return reinterpret_cast<std::uintptr_t>(engine_.Sounds().PlaySound(p));
    }
    void StopSoundAndForget(std::uint64_t sound) override { Sound(sound)->StopSoundAndForget(); }
    float SoundVolume(std::uint64_t sound) override { return Sound(sound)->volume; }
    float SoundSpeed(std::uint64_t sound) override { return Sound(sound)->speed; }
    void UpdateSound(std::uint64_t sound, float volume, float speed, const Vector3& position) override {
        AudioSound* s = Sound(sound);
        s->volume = volume;
        s->speed = speed;
        s->SetPosition(position);
    }

private:
    static AudioSound* Sound(std::uint64_t handle) { return reinterpret_cast<AudioSound*>(static_cast<std::uintptr_t>(handle)); }
    const SurfaceInfos* Surfaces() const { return engine_.Surfaces(); }
    AudioCollisionEntity& entity_;
    AudioEngine& engine_;
};

void AudioCollisionEntity::Report(const AudioCollisionReport& report) {
    if (!engine_ || !engine_->Initialised()) {
        return;
    }
    AudioCollisionEngineSink sink(*this);
    AudioReportCollision(state_, sink, models, report);
}

void AudioCollisionEntity::Service() {
    if (!engine_) {
        return;
    }
    AudioCollisionEngineSink sink(*this);
    AudioCollisionService(state_, sink);
}

void AudioCollisionEntity::Reset() {
    if (!engine_) {
        return;
    }
    AudioCollisionEngineSink sink(*this);
    AudioCollisionReset(state_, sink);
}

void AudioCollisionEntity::UpdateParameters(AudioSound& sound, std::int16_t position) {
    AudioCollisionSoundUpdate(state_, reinterpret_cast<std::uintptr_t>(&sound), position);
}


namespace exe_tables {

bool LoadAudioCollision(ExeReader& reader) {
    AudioCollisionLookup table[AudioCollisionState::kSurfaces]{};
    for (std::uint32_t i = 0; i < AudioCollisionState::kSurfaces; ++i) {
        const std::uint32_t row = 0x8AD908 + 16 * i;
        table[i] = {reader.I32(row), reader.I32(row + 4), reader.I32(row + 8), reader.I32(row + 12)};
    }
    if (!reader.Ok()) {
        return false;
    }
    std::copy(std::begin(table), std::end(table), std::begin(gLookup));
    return true;
}

}

}
