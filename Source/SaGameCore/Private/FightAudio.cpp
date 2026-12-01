#include "FightAudio.h"

#include <bit>

namespace sa {
namespace {

// CAEPedAudioEntity::HandlePedSwing (0x4E1A40) and HandlePedHit (0x4E1CC0) choose the sounds in
// switches on the weapon and the anim event; the values below are the immediates of those cases
// (the addresses are the cases' code).
struct MeleeSound {
    std::int16_t bankSlot{5};
    std::int16_t first{-1}, last{-1}; // a range is drawn with GetRandomNumberInRange (0x4D9C10)
    float volume{};                   // added to the event's volume
    float speed{1.0f};
    std::uint32_t variance{0x3D70D845u}; // the speed variance's bits
};

constexpr std::uint32_t kSwingVariance = 0x3D23D70Au;        // 0x4E1BB3
constexpr float kSlow = std::bit_cast<float>(0x3F570A3Du);   // 0x4E1B1C: 0.84
constexpr float kSlower = std::bit_cast<float>(0x3F2B851Fu); // 0x4E1B0D: 0.67

MeleeSound OneSound(std::int16_t id, float volume, float speed = 1.0f, std::uint32_t variance = 0x3D70D845u) {
    return {5, id, id, volume, speed, variance};
}

MeleeSound RandomSound(std::int16_t first, std::int16_t last, float volume) {
    return {5, first, last, volume};
}

// 0x4E1A40: the swing (event 60).
MeleeSound SwingSound(std::int32_t weapon, std::int32_t swingType) {
    if (swingType >= 64) { // the second switch (table 0x4E1CAC) overrides the weapon's sound
        return OneSound(87, swingType >= 67 ? -2.0f : -6.0f, kSlow, kSwingVariance); // 0x4E1B5D, 0x4E1B74
    }
    switch (weapon) { // tables 0x4E1C7C, 0x4E1C60
    case 2:
    case 15: return OneSound(47, 0.0f, 1.0f, kSwingVariance); // 0x4E1AE8
    case 3:
    case 7: return OneSound(86, 0.0f, kSlow, kSwingVariance); // 0x4E1B17
    case 4:
    case 8: return OneSound(88, -3.0f, 1.0f, kSwingVariance); // 0x4E1B26
    case 5:
    case 6: return OneSound(86, 0.0f, kSlower, kSwingVariance); // 0x4E1B08
    case 10:
    case 11:
    case 12:
    case 13: return OneSound(86, -6.0f, kSlow, kSwingVariance); // 0x4E1B33
    default: return OneSound(87, -6.0f, kSlow, kSwingVariance); // 0x4E1B48
    }
}

// 0x4E1D5E: the weapon's own hit sound (tables 0x4E2268, 0x4E2234); none for the chainsaw.
MeleeSound WeaponHitSound(std::int32_t weapon) {
    switch (weapon) {
    case 1: return OneSound(44, 0.0f);                    // 0x4E1D8F
    case 2: return OneSound(48, 0.0f);                    // 0x4E1D99
    case 3: return OneSound(35, 0.0f);                    // 0x4E1DA3
    case 4: return OneSound(57, 0.0f, 1.0f, 0x3CF5C28Fu); // 0x4E1DB7
    case 5: return OneSound(34, 0.0f);                    // 0x4E1DC9
    case 6: return OneSound(75, 0.0f);                    // 0x4E1DD3
    case 7: return OneSound(67, 0.0f);                    // 0x4E1DAD
    case 8: return OneSound(56, 0.0f);                    // 0x4E1DDD
    case 9: return OneSound(-1, 0.0f);                    // 0x4E1E0D
    case 10:
    case 11:
    case 12:
    case 13: return OneSound(50, 0.0f);                    // 0x4E1DF1
    case 14: return OneSound(54, 0.0f, 1.0f, 0x3D8F5C29u); // 0x4E1DFB
    case 15: return OneSound(46, 0.0f);                    // 0x4E1DE7
    default: return OneSound(58, 0.0f);                    // 0x4E1D86
    }
}

struct MeleeSounds {
    int count{};
    MeleeSound rows[2]{};

