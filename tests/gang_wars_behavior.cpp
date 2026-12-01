// CGangWars behaviour, and with a fixture of tools/prepare_gang_wars_oracle.py the frame-by-frame
// comparison with gta_sa.exe: every world call in order and the whole state after each call.
#include "GangWars.h"

#include <bit>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures{};
std::size_t line{};
void Check(bool ok, const std::string& text) {
    if (!ok && failures++ < 20) {
        std::cerr << "line " << line << ": " << text << '\n';
    }
}

std::uint32_t Bits(float v) { return std::bit_cast<std::uint32_t>(v); }
float Float(std::uint32_t v) { return std::bit_cast<float>(v); }

std::uint32_t Crc32(const std::vector<std::uint8_t>& bytes) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (const std::uint8_t b : bytes) {
        crc ^= b;
        for (int k = 0; k < 8; ++k) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

// The scripted world of the oracle: answers from the frame, effects into a log.
struct Frame {
    bool mission{}, coop{}, wave{}, defend{}, overcome{};
    std::int32_t vehicle{}, blip{};
    std::uint32_t released{};
    sa::Vector3 player{};
};

class LogWorld final : public sa::GangWarsWorld {
public:
    Frame frame;
    std::vector<std::string> log;
    std::map<std::uint16_t, float> stats;

    bool IsPlayerOnAMission() override { return frame.mission; }
    bool IsCoopGameGoingOn() override { return frame.coop; }
    sa::Vector3 PlayerCoors() override { return frame.player; }
    bool PlayerInHeliOrPlane() override { return frame.vehicle == 4 || frame.vehicle == 5; }
    bool CreateAttackWave(std::int32_t f, std::int32_t w) override {
        Add("wave " + std::to_string(f) + " " + std::to_string(w));
        return frame.wave;
    }
    bool CreateDefendingGroup() override { Add("defend"); return frame.defend; }
    bool AttackWaveOvercome() override { Add("overcome"); return frame.overcome; }
    std::uint32_t ReleasePedsInAttackWave(bool a, bool b) override {
        Add("release " + std::to_string(int(a)) + " " + std::to_string(int(b)));
        return frame.released;
    }
    void ReleaseCarsInAttackWave() override { Add("cars"); }
    void ClearTheStreets() override { Add("streets"); }
    void TellGangMembersTo(bool b) override { Add("tell " + std::to_string(int(b))); }
    void CheerVictory(std::int32_t zone) override { Add("cheer " + std::to_string(zone)); }
    void AddMessage(const char* text, const char* brief) override {
        Add(std::string("message ") + text);
        Add(std::string("brief ") + brief);
    }
    void SetHelpMessage(const char* text) override { Add(std::string("help ") + text); }
    void IncrementStat(std::uint16_t s, float v) override { Add("inc " + std::to_string(s) + " " + std::to_string(Bits(v))); }
    void DecrementStat(std::uint16_t s, float v) override { Add("dec " + std::to_string(s) + " " + std::to_string(Bits(v))); }
    // CStats::SetStatValue (0x55A070): the integer stats keep ftol(value) as a short.
    void SetStatValue(std::uint16_t s, float v) override {
        stats[s] = s < 0x52 ? v : static_cast<float>(static_cast<std::int16_t>(static_cast<std::int32_t>(v)));
    }
    float GetStatValue(std::uint16_t s) override { return stats[s]; }
    std::int32_t SetCoordBlip(const sa::Vector3& p, std::uint32_t c) override {
        Add("blip " + std::to_string(Bits(p.x)) + " " + std::to_string(Bits(p.y)) + " " + std::to_string(Bits(p.z)) + " " +
            std::to_string(c));
        return frame.blip;
    }
    void SetBlipSprite(std::int32_t b, std::int32_t s) override { Add("sprite " + std::to_string(b) + " " + std::to_string(s)); }
    void ChangeBlipDisplay(std::int32_t b, std::int32_t d) override {
        Add("display " + std::to_string(b) + " " + std::to_string(d));
    }
    void ClearBlip(std::int32_t b) override { Add("clear " + std::to_string(b)); }
    void StreamZoneModelsGangs(const sa::Vector3&) override { Add("stream"); }

private:
    void Add(std::string text) { log.push_back(std::move(text)); }
};

std::vector<std::uint32_t> Snapshot(const sa::GangWars& wars, const sa::TheZones& zones, LogWorld& world,
                                    const sa::CrtRandom& random) {
    const auto& s = wars.State();
    std::vector<std::uint32_t> v{std::uint32_t(s.state), std::uint32_t(s.state2), Bits(s.provocation), s.timeStarted,
                                 s.lastTimeInArea, Bits(s.timeTillNextAttack), std::uint32_t(s.fightTimer),
                                 std::uint32_t(s.warFerocity), std::uint32_t(s.gang1), std::uint32_t(s.gang2),
                                 Bits(s.difficulty), Bits(s.territoryUnderControlPercentage),
                                 std::uint32_t(s.zoneToFightOver), std::uint32_t(s.zoneInfoToFightOver),
                                 s.gangWarsActive, s.trainingMission, s.playerIsCloseby, s.canTriggerGangWarWhenOnAMission,
                                 std::uint32_t(s.numSpecificZones)};
    for (const auto z : s.specificZones) v.push_back(std::uint32_t(z));
    v.push_back(std::uint32_t(s.radarBlip));
    v.push_back(s.isPlayerOnAMission);
    for (const sa::Vector3& p : {s.coorsOfPlayerAtStartOfWar, s.pointOfAttack}) {
        v.push_back(Bits(p.x));
        v.push_back(Bits(p.y));
        v.push_back(Bits(p.z));
    }
    for (const auto r : s.gangRatings) v.push_back(std::uint32_t(r));
    for (const auto r : s.gangRatingStrength) v.push_back(std::uint32_t(r));
    v.push_back(std::uint32_t(s.zoneInfoForTraining));
    v.push_back(std::uint32_t(static_cast<std::int32_t>(world.stats[0xEC])));
    v.push_back(std::uint32_t(static_cast<std::int32_t>(world.stats[0xED])));
    v.push_back(random.State());
    std::vector<std::uint8_t> bytes;
    for (const sa::ZoneInfo& info : zones.ZoneInfos()) {
        bytes.insert(bytes.end(), info.gangDensity.begin(), info.gangDensity.end());
        bytes.insert(bytes.end(), {info.dealerDensity, info.colour.red, info.colour.green, info.colour.blue,
                                   info.colour.alpha, info.flags, info.raceFlags});
    }
    v.push_back(Crc32(bytes));
    return v;
}

std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

void Compare(const std::filesystem::path& fixture, const std::filesystem::path& data) {
    sa::TheZones zones;
    zones.Init();
    Check(zones.LoadZonesFromIpl(Read(data / "map.zon")) && zones.LoadZonesFromIpl(Read(data / "info.zon")), "zones load");
    zones.InitZonesPopulationSettings();
    sa::GangWars wars;
    LogWorld world;
    sa::CrtRandom random;
    std::ifstream input(fixture);
    Check(input.good(), "fixture opens");
    std::string text;
    std::size_t logged = 0, frames = 0;
    while (std::getline(input, text)) {
        ++line;
        std::istringstream in(text);
        std::string tag;
        in >> tag;
        auto next = [&] {
            std::int64_t value = 0;
            in >> value;
            return value;
        };
        auto u32 = [&] { return static_cast<std::uint32_t>(next()); };
        if (tag == "W") {
            auto* info = zones.GetZoneInfo(u32());
            for (auto& d : info->gangDensity) d = static_cast<std::uint8_t>(next());
            continue;
        }
        if (tag == "L") {
            std::string expected = text.substr(2);
            Check(logged < world.log.size() && world.log[logged] == expected,
                  "call " + expected + " got " + (logged < world.log.size() ? world.log[logged] : std::string("nothing")));
            ++logged;
            continue;
        }
        if (tag == "S") {
            Check(logged == world.log.size(), "calls " + std::to_string(world.log.size()) + " expected " + std::to_string(logged));
            world.log.clear();
            logged = 0;
            const auto actual = Snapshot(wars, zones, world, random);
            for (std::size_t i = 0; i < actual.size(); ++i) {
                const std::uint32_t expected = u32();
                Check(actual[i] == expected, "state field " + std::to_string(i) + ": " + std::to_string(actual[i]) +
                                                 " expected " + std::to_string(expected));
            }
            continue;
        }
        world.log.clear();
        logged = 0;
        if (tag == "R") {
            next();
            wars.InitAtStartOfGame();
            auto& s = wars.State();
            s.trainingMission = false;
            s.canTriggerGangWarWhenOnAMission = next() != 0;
            s.zoneInfoForTraining = static_cast<std::int32_t>(next());
            world.stats[0xB5] = static_cast<float>(next());
            world.stats[0xEC] = 0.0f;
            world.stats[0xED] = static_cast<float>(next());
            world.frame = {};
        } else if (tag == "A") {
            const bool active = next() != 0;
            random.Seed(u32());
            wars.SetGangWarsActive(zones, world, random, active);
        } else if (tag == "K") {
            const auto ped = static_cast<std::int32_t>(next());
            const bool mission = next() != 0;
            random.Seed(u32());
            wars.AddKillToProvocation(zones, ped, mission);
        } else if (tag == "Z") {
            wars.SetSpecificZoneToTriggerGangWar(zones, static_cast<std::int32_t>(next()));
        } else if (tag == "C") {
            wars.ClearSpecificZonesToTriggerGangWar(zones);
        } else if (tag == "E") {
            random.Seed(u32());
            wars.EndGangWar(zones, world, random, true);
        } else if (tag == "P") {
            wars.State().provocation = Float(u32());
        } else if (tag == "T") {
            wars.State().trainingMission = next() != 0;
        } else if (tag == "U") {
            Frame f;
            f.player = {Float(u32()), Float(u32()), Float(u32())};
            sa::GangWarsFrame g;
            g.timeInMilliseconds = u32();
            g.previousTimeInMilliseconds = u32();
            g.timeStep = Float(u32());
            g.frameCounter = u32();
            g.cutsceneProcessing = next() != 0;
            g.currArea = static_cast<std::int32_t>(next());
            g.weatherRegion = static_cast<std::int16_t>(next());
            f.mission = next() != 0;
            f.coop = next() != 0;
            f.vehicle = static_cast<std::int32_t>(next());
            f.wave = next() != 0;
            f.defend = next() != 0;
            f.overcome = next() != 0;
            f.released = u32();
            f.blip = static_cast<std::int32_t>(next());
            world.frame = f;
            random.Seed(u32());
            wars.Update(zones, world, random, g);
            ++frames;
        } else {
            Check(false, "unknown tag " + tag);
        }
    }
    std::cout << "gang wars: " << frames << " executable frames compared\n";
    Check(frames > 1000, "fixture has frames");
}

// Behaviour without the executable.
void Behaviour() {
    sa::ZoneInfo info;
    info.gangDensity[sa::gang::kGrove] = 10;
    info.gangDensity[sa::gang::kBallas] = 6;
    info.gangDensity[sa::gang::kVagos] = 4;
    Check(sa::GangWars::DoesPlayerControlThisZone(info), "a tie is Grove's");
    info.gangDensity[sa::gang::kVagos] = 5;
    Check(!sa::GangWars::DoesPlayerControlThisZone(info), "more enemies take the zone");
    info.gangDensity = {};
    Check(!sa::GangWars::DoesPlayerControlThisZone(info), "an empty zone is nobody's");

    sa::CrtRandom random(7);
    for (int i = 0; i < 2000; ++i) {
        const float t = sa::GangWars::CalculateTimeTillNextAttack(random);
        Check(t >= 648000.0f && t <= 1620000.0f && t == std::floor(t), "next attack in 10.8 to 27 minutes");
    }

    const sa::Vector3 player{0, 0, 0};
    const std::vector<sa::GangWarsWavePed> one{{{100, 0, 0}, false}, {{1, 0, 0}, true}};
    Check(sa::GangWarsAttackWaveOvercome(one, player), "one far survivor and a dying ped: overcome");
    const std::vector<sa::GangWarsWavePed> near{{{44.9f, 0, 0}, false}};
    Check(!sa::GangWarsAttackWaveOvercome(near, player), "a survivor within 45 keeps the wave");
    const std::vector<sa::GangWarsWavePed> two{{{100, 0, 0}, false}, {{0, 100, 0}, false}};
    Check(!sa::GangWarsAttackWaveOvercome(two, player), "two survivors keep the wave");

    Check(sa::GangWarsAttackWaveWeapons(5, false).firstWeapon == 0x18 && !sa::GangWarsAttackWaveWeapons(6, false).valid &&
              sa::GangWarsAttackWaveWeapons(2, true).secondWeapon == 0x20,
          "wave weapon tables");
    Check(sa::GangBlipColour(sa::gang::kGrove) == 0x46C800FFu, "Grove's blip colour");

    // A zone fought over: the player takes 30% of every enemy gang, below 4 is nothing.
    sa::TheZones zones;
    zones.Init();
    Check(zones.LoadZonesFromIpl("zone\nGAN1, 0, 2400, -1800, -100, 2600, -1600, 100, 1, GAN\n"
                                 "IWD1, 0, 2000, -1800, -100, 2390, -1600, 100, 1, IWD\nend\n"),
          "synthetic zones");
    zones.InitZonesPopulationSettings();
    struct NullWorld final : sa::GangWarsWorld {
        int taken = 0, lost = 0;
        bool IsPlayerOnAMission() override { return false; }
        bool IsCoopGameGoingOn() override { return false; }
        sa::Vector3 PlayerCoors() override { return {2200, -1700, 10}; }
        bool PlayerInHeliOrPlane() override { return false; }
        bool CreateAttackWave(std::int32_t, std::int32_t) override { return true; }
        bool CreateDefendingGroup() override { return true; }
        bool AttackWaveOvercome() override { return true; }
        std::uint32_t ReleasePedsInAttackWave(bool, bool) override { return 0; }
        void ReleaseCarsInAttackWave() override {}
        void ClearTheStreets() override {}
        void TellGangMembersTo(bool) override {}
        void CheerVictory(std::int32_t) override {}
        void AddMessage(const char*, const char*) override {}
        void SetHelpMessage(const char*) override {}
        void IncrementStat(std::uint16_t s, float) override { (s == sa::gang::kStatTerritoriesTaken ? taken : lost)++; }
        void DecrementStat(std::uint16_t, float) override {}
        void SetStatValue(std::uint16_t, float) override {}
        float GetStatValue(std::uint16_t) override { return 0.0f; }
        std::int32_t SetCoordBlip(const sa::Vector3&, std::uint32_t) override { return 1; }
        void SetBlipSprite(std::int32_t, std::int32_t) override {}
        void ChangeBlipDisplay(std::int32_t, std::int32_t) override {}
        void ClearBlip(std::int32_t) override {}
        void StreamZoneModelsGangs(const sa::Vector3&) override {}
    } world;
    Check(zones.SetZoneGangStrength("IWD1", sa::gang::kBallas, 20) && zones.SetZoneGangStrength("IWD1", sa::gang::kGrove, 5) &&
              zones.SetZoneGangStrength("IWD1", sa::gang::kVagos, 5),
          "densities set");
    sa::GangWars wars;
    wars.InitAtStartOfGame();
    for (int i = 0; i < 3; ++i) wars.AddKillToProvocation(zones, 7, false);
    Check(wars.State().provocation == 3.0f, "three Ballas kills provoke");
    wars.StartOffensiveGangWar(zones, world, 1000);
    const auto& s = wars.State();
    Check(s.state == sa::gang::kPreFirstWave && s.gang1 == sa::gang::kBallas && s.provocation == 0.0f, "the war starts");
    const sa::ZoneInfo* fought = zones.GetZoneInfo(static_cast<unsigned>(s.zoneInfoToFightOver));
    Check(fought && fought->RadarMode() == 2 && fought->colour.red == 255 && fought->colour.alpha == 160,
          "the zone fought over flashes red");
    Check(!wars.MakePlayerGainInfluenceInZone(zones, world, 0.3f) && fought->gangDensity[sa::gang::kBallas] == 14 &&
              fought->gangDensity[sa::gang::kVagos] == 0 && fought->gangDensity[sa::gang::kGrove] == 16 && world.taken == 1,
          "a wave takes 30% and here the zone");
    Check(wars.MakePlayerGainInfluenceInZone(zones, world, 1.0f) && fought->gangDensity[sa::gang::kGrove] == 30 &&
              world.taken == 1,
          "the third wave takes the rest");
    wars.MakeEnemyGainInfluenceInZone(zones, world, sa::gang::kVagos, 31);
    Check(world.lost == 1 && fought->gangDensity[sa::gang::kVagos] == 31, "an enemy gain loses it again");
    wars.StrengthenPlayerInfluenceInZone(zones, world, 30);
    Check(fought->gangDensity[sa::gang::kGrove] == 55 && world.taken == 2, "defending grows Grove up to 55");
    Check(wars.DontCreateCivilians(), "no civilians during the war");
}

}

int main(int argc, char** argv) {
    Behaviour();
    if (argc >= 3) {
        Compare(argv[1], argv[2]);
    }
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "gang wars: ok\n";
    return 0;
}
