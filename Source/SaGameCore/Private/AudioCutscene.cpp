#include "AudioCutscene.h"

#include "AudioHardware.h"
#include "ExeTablesInternal.h"

#include <cctype>
#include <string>
#include <vector>

namespace sa {
namespace {

struct CutsceneTrack {
    std::string name;
    std::int16_t trackId;
};
// gaCutsceneTrackLookup (0x8D0AA8): a name pointer and a track per cutscene, up to a null name;
// read from the player's executable.
std::vector<CutsceneTrack> gCutsceneTracks; // per-process: read once by exe_tables::LoadAudioCutscene

// 0x8AE538
constexpr std::int16_t kBeatTracks[14] = {180, 175, 178, 179, 177, 175, 175, 175, 175, 176, 184, 183, 182, 181};

bool EqualNoCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

}

std::int16_t FindCutsceneAudioTrackId(std::string_view name) {
    for (const CutsceneTrack& t : gCutsceneTracks) {
        if (EqualNoCase(name, t.name)) {
            return t.trackId;
        }
    }
    return -1;
}

std::int16_t BeatTrackId(std::int32_t index) {
    return index >= 0 && index < 14 ? kBeatTracks[index] : static_cast<std::int16_t>(-1);
}

bool AudioCutsceneTrackManager::Initialise(AudioTrackHardware& hardware, std::int16_t channel) {
    // 0x5B9630
    hardware_ = &hardware;
    channel_ = channel;
    playRequest_ = paused_ = false;
    trackFlags_ = 0;
    startOffsetMs_ = 0;
    status_ = Off;
    trackId_ = -1;
    return true;
}

void AudioCutsceneTrackManager::PreloadCutsceneTrack(std::int16_t trackId, bool wait) {
    // 0x4DC0E0
    trackId_ = trackId;
    startOffsetMs_ = 0;
    status_ = Preloading;
    if (!wait) {
        return;
    }
    for (std::int32_t i = 0; i < kMaxWaitServices; ++i) {
        Service(hardware_->GetTrackPlayTime(), false);
        hardware_->Service();
        if (status_ == Ready) {
            return;
        }
    }
}

void AudioCutsceneTrackManager::StopCutsceneTrack() {
    // 0x4DBE80
    if (status_ <= Playing) {
        status_ = StopRequested;
    }
    playRequest_ = false;
    paused_ = false;
}

std::uint8_t AudioCutsceneTrackManager::GetCutsceneTrackStatus() const {
    switch (status_) {
    case Preloading:
    case WaitingReady:
        return 1;
    case Ready:
        return 2;
    case Playing:
        return 3;
    case StopRequested:
    case StopSound:
    case Stop:
    case WaitingStop:
        return 4;
    default:
        return 0;
    }
}

void AudioCutsceneTrackManager::StartTrackPlayback() {
    // 0x4DBF10: no bass EQ, secondary | unduckable | clamp | not-stream (no music flag), -3 dB.
    hardware_->DisableBassEq();
    hardware_->SetChannelFlags(channel_, 0, kAudioChannelSecondaryGroup | kAudioChannelUnduckable |
                                                kAudioChannelClampToNegative | kAudioChannelIsNotStream);
    hardware_->SetChannelVolume(channel_, 0, -3.0f);
    hardware_->StartTrackPlayback();
}

void AudioCutsceneTrackManager::Service(std::int32_t playTime, bool paused) {
    // 0x4DBFB0
    switch (status_) {
    case Preloading:
        hardware_->PlayTrack(static_cast<std::uint32_t>(trackId_), -1, startOffsetMs_, trackFlags_, false, false);
        status_ = WaitingReady;
        break;
    case WaitingReady:
        if (playTime == -2) {
            status_ = Ready;
        }
        break;
    case Ready:
        if (playRequest_) {
            StartTrackPlayback();
            status_ = Playing;
            playRequest_ = false;
        }
        break;
    case Playing:
        // CheckForPause (0x4DBF60)
        hardware_->SetChannelFrequencyScalingFactor(channel_, 0, paused || paused_ ? 0.0f : 1.0f);
        if (playTime == -6) {
            status_ = Off;
        }
        break;
    case StopRequested:
    case Stop:
        hardware_->StopTrack();
        status_ = WaitingStop;
        break;
    case StopSound:
        hardware_->StopSound(channel_, 0);
        status_ = Stop;
        break;
    case WaitingStop:
        if (playTime == -6) {
            status_ = Off;
        } else if (playTime == -2 || playTime == -7) {
            hardware_->StopTrack();
        }
        break;
    default:
        break;
    }
}


namespace exe_tables {

bool LoadAudioCutscene(ExeReader& reader) {
    // 0x5AFA50 walks the table until a null name and returns the track's low word.
    std::vector<CutsceneTrack> tracks;
    for (std::uint32_t entry = 0x8D0AA8; reader.Ok(); entry += 8) {
        const std::uint32_t name = reader.U32(entry);
        if (name == 0) {
            break;
        }
        if (tracks.size() == 1024) {
            reader.Fail("no null name in 1024 entries");
            break;
        }
        tracks.push_back({reader.String(name, 64), reader.I16(entry + 4)});
    }
    if (!reader.Ok() || tracks.empty()) {
        return false;
    }
    gCutsceneTracks = std::move(tracks);
    return true;
}

}

}