    void Add(const MeleeSound& sound) {
        if (sound.first >= 0) {
            rows[count++] = sound;
        }
    }
};

// 0x4E1CC0: a strike that touched (events 61..68): the weapon's sound, then a second one.
MeleeSounds HitSounds(std::int32_t weapon, std::int32_t event, bool victimPed) {
    MeleeSounds out;
    MeleeSound hit = WeaponHitSound(weapon);
    if (!victimPed) { // table 0x4E2328
        if (event == 64 || event == 68) {
            return out; // 0x4E202B: only the collision report
        }
        if (event >= 65) {
            hit.first = hit.last = 58; // 0x4E206E
        }
        // 0x4E1FE0: the volume is 0x4DA510 of the struck surface. Not ported: 1 for every surface.
        hit.volume = 1.0f;
        out.Add(hit);
        return out;
    }
    // Table 0x4E2298.
    constexpr float kSecond = -3.0f; // 0x4E1CF2: where a case leaves the second volume alone
    const bool blade = weapon == 4 || weapon == 8;
    const bool chainsaw = weapon == 9;
    const bool flowers = weapon == 14;
    switch (event) {
    case 61:
    case 62:
    case 63: // tables 0x4E22D0, 0x4E22F8, 0x4E231C
        if (blade) {
            out.Add(OneSound(81, -9.0f)); // 0x4E1F05
        } else if (chainsaw) {
            out.Add({3, 7, 9, kSecond}); // 0x4E1F17: its own bank slot
        } else if (flowers) {
            out.Add(hit); // 0x4E1E59
        } else if (event == 63) {
            hit.volume = weapon == 5 ? -10.0f : -15.0f; // 0x4E1F43, 0x4E1F5D
            out.Add(hit);
            out.Add(OneSound(82, -6.0f));
        } else {
            hit.volume = weapon == 1 ? 1.0f : weapon == 5 ? -10.0f : -15.0f; // 0x4E1E5E..0x4E1EE5
            out.Add(hit);
            out.Add(event == 61 ? RandomSound(40, 43, kSecond) : RandomSound(36, 39, kSecond));
        }
        break;
    case 64:
        out.Add(OneSound(82, -6.0f)); // 0x4E1F77
        break;
    case 65:
    case 66:
    case 67:
        hit.first = hit.last = 58; // 0x4E1F89, 0x4E1FA0: the weapon's variance stays
        out.Add(hit);
        out.Add(event == 66 ? RandomSound(36, 39, kSecond) : RandomSound(40, 43, kSecond));
        break;
    case 68:
        out.Add(RandomSound(59, 62, kSecond)); // 0x4E1FB7
        break;
    default:
        break;
    }
    return out;
}

} // namespace

std::vector<AudioPlayParams> FightSounds(std::int32_t weapon, std::int32_t event, bool victimPed,
                                         std::int32_t swingType, float volume, float defaultVolume,
                                         const std::function<std::int32_t(std::int32_t, std::int32_t)>& random) {
    if ((weapon < 0 || weapon > 15) && weapon != 45)
        return {};
    if (event < 60 || event > 68 || (event == 60 && (swingType < 61 || swingType > 68)))
        return {};
    MeleeSounds sounds;
    if (event == 60) {
        sounds.Add(SwingSound(weapon, swingType));
    } else {
        sounds = HitSounds(weapon, event, victimPed);
    }
    std::vector<AudioPlayParams> out;
    for (int i = 0; i < sounds.count; ++i) {
        const MeleeSound& row = sounds.rows[i];
        AudioPlayParams p;
        p.bankSlot = row.bankSlot;
        // A case draws at most one number.
        p.soundId = static_cast<std::int16_t>(row.first != row.last ? random(row.first, row.last) : row.first);
        p.volume = (defaultVolume + (event == 60 ? 0.f : volume)) + row.volume;
        p.speed = row.speed;
        p.speedVariance = std::bit_cast<float>(row.variance);
        p.flags = kSoundLifespanTiedToPhysical;
        p.event = event;
        out.push_back(p);
    }
    return out;
}
} // namespace sa
