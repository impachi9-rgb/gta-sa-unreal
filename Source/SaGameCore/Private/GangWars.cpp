// CGangWars from the gta_sa.exe 1.0 US disassembly (the x87 runs with PC=24, so every step is
// a float). Where gta-reversed's GangWars.cpp differs, the executable is followed; see
// docs/notes/gang-wars.ru.md.
#include "GangWars.h"
#include "SaveBytes.h"

#include <cmath>

namespace sa {
namespace {

constexpr std::array<std::uint8_t, 10> kGangR{200, 70, 255, 0, 255, 200, 240, 0, 255, 255};
constexpr std::array<std::uint8_t, 10> kGangG{0, 200, 200, 0, 220, 200, 140, 200, 255, 255};
constexpr std::array<std::uint8_t, 10> kGangB{200, 0, 0, 200, 190, 200, 240, 255, 255, 255};

// __ftol (0x821B40): truncation.
std::int32_t Ftol(float value) { return static_cast<std::int32_t>(value); }

// FILD of __ftol's result with 2^32 added when negative: the value read as unsigned.
float UnsignedToFloat(std::int32_t value) {
    return static_cast<float>(static_cast<std::uint32_t>(value));
}

// CTimer::GetTimeStepInMilliseconds as these callers inline it: ftol(ms_fTimeStep * 0.02 * k).
std::int32_t StepMilliseconds(float timeStep, float scale) { return Ftol(timeStep * 0.02f * scale); }

void Message(GangWarsWorld& world, const char* key) { world.AddMessage(key, key); }

// What CTheZones::GetZoneInfo(&zoneInfo) points at, as the executable keeps it: the zone info of
// the navigation zone.
std::int32_t InfoOfZone(const TheZones& zones, unsigned zone) {
    const Zone* z = zones.GetNavigationZone(zone);
    return z ? z->infoIndex : -1;
}

}

ZoneRadarColour GangColour(std::int32_t gang) {
    const auto g = static_cast<std::size_t>(gang);
    return g < kGangR.size() ? ZoneRadarColour{kGangR[g], kGangG[g], kGangB[g], 255} : ZoneRadarColour{};
}

std::uint32_t GangBlipColour(std::int32_t gang) {
    const ZoneRadarColour c = GangColour(gang);
    return (static_cast<std::uint32_t>(c.red) << 24) | (static_cast<std::uint32_t>(c.green) << 16) |
           (static_cast<std::uint32_t>(c.blue) << 8) | 0xFFu;
}

ZoneInfo* GangWars::FoughtOver(TheZones& zones) const {
    return state_.zoneInfoToFightOver < 0 ? nullptr
                                          : zones.GetZoneInfo(static_cast<unsigned>(state_.zoneInfoToFightOver));
}

// RadarMode 2 (flags & 0xDF | 0x40) and the colour 255, 0, 0, 160 on the zone fought over.
void GangWars::MarkZoneAttacked(TheZones& zones) const {
    if (ZoneInfo* info = FoughtOver(zones)) {
        info->flags = static_cast<std::uint8_t>((info->flags & 0xDFu) | 0x40u);
        info->colour = {255, 0, 0, 160};
    }
}

// 0x443920 (protected stub 0x156B150).
void GangWars::InitAtStartOfGame() {
    state_.gangWarsActive = false;
    state_.state = gang::kNotInWar;
    state_.state2 = gang::kNoAttack;
    state_.provocation = 0.0f;
    state_.numSpecificZones = 0;
    state_.isPlayerOnAMission = false;
}

// 0x443950, called by CDarkel::RegisterKillByPlayer with the ped type.
void GangWars::AddKillToProvocation(const TheZones& zones, std::int32_t pedType, bool playerOnMission) {
    if (!state_.canTriggerGangWarWhenOnAMission && playerOnMission) {
        return;
    }
    if (pedType != 7 && pedType != 9) {
        return;
    }
    if (state_.numSpecificZones != 0) {
        bool found = false;
        for (std::int32_t i = 0; i < state_.numSpecificZones && !found; ++i) {
            const ZoneInfo* info =
                zones.GetZoneInfo(static_cast<unsigned>(InfoOfZone(zones, static_cast<unsigned>(state_.specificZones[i]))));
            found = info && info->gangDensity[static_cast<std::size_t>(pedType - 7)] != 0;
        }
        if (!found) {
            return;
        }
    }
    state_.provocation += 1.0f;
}

// 0x443AA0.
bool GangWars::GangWarGoingOn() const {
    return state_.state != gang::kNotInWar || state_.state2 != gang::kNoAttack;
}

// 0x443AC0.
bool GangWars::GangWarFightingGoingOn() const {
    return state_.state != gang::kNotInWar || state_.state2 == gang::kPlayerCameToWar;
}

// 0x443AE0: Grove holds the zone when its density is not zero and not below Ballas plus Vagos.
bool GangWars::DoesPlayerControlThisZone(const ZoneInfo& info) {
    const unsigned grove = info.gangDensity[gang::kGrove];
    return grove != 0 && grove >= unsigned(info.gangDensity[gang::kBallas]) + info.gangDensity[gang::kVagos];
}

// 0x443F80 (protected stub 0x15699C0).
bool GangWars::CanPlayerStartAGangWarHere(const TheZones& zones, std::int32_t info) const {
    if (state_.trainingMission) {
        return info == state_.zoneInfoForTraining;
    }
    if (state_.numSpecificZones == 0) {
        return true;
    }
    for (std::int32_t i = 0; i < state_.numSpecificZones; ++i) {
        if (InfoOfZone(zones, static_cast<unsigned>(state_.specificZones[i])) == info) {
            return true;
        }
    }
    return false;
}

void GangWars::FillZonesWithGangColours(TheZones& zones, bool disabled) const {
    std::array<std::uint8_t, 380> eligible{};
    for (unsigned i = 0; i < zones.ZoneInfos().size() && i < eligible.size(); ++i) {
        eligible[i] = CanPlayerStartAGangWarHere(zones, static_cast<std::int32_t>(i));
    }
    zones.FillZonesWithGangColours(disabled, {GangColour(0), GangColour(1), GangColour(2)},
                                   std::span<const std::uint8_t>(eligible.data(), zones.ZoneInfos().size()));
}

// 0x443B00. CCarCtrl::InitSequence (stub 0x15616E0) and FindSequenceElement (0x1565130) pick the
// order the enemy zones are tried in; the Grove zones next to one are scanned in array order.
// The zone, gang and point of attack of a near candidate stay set when it is too close (60).
bool GangWars::PickZoneToAttack(const TheZones& zones, GangWarsWorld& world, CrtRandom& random) {
    const auto navigation = zones.NavigationZones();
    const auto count = static_cast<std::int32_t>(navigation.size());
    if (count == 0) {
        return false;
    }
    const std::int32_t offset = random.Next() % count;
    const bool otherWay = ((random.Next() >> 4) & 1) != 0;
    for (std::int32_t i = 0; i < count; ++i) {
        const std::int32_t element = otherWay ? (i + offset) % count : (count - i + offset) % count;
        const Zone& enemy = navigation[static_cast<std::size_t>(element)];
        if (enemy.infoIndex == 0) {
            continue;
        }
        const ZoneInfo* enemyInfo = zones.GetZoneInfo(static_cast<unsigned>(enemy.infoIndex));
        if (!enemyInfo || unsigned(enemyInfo->gangDensity[gang::kBallas]) + enemyInfo->gangDensity[gang::kVagos] <= 19) {
            continue;
        }
        for (std::int32_t j = 0; j < count; ++j) {
            const Zone& zone = navigation[static_cast<std::size_t>(j)];
            if (zone.infoIndex == 0) {
                continue;
            }
            // Grove Street itself (2500, -1666) is never attacked.
            if (!(2500.0f < float(zone.minimum[0]) || float(zone.maximum[0]) < 2500.0f ||
                  -1666.0f < float(zone.minimum[1]) || float(zone.maximum[1]) < -1666.0f)) {
                continue;
            }
            const ZoneInfo* info = zones.GetZoneInfo(static_cast<unsigned>(zone.infoIndex));
            if (!info || info->gangDensity[gang::kGrove] <= 15) {
                continue;
            }
            if (!(TheZones::Calc2DDistanceBetween2Zones(enemy, zone) < 10.0f)) {
                continue;
            }
            state_.zoneInfoToFightOver = zone.infoIndex;
            state_.gang1 = enemyInfo->gangDensity[gang::kVagos] < enemyInfo->gangDensity[gang::kBallas] ? gang::kBallas
                                                                                                        : gang::kVagos;
            state_.pointOfAttack = {float(std::int32_t(zone.minimum[0]) + zone.maximum[0]) * 0.5f,
                                    float(std::int32_t(zone.minimum[1]) + zone.maximum[1]) * 0.5f, 10.0f};
            state_.zoneToFightOver = j;
            const Vector3 player = world.PlayerCoors();
            const float dx = state_.pointOfAttack.x - player.x, dy = state_.pointOfAttack.y - player.y;
            if (std::sqrt(dy * dy + dx * dx) > 60.0f) {
                return true;
            }
        }
    }
    return false;
}

// 0x443DB0: 648000 + rand / 32767 * 0.9 * 1080000 ms, truncated.
float GangWars::CalculateTimeTillNextAttack(CrtRandom& random) {
    const float r = static_cast<float>(random.Next());
    return UnsignedToFloat(Ftol(r * 3.0518509e-05f * 0.9f * 1080000.0f + 648000.0f));
}

// 0x443DE0, every 256th frame (the low byte of the frame counter is 56).
void GangWars::UpdateTerritoryUnderControlPercentage(const TheZones& zones, GangWarsWorld& world) {
    std::int32_t grove = 0, ballas = 0, vagos = 0;
    for (const Zone& zone : zones.NavigationZones()) {
        if (zone.infoIndex == 0) {
            continue;
        }
        const ZoneInfo* info = zones.GetZoneInfo(static_cast<unsigned>(zone.infoIndex));
        if (!info) {
            continue;
        }
        const unsigned enemy = unsigned(info->gangDensity[gang::kBallas]) + info->gangDensity[gang::kVagos];
        if (enemy == 0 && info->gangDensity[gang::kGrove] == 0) {
            continue;
        }
        if (info->gangDensity[gang::kGrove] < enemy) {
            if (info->gangDensity[gang::kVagos] < info->gangDensity[gang::kBallas]) {
                ++ballas;
            } else {
                ++vagos;
            }
        } else {
            ++grove;
        }
    }
    const float held = static_cast<float>(grove);
    world.SetStatValue(gang::kStatTerritoriesHeld, held);
    const float highest = world.GetStatValue(gang::kStatHighestTerritoriesHeld);
    world.SetStatValue(gang::kStatHighestTerritoriesHeld, held <= highest ? highest : held);
    state_.territoryUnderControlPercentage = static_cast<float>(vagos + ballas + grove);
    if (state_.territoryUnderControlPercentage == 0.0f) {
        return;
    }
    state_.territoryUnderControlPercentage = held / static_cast<float>(vagos + ballas + grove);
    // GangRatings / GangRatingStrength sorted by strength, strongest first, as the
    // executable's exchange loop does it.
    std::int32_t s0 = grove, s1 = ballas, s2 = vagos;
    std::int32_t r0 = gang::kGrove, r1 = gang::kBallas, r2 = gang::kVagos;
    bool swapped = false;
    do {
        std::int32_t second = 0, secondRating = 0;
        for (;;) {
            swapped = s0 < s1;
            second = s1;
            secondRating = r1;
            if (swapped) {
                second = s0;
                secondRating = r0;
                s0 = s1;
                r0 = r1;
            }
            if (s2 <= second) {
                break;
            }
            s1 = s2;
            r1 = r2;
            s2 = second;
            r2 = secondRating;
        }
        s1 = second;
        r1 = secondRating;
    } while (swapped);
    state_.gangRatingStrength = {s0, s1, s2};
    state_.gangRatings = {r0, r1, r2};
}

// 0x443FF0 (stub 0x156DD40).
void GangWars::ClearSpecificZonesToTriggerGangWar(TheZones& zones) {
    state_.numSpecificZones = 0;
    FillZonesWithGangColours(zones, false);
}

// 0x444010: no bound check, as in the executable; the port drops a seventh zone.
void GangWars::SetSpecificZoneToTriggerGangWar(TheZones& zones, std::int32_t zone) {
    if (state_.numSpecificZones >= 0 && state_.numSpecificZones < static_cast<std::int32_t>(state_.specificZones.size())) {
        state_.specificZones[static_cast<std::size_t>(state_.numSpecificZones)] = zone;
        ++state_.numSpecificZones;
    }
    FillZonesWithGangColours(zones, false);
}

// 0x444300.
void GangWars::StartDefensiveGangWar(TheZones& zones, GangWarsWorld& world, CrtRandom& random) {
    if (!PickZoneToAttack(zones, world, random)) {
        state_.timeTillNextAttack = CalculateTimeTillNextAttack(random);
        return;
    }
    state_.difficulty = state_.territoryUnderControlPercentage;
    world.SetHelpMessage("GW_ATK");
    state_.state2 = gang::kWarNotified;
    const Vector3 player = world.PlayerCoors();
    const float dx = player.x - state_.pointOfAttack.x, dy = player.y - state_.pointOfAttack.y;
    state_.fightTimer = Ftol(std::sqrt(dx * dx + dy * dy) * 200.0f + 240000.0f);
    state_.radarBlip = world.SetCoordBlip(state_.pointOfAttack, GangBlipColour(state_.gang1));
    std::int32_t sprite = 0x13; // RADAR_SPRITE_ENEMYATTACK
    switch (state_.gang1) {
    case gang::kBallas: sprite = 0x3B; break;
    case gang::kVagos:
    case gang::kDaNang: sprite = 0x3C; break;
    case gang::kRifa: sprite = 0x3A; break;
    default: break;
    }
    world.SetBlipSprite(state_.radarBlip, sprite);
    state_.playerIsCloseby = false;
    MarkZoneAttacked(zones);
}

// 0x445E80: every gang but Grove loses removeMult of its density (below 4 is 0), Grove gains it.
bool GangWars::MakePlayerGainInfluenceInZone(TheZones& zones, GangWarsWorld& world, float removeMult) {
    ZoneInfo* info = FoughtOver(zones);
    if (!info) {
        return true;
    }
    const bool controlled = DoesPlayerControlThisZone(*info);
    std::int32_t remaining = 0;
    for (std::size_t g = 0; g < 10; ++g) {
        if (g == gang::kGrove) {
            continue;
        }
        const std::uint8_t before = info->gangDensity[g];
        info->gangDensity[g] = static_cast<std::uint8_t>(Ftol((1.0f - removeMult) * static_cast<float>(before)));
        if (info->gangDensity[g] < 4) {
            info->gangDensity[g] = 0;
        }
        info->gangDensity[gang::kGrove] =
            static_cast<std::uint8_t>(info->gangDensity[gang::kGrove] + static_cast<std::uint8_t>(before - info->gangDensity[g]));
        remaining += info->gangDensity[g];
    }
    if (!controlled && DoesPlayerControlThisZone(*info)) {
        world.IncrementStat(gang::kStatTerritoriesTaken, 1.0f);
    }
    return remaining == 0;
}

// 0x445F50 (stub 0x1565090): Grove grows by density up to 55.
void GangWars::StrengthenPlayerInfluenceInZone(TheZones& zones, GangWarsWorld& world, std::int32_t density) {
    ZoneInfo* info = FoughtOver(zones);
    if (!info) {
        return;
    }
    const bool controlled = DoesPlayerControlThisZone(*info);
    if (info->gangDensity[gang::kGrove] < 55) {
        const std::int32_t grown = std::int32_t(info->gangDensity[gang::kGrove]) + density;
        info->gangDensity[gang::kGrove] = static_cast<std::uint8_t>(grown < 55 ? grown : 55);
    }
    if (!controlled && DoesPlayerControlThisZone(*info)) {
        world.IncrementStat(gang::kStatTerritoriesTaken, 1.0f);
    }
}

// 0x445FD0: the byte of the gang grows by density (wrapping) when the zone has any of the three
// gangs; losing control counts a territory lost.
void GangWars::MakeEnemyGainInfluenceInZone(TheZones& zones, GangWarsWorld& world, std::int32_t gangId,
                                            std::int32_t density) {
    ZoneInfo* info = FoughtOver(zones);
    if (!info || gangId < 0 || gangId >= 10) {
        return;
    }
    const bool controlled = DoesPlayerControlThisZone(*info);
    if (unsigned(info->gangDensity[gang::kBallas]) + info->gangDensity[gang::kGrove] + info->gangDensity[gang::kVagos] == 0) {
        return;
    }
    auto& value = info->gangDensity[static_cast<std::size_t>(gangId)];
    value = static_cast<std::uint8_t>(value + static_cast<std::uint8_t>(density));
    if (controlled && !DoesPlayerControlThisZone(*info)) {
        world.IncrementStat(gang::kStatTerritoriesLost, 1.0f);
    }
}

// 0x446050.
void GangWars::StartOffensiveGangWar(TheZones& zones, GangWarsWorld& world, std::uint32_t now) {
    auto& s = state_;
    s.coorsOfPlayerAtStartOfWar = world.PlayerCoors();
    unsigned zone = 0;
    const ZoneInfo* found = zones.GetZoneInfo(s.coorsOfPlayerAtStartOfWar, &zone);
    s.zoneToFightOver = static_cast<std::int32_t>(zone);
    s.zoneInfoToFightOver = found ? static_cast<std::int32_t>(found - zones.ZoneInfos().data()) : -1;
    s.difficulty = s.territoryUnderControlPercentage;
    if (!found || !CanPlayerStartAGangWarHere(zones, s.zoneInfoToFightOver)) {
        s.provocation = 0.0f;
        return;
    }
    const ZoneInfo& info = *found;
    // The strongest and second strongest gang but Grove; both keep their previous values when
    // Ballas has no members and no other gang is stronger.
    unsigned strongest = 0, second = 0;
    if (info.gangDensity[0] != 0) {
        s.gang2 = s.gang1;
        s.gang1 = 0;
        strongest = info.gangDensity[0];
    }
    for (std::int32_t g = 2; g < 10; ++g) {
        const unsigned density = info.gangDensity[static_cast<std::size_t>(g)];
        if (strongest < density) {
            s.gang2 = s.gang1;
            s.gang1 = g;
            second = strongest;
            strongest = density;
        } else if (second < density) {
            s.gang2 = g;
            second = density;
        }
    }
    // The enemies' density: every gang but Grove.
    std::int32_t sum = 0;
    for (std::size_t g = 0; g < info.gangDensity.size(); ++g) {
        sum += g == gang::kGrove ? 0 : info.gangDensity[g];
    }
    s.provocation = 0.0f;
    if (sum == 0 || (s.gang1 != gang::kBallas && s.gang1 != gang::kVagos) || s.state2 != gang::kNoAttack) {
        s.provocation = 0.0f;
        return;
    }
    Message(world, "GW_PROV");
    s.timeStarted = now;
    s.state = gang::kPreFirstWave;
    world.ClearTheStreets();
    s.warFerocity = sum / 15 > 2 ? 2 : sum / 15;
    if (world.GetStatValue(gang::kStatCityUnlocked) < 0.0f) {
        const float t = s.territoryUnderControlPercentage;
        if (t > 0.4f || std::isnan(t)) {
            if (t >= 0.5f) {
                s.warFerocity = 5;
            }
        } else {
            s.warFerocity = 0;
        }
    }
    if (s.trainingMission) {
        s.warFerocity = 0;
    }
    if (static_cast<std::int32_t>(strongest) > static_cast<std::int32_t>(second) / 3) {
        s.gang2 = s.gang1;
    }
    world.TellGangMembersTo(false);
    MarkZoneAttacked(zones);
}

// 0x446400.
void GangWars::DoStuffWhenPlayerVictorious(TheZones& zones, GangWarsWorld& world) {
    world.ReleasePedsInAttackWave(true, false);
    world.ReleaseCarsInAttackWave();
    world.CheerVictory(state_.zoneToFightOver);
    state_.state = gang::kNotInWar;
    Message(world, "GW_YRS");
    state_.provocation = 0.0f;
    world.TellGangMembersTo(true);
    world.IncrementStat(gang::kStatRespect, 45.0f);
    FillZonesWithGangColours(zones, false);
    const float next = state_.timeTillNextAttack - 240000.0f;
    state_.timeTillNextAttack = next > 30000.0f ? next : 30000.0f;
}

// 0x4464C0: an attack on a Grove zone that is under way (State2 not zero, the executable reads
// it through a protected indirection at 0x401473) is lost with three density per released ped.
void GangWars::EndGangWar(TheZones& zones, GangWarsWorld& world, CrtRandom& random, bool end) {
    state_.state = gang::kNotInWar;
    if (state_.state2 != gang::kNoAttack) {
        state_.state2 = gang::kNoAttack;
        state_.timeTillNextAttack = CalculateTimeTillNextAttack(random);
        const std::uint32_t released = world.ReleasePedsInAttackWave(true, false);
        MakeEnemyGainInfluenceInZone(zones, world, state_.gang1, static_cast<std::int32_t>(released * 3));
    }
    state_.provocation = 0.0f;
    FillZonesWithGangColours(zones, false);
    world.ReleasePedsInAttackWave(true, end);
    world.ReleaseCarsInAttackWave();
}

// 0x446570.
void GangWars::SetGangWarsActive(TheZones& zones, GangWarsWorld& world, CrtRandom& random, bool active) {
    if (active != state_.gangWarsActive) {
        FillZonesWithGangColours(zones, !active);
        state_.timeTillNextAttack = CalculateTimeTillNextAttack(random);
        if (!active) {
            EndGangWar(zones, world, random, false);
        }
    }
    state_.gangWarsActive = active;
}

// 0x443D50.
void GangWars::TellStreamingWhichGangsAreNeeded(const Vector3& player, std::uint32_t& gangs) const {
    if (state_.state2 == gang::kNoAttack) {
        return;
    }
    const float dx = player.x - state_.pointOfAttack.x, dy = player.y - state_.pointOfAttack.y;
    if (std::sqrt(dx * dx + dy * dy) < 150.0f) {
        gangs |= 1u << (static_cast<std::uint32_t>(state_.gang1) & 31u);
    }
}

// 0x446610, from CGame::Process.
void GangWars::Update(TheZones& zones, GangWarsWorld& world, CrtRandom& random, const GangWarsFrame& f) {
    auto& s = state_;
    if (world.IsPlayerOnAMission() && !s.isPlayerOnAMission && s.numSpecificZones == 0) {
        EndGangWar(zones, world, random, true);
    }
    s.isPlayerOnAMission = world.IsPlayerOnAMission();
    if (f.cutsceneProcessing) {
        return;
    }
    if (static_cast<std::uint8_t>(f.frameCounter) == 0x38) {
        UpdateTerritoryUnderControlPercentage(zones, world);
    }
    if (!s.gangWarsActive || world.IsCoopGameGoingOn()) {
        return;
    }
    const float provocation = s.provocation - f.timeStep * 0.0005f;
    s.provocation = (0.0f <= provocation || std::isnan(provocation)) ? provocation : 0.0f;
    const auto ferocity = [&](std::int32_t add) {
        const std::int32_t value = s.warFerocity + add;
        return value < 0 ? 0 : value;
    };
    const std::uint32_t now = f.timeInMilliseconds;
    switch (s.state) {
    case gang::kNotInWar:
        if (s.provocation > 2.1f) {
            StartOffensiveGangWar(zones, world, now);
        }
        break;
    case gang::kPreFirstWave:
    case gang::kPreSecondWave:
    case gang::kPreThirdWave: {
        const std::int32_t wave = (s.state - gang::kPreFirstWave) / 2;
        if (now > s.timeStarted + 10000u && world.CreateAttackWave(ferocity(wave), wave)) {
            s.state += 1;
            s.timeStarted = now;
        }
        break;
    }
    case gang::kFirstWave:
    case gang::kSecondWave:
        if (world.AttackWaveOvercome()) {
            world.ReleasePedsInAttackWave(false, false);
            world.ReleaseCarsInAttackWave();
            if (MakePlayerGainInfluenceInZone(zones, world, 0.3f)) {
                DoStuffWhenPlayerVictorious(zones, world);
            } else {
                Message(world, s.state == gang::kFirstWave ? "GW_CLR1" : "GW_CLR2");
                s.state += 1;
                s.timeStarted = now;
            }
        }
        break;
    case gang::kThirdWave:
        if (world.AttackWaveOvercome()) {
            MakePlayerGainInfluenceInZone(zones, world, 1.0f);
            DoStuffWhenPlayerVictorious(zones, world);
        }
        break;
    default:
        break;
    }

    bool clampAttack = s.state != gang::kNotInWar;
    if (s.state != gang::kNotInWar) {
        // 0x44691C: the player stays within 50 of the zone fought over, or in an interior.
        const Vector3 p = world.PlayerCoors();
        const Zone* z = s.zoneToFightOver < 0 ? nullptr : zones.GetNavigationZone(static_cast<unsigned>(s.zoneToFightOver));
        const bool inArea = z && float(z->minimum[0]) - 50.0f <= p.x && p.x <= float(z->maximum[0]) + 50.0f &&
                            float(z->minimum[1]) - 50.0f <= p.y && p.y <= float(z->maximum[1]) + 50.0f;
        if (f.currArea != 0 || inArea) {
            s.lastTimeInArea = now;
        } else {
            const std::uint32_t away = now - s.lastTimeInArea;
            const std::uint32_t awayBefore = f.previousTimeInMilliseconds - s.lastTimeInArea;
            if (away > 30000u) {
                s.state = gang::kNotInWar;
                s.provocation = 0.0f;
                world.ReleasePedsInAttackWave(true, false);
                world.ReleaseCarsInAttackWave();
                FillZonesWithGangColours(zones, false);
                world.AddMessage("GW_FLEE", "GW_WARN");
            } else if (away > 10000u && awayBefore <= 10000u) {
                Message(world, "GW_WARN");
            }
        }
        clampAttack = s.state != gang::kNotInWar;
    }
    if (!clampAttack) {
        clampAttack = world.IsPlayerOnAMission() || world.PlayerCoors().z > 950.0f;
    }
    if (clampAttack && !(s.timeTillNextAttack > 30000.0f)) {
        s.timeTillNextAttack = 30000.0f;
    }

    switch (s.state2) {
    case gang::kNoAttack:
        if (!world.IsPlayerOnAMission() && !s.trainingMission && !world.PlayerInHeliOrPlane()) {
            if (s.state == gang::kNotInWar) {
                const float step = UnsignedToFloat(StepMilliseconds(f.timeStep, 1000.0f));
                s.timeTillNextAttack = f.weatherRegion == 1 ? s.timeTillNextAttack - step
                                                            : s.timeTillNextAttack - step * 0.06f;
            }
            if (s.timeTillNextAttack < 0.0f) {
                StartDefensiveGangWar(zones, world, random);
            }
        }
        break;
    case gang::kWarNotified: {
        const Vector3 p = world.PlayerCoors();
        const float dx = p.x - s.pointOfAttack.x, dy = p.y - s.pointOfAttack.y;
        if (std::sqrt(dx * dx + dy * dy) < 70.0f) {
            if (world.CreateDefendingGroup()) {
                s.fightTimer = static_cast<std::int32_t>(static_cast<std::uint32_t>(s.fightTimer) + 30000u);
                s.state2 = gang::kPlayerCameToWar;
            }
        } else {
            s.fightTimer = static_cast<std::int32_t>(static_cast<std::uint32_t>(s.fightTimer) +
                                                     static_cast<std::uint32_t>(StepMilliseconds(f.timeStep, -1000.0f)));
            if (s.fightTimer < 0) {
                Message(world, "GW_NOSH");
                s.state2 = gang::kNoAttack;
                MakeEnemyGainInfluenceInZone(zones, world, s.gang1, 30);
                FillZonesWithGangColours(zones, false);
                s.timeTillNextAttack = CalculateTimeTillNextAttack(random);
                world.DecrementStat(gang::kStatRespect, 30.0f);
            }
        }
        break;
    }
    case gang::kPlayerCameToWar:
        if (world.AttackWaveOvercome()) {
            s.state2 = gang::kNoAttack;
            s.timeTillNextAttack = CalculateTimeTillNextAttack(random);
            Message(world, "GW_WON");
            StrengthenPlayerInfluenceInZone(zones, world, 10);
            FillZonesWithGangColours(zones, false);
            world.ReleasePedsInAttackWave(true, false);
        } else {
            s.fightTimer = static_cast<std::int32_t>(static_cast<std::uint32_t>(s.fightTimer) +
                                                     static_cast<std::uint32_t>(StepMilliseconds(f.timeStep, -1000.0f)));
            if (s.fightTimer < 0) {
                s.state2 = gang::kNoAttack;
                s.timeTillNextAttack = CalculateTimeTillNextAttack(random);
                Message(world, "GW_SLOW");
                const std::uint32_t released = world.ReleasePedsInAttackWave(true, false);
                MakeEnemyGainInfluenceInZone(zones, world, s.gang1, static_cast<std::int32_t>(released * 3));
                FillZonesWithGangColours(zones, false);
                world.DecrementStat(gang::kStatRespect, 30.0f);
            }
        }
        break;
    default:
        break;
    }

    if (s.radarBlip != 0) {
        if (s.state2 == gang::kNoAttack || s.state2 == gang::kPlayerCameToWar) {
            world.ClearBlip(s.radarBlip);
            s.radarBlip = 0;
        } else {
            // The blip blinks faster as the time to reach the attack runs out.
            unsigned period = 7;
            if (s.fightTimer > 120000) {
                period = 10;
            } else if (s.fightTimer > 60000) {
                period = 9;
            } else if (s.fightTimer > 30000) {
                period = 8;
            }
            world.ChangeBlipDisplay(s.radarBlip, ((now >> period) & 1u) != 0 ? 0 : 2);
        }
    }

    if (s.state2 != gang::kNoAttack) {
        const Vector3 p = world.PlayerCoors();
        const float dx = p.x - s.pointOfAttack.x, dy = p.y - s.pointOfAttack.y;
        if (std::sqrt(dx * dx + dy * dy) < 150.0f) {
            if (!s.playerIsCloseby) {
                world.StreamZoneModelsGangs(world.PlayerCoors());
                s.playerIsCloseby = true;
            }
        } else {
            s.playerIsCloseby = false;
        }
    }
}

std::vector<GangTerritory> GangWars::RadarGangAreas(const TheZones& zones, std::uint32_t timeMs,
                                                    bool showGangAreas) const {
    std::vector<GangTerritory> areas;
    if (!state_.gangWarsActive || !showGangAreas) {
        return areas;
    }
    for (const Zone& zone : zones.NavigationZones()) {
        if (zone.infoIndex == 0) {
            continue;
        }
        const ZoneInfo* info = zones.GetZoneInfo(static_cast<unsigned>(zone.infoIndex));
        if (!info || (info->flags & 0x60) == 0 || !CanPlayerStartAGangWarHere(zones, zone.infoIndex)) {
            continue;
        }
        GangTerritory area{float(zone.minimum[0]), float(zone.minimum[1]), float(zone.maximum[0]),
                           float(zone.maximum[1]), info->colour};
        if (info->RadarMode() == 2) {
            const float phase = static_cast<float>(timeMs & 0x3FFu) * 0.0061359233f;
            area.colour.alpha = static_cast<std::uint8_t>(
                Ftol((std::sin(phase) + 1.0f) * 0.5f * static_cast<float>(info->colour.alpha)));
        } else if (info->RadarMode() != 1) {
            continue;
        }
        areas.push_back(area);
    }
    return areas;
}

bool GangWarsAttackWaveOvercome(std::span<const GangWarsWavePed> peds, const Vector3& player) {
    std::int32_t living = 0, near = 0;
    for (const GangWarsWavePed& ped : peds) {
        if (ped.dying) {
            continue;
        }
        ++living;
        const float dx = ped.position.x - player.x, dy = ped.position.y - player.y;
        if (std::sqrt(dy * dy + dx * dx) < 45.0f) {
            ++near;
        }
    }
    return living <= 1 && near == 0;
}

// The switch at the start of CreateAttackWave (0x444810): model ids 0x150.. and weapon types.
GangWarsWaveWeapons GangWarsAttackWaveWeapons(std::int32_t warFerocity, bool trainingMission) {
    if (trainingMission) {
        if (warFerocity == 0) {
            return {0x150, 5, 0x150, 5, true};
        }
        if (warFerocity == 1) {
            return {0x15A, 0x16, 0x15A, 0x16, true};
        }
        return {0x174, 0x20, 0x174, 0x20, true};
    }
    switch (warFerocity) {
    case 0: return {0x150, 5, 0x15A, 0x16, true};
    case 1: return {0x15A, 0x16, 0x160, 0x1C, true};
    case 2: return {0x160, 0x1C, 0x161, 0x1D, true};
    case 3: return {0x161, 0x1D, 0x163, 0x1E, true};
    case 4: return {0x163, 0x1E, 0x163, 0x1E, true};
    case 5: return {0x15C, 0x18, 0x163, 0x1E, true};
    default: return {};
    }
}


// 0x5D5530 / 0x5D2620, field by field in the structure's order.
std::vector<std::uint8_t> GangWars::Save(std::int32_t numberOfZoneInfos, std::int32_t numberOfNavigationZones) const {
    const GangWarsState& s = state_;
    savebytes::Out out;
    out.Put(static_cast<std::uint32_t>(kSaveStructureSize));
    out.Put(static_cast<std::uint8_t>(s.gangWarsActive));
    out.Put(savePaddingActive_);
    out.Put(s.state);
    out.Put(s.timeStarted);
    const auto index = [](std::int32_t index, std::int32_t count) {
        return index >= 0 && index < count ? index : -1;
    };
    out.Put(index(s.zoneInfoToFightOver, numberOfZoneInfos));
    out.Put(index(s.zoneToFightOver, numberOfNavigationZones));
    out.Put(s.coorsOfPlayerAtStartOfWar);
    out.Put(s.gang1);
    out.Put(s.gang2);
    out.Put(s.warFerocity);
    out.Put(s.lastTimeInArea);
    out.Put(s.state2);
    out.Put(s.timeTillNextAttack);
    out.Put(s.pointOfAttack);
    out.Put(s.fightTimer);
    out.Put(s.radarBlip);
    out.Put(static_cast<std::uint8_t>(s.playerIsCloseby));
    out.Put(savePaddingCloseby_);
    out.Put(s.territoryUnderControlPercentage);
    out.Put(s.difficulty);
    return std::move(out.bytes);
}

// 0x5D3EB0 / 0x5D2740. The two bools are bytes in the exe; one other than 0 or 1 becomes true.
std::size_t GangWars::Load(const std::uint8_t* data, std::size_t size) {
    savebytes::In in{data, size};
    in.Skip(4);
    std::uint8_t raw[kSaveStructureSize];
    in.Raw(raw, sizeof raw);
    if (!in.ok) {
        return 0;
    }
    savebytes::In st{raw, sizeof raw};
    GangWarsState& s = state_;
    s.gangWarsActive = st.Get<std::uint8_t>() != 0;
    savePaddingActive_ = st.Get<std::array<std::uint8_t, 3>>();
    s.state = st.Get<std::int32_t>();
    s.timeStarted = st.Get<std::uint32_t>();
    s.zoneInfoToFightOver = st.Get<std::int32_t>();
    s.zoneToFightOver = st.Get<std::int32_t>();
    s.coorsOfPlayerAtStartOfWar = st.Get<Vector3>();
    s.gang1 = st.Get<std::int32_t>();
    s.gang2 = st.Get<std::int32_t>();
    s.warFerocity = st.Get<std::int32_t>();
    s.lastTimeInArea = st.Get<std::uint32_t>();
    s.state2 = st.Get<std::int32_t>();
    s.timeTillNextAttack = st.Get<float>();
    s.pointOfAttack = st.Get<Vector3>();
    s.fightTimer = st.Get<std::int32_t>();
    s.radarBlip = st.Get<std::int32_t>();
    s.playerIsCloseby = st.Get<std::uint8_t>() != 0;
    savePaddingCloseby_ = st.Get<std::array<std::uint8_t, 3>>();
    s.territoryUnderControlPercentage = st.Get<float>();
    s.difficulty = st.Get<float>();
    return in.at;
}

}
