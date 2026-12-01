#pragma once

#include "AudioSoundManager.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>

namespace sa {

class AudioHardware;

// CAEAudioUtility::GetBankAndSoundFromScriptSlotAudioEvent (0x4D9CC0): a script sound id
// (LOAD_MISSION_AUDIO's second argument) as a bank and a sound in it; sound -1 loads the bank.
struct ScriptAudioBankSound {
    std::int32_t bank{-1};
    std::int32_t sound{-1};
};
SA_CORE_API std::optional<ScriptAudioBankSound> BankAndSoundFromScriptSlotAudioEvent(std::int32_t event, std::int32_t slot);

// The script commands pass slot 1..4; the executable's case takes (uint8)(slot) - 1 as a byte,
// so slot 0 becomes 255 and every function ignores it (0x4851B2).
SA_CORE_API std::uint8_t MissionAudioSlotFromScript(std::int32_t slot);

// 0x0394 PLAY_MISSION_PASSED_TUNE (case 0x4842AF): tunes 1 and 2 preload beat track tune + 10
// (CAudioEngine::PreloadBeatTrack 0x507F40) and play it as the mission complete track
// (PlayPreloadedBeatTrack(true) 0x507180); any other tune does nothing.
SA_CORE_API std::optional<std::int16_t> MissionPassedTuneBeatIndex(std::int32_t tune);

// 0x041E SET_RADIO_CHANNEL (case 0x489B74): -1 does nothing; 11 is taken as 12; the station is
// the low byte plus one (INC AL), passed to CAudioEngine::RetuneRadio (0x507E10). Script channels
// 0..10 are stations 1..11, 11 is radio off (13).
SA_CORE_API std::optional<std::int8_t> RadioStationFromScriptChannel(std::int32_t channel);

// CAEScriptAudioEntity's four mission audio slots (bank slots 26..29): PreloadMissionAudio
// (0x4EC190), GetMissionAudioLoadingStatus (0x4EBF60), PlayLoadedMissionAudio (0x4EC270),
// IsMissionAudioSampleFinished (0x4EBFE0), ClearMissionAudio (0x4EC040), the position and
// attachment setters (0x4EC0C0, 0x4EC100) and the mission audio part of UpdateParameters
// (0x4EC970). The script sounds by event (horns, the resident bank sounds of
// ProcessMissionAudioEvent) are not part of this port.
class SA_CORE_API AudioScriptEntity : public AudioEntity {
public:
    static constexpr std::int16_t kFirstBankSlot = 26;

    // entityPosition: the position of an attached ped or object handle (nullopt when it no
    // longer exists). eventVolume: EventVol.dat's byte for an event.
    void Initialise(AudioHardware& hardware, AudioSoundManager& sounds,
                    std::function<std::int8_t(std::int32_t)> eventVolume,
                    std::function<std::optional<Vector3>(std::int32_t)> entityPosition);
    void Reset(); // 0x4EC150 (the mission audio slots)

    void PreloadMissionAudio(std::uint8_t slot, std::int32_t event);
    // 1 loaded (also for a slot out of range or never preloaded), 0 still loading.
    std::uint8_t GetMissionAudioLoadingStatus(std::uint8_t slot) const;
    void PlayLoadedMissionAudio(std::uint8_t slot);
    bool IsMissionAudioSampleFinished(std::uint8_t slot) const;
    void ClearMissionAudio(std::uint8_t slot);
    void SetMissionAudioPosition(std::uint8_t slot, const Vector3& position);
    void AttachMissionAudioToEntity(std::uint8_t slot, std::int32_t entity);
    std::int32_t GetMissionAudioEvent(std::uint8_t slot) const; // 0x4EC020
    // 0x4EC4D0: the attached entity's position, else the set position; none for an unset
    // (-1000, -1000, -1000) or zero position. An entity that no longer exists counts as detached
    // (the executable clears the reference).
    std::optional<Vector3> GetMissionAudioPosition(std::uint8_t slot) const;

    void UpdateParameters(AudioSound& sound, std::int16_t position) override;

    struct Link {
        std::int32_t event{-1};       // m_nAudioEvent
        std::int32_t bank{-1};        // m_nBankId
        std::int32_t sound{-1};       // m_nBankSlotId (the sound in the bank)
        AudioSound* playing{};        // +0x10, cleared when the sound reports -1
        std::int32_t entity{};        // m_pEntity as a host handle, 0 for none
        Vector3 position{-1000.f, -1000.f, -1000.f};
    };
    const Link& Slot(std::uint8_t slot) const { return links_[slot]; }

private:
    AudioHardware* hardware_{};
    AudioSoundManager* sounds_{};
    std::function<std::int8_t(std::int32_t)> eventVolume_;
    std::function<std::optional<Vector3>(std::int32_t)> entityPosition_;
    std::array<Link, 4> links_{};
};

}
