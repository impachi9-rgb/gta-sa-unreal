#include "SaveGame.h"
#include "Stats.h"
#include <bit>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

namespace {
float F(const std::string &x) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(x, nullptr, 16)));
}
std::string H(std::uint32_t x) {
    char s[9];
    std::snprintf(s, sizeof(s), "%08x", x);
    return s;
}
std::string Hex(std::span<const std::uint8_t> bytes) {
    std::string s;
    for (auto x : bytes) {
        s.push_back("0123456789abcdef"[x >> 4]);
        s.push_back("0123456789abcdef"[x & 15]);
    }
    return s;
}
std::vector<std::uint8_t> Bytes(const std::string &hex) {
    std::vector<std::uint8_t> v;
    for (std::size_t i = 0; i < hex.size(); i += 2)
        v.push_back(static_cast<std::uint8_t>(std::stoul(hex.substr(i, 2), nullptr, 16)));
    return v;
}
std::string Text(const std::string &hex) {
    auto v = Bytes(hex);
    return {v.begin(), v.end()};
}
std::string Snapshot(const sa::Stats &s) {
    std::vector<std::uint8_t> b;
    const auto byte = [&](auto v) { b.push_back(static_cast<std::uint8_t>(v)); };
    const auto word = [&](std::uint32_t v) {
        for (int i = 0; i < 4; ++i)
            byte(v >> (8 * i));
    };
    const auto real = [&](float v) { word(std::bit_cast<std::uint32_t>(v)); };
    for (auto x : s.floats)
        real(x);
    for (auto x : s.ints)
        word(static_cast<std::uint32_t>(x));
    for (auto x : s.pedsKilled)
        word(static_cast<std::uint32_t>(x));
    for (auto x : s.lastMission)
        byte(x);
    for (auto x : s.favoriteRadio)
        word(static_cast<std::uint32_t>(x));
    for (auto x : s.missionsAttempted)
        word(static_cast<std::uint32_t>(x));
    for (auto x : s.counters)
        word(x);
    for (const auto &m : s.messages) {
        byte(m.id);
        byte(m.id >> 8);
        byte(m.displayed);
        byte(m.condition);
        real(m.value);
        for (auto x : m.key)
            byte(x);
    }
    for (auto x : s.reactions)
        real(x);
    word(s.messageCount);
    byte(s.messageDisplayed);
    byte(s.fatMessageState);
    real(s.player.health);
    byte(s.player.hunger);
    byte(static_cast<std::uint16_t>(s.player.hunger) >> 8);
    byte(s.player.maxHealth);
    real(s.previousRespect);
    real(s.displayedRespect);
    return Hex(b);
}
// Headless edge cases of CPlayerInfo::WorkOutEnergyFromHunger (0x56E610), without the executable.
int HungerBehavior() {
    int failures = 0;
    const auto expect = [&](bool ok, const char *what) {
        if (!ok) {
            ++failures;
            std::cerr << "hunger: " << what << '\n';
        }
    };
    sa::Stats s;
    s.Init();
    std::vector<std::string> texts;
    int bars = 0;
    s.report = [&](const sa::StatsMessageEvent &e) {
        if (!e.textKey.empty())
            texts.push_back(e.textKey + (e.quickMessage && e.addToBrief ? "+" : "-"));
        else
            ++bars;
    };
    sa::HungerInputs in;
    in.clockHours = 10;
    // The first call only remembers the hour; the same hour never counts.
    s.WorkOutEnergyFromHunger(in);
    s.WorkOutEnergyFromHunger(in);
    expect(s.player.hunger == 0, "first call counts an hour");
    // 48 hours are free; the 49th rumbles and shows NOTEAT once, with quick and brief flags.
    for (int h = 1; h <= 48; ++h) {
        in.clockHours = static_cast<std::uint8_t>((10 + h) % 24);
        expect(!s.WorkOutEnergyFromHunger(in).rumble, "rumble within 48 hours");
    }
    expect(s.player.hunger == 48, "48 hours counted");
    s.SetStatValue(sa::stat::Fat, 30.f);
    s.SetStatValue(sa::stat::Muscle, 30.f);
    in.clockHours = static_cast<std::uint8_t>((in.clockHours + 1) % 24);
    expect(s.WorkOutEnergyFromHunger(in).rumble, "49th hour rumbles");
    expect(texts.size() == 1 && texts[0] == "NOTEAT+", "NOTEAT with quick/brief");
    expect(s.GetStatValue(sa::stat::Fat) == 30.f, "the message hour keeps fat");
    // Same hour again: no rumble, nothing changes.
    expect(!s.WorkOutEnergyFromHunger(in).rumble, "same hour rumbles");
    // Next hour (50): fat -25 and lastHungry = 50 + 24; muscle untouched while hours <= 74.
    in.clockHours = static_cast<std::uint8_t>((in.clockHours + 1) % 24);
    s.WorkOutEnergyFromHunger(in);
    expect(s.GetStatValue(sa::stat::Fat) == 5.f && s.GetStatValue(sa::stat::Muscle) == 30.f, "fat first");
    expect(s.hungerState.lastHungry == 74, "lastHungry = hours + 24");
    // Hour 51: fat 5 -> 0 (DecrementStat clamps at zero), muscle still protected.
    in.clockHours = static_cast<std::uint8_t>((in.clockHours + 1) % 24);
    s.WorkOutEnergyFromHunger(in);
    expect(s.GetStatValue(sa::stat::Fat) == 0.f && s.GetStatValue(sa::stat::Muscle) == 30.f, "fat again");
    // Hours 52..74: no fat; muscle protected -> health -2 each hour.
    const float health = s.player.health;
    for (int h = 52; h <= 74; ++h) {
        in.clockHours = static_cast<std::uint8_t>((in.clockHours + 1) % 24);
        s.WorkOutEnergyFromHunger(in);
    }
    expect(s.player.hunger == 74 && s.player.health == health - 46.f, "health -2 an hour");
    // Hour 75 > lastHungry: muscle -25.
    in.clockHours = static_cast<std::uint8_t>((in.clockHours + 1) % 24);
    s.WorkOutEnergyFromHunger(in);
    expect(s.GetStatValue(sa::stat::Muscle) == 5.f, "muscle after the grace");
    // Blockers keep the hour unseen: the next free call counts it.
    in.controlsDisabled = true;
    in.clockHours = static_cast<std::uint8_t>((in.clockHours + 1) % 24);
    s.WorkOutEnergyFromHunger(in);
    expect(s.player.hunger == 75, "blocked call counted");
    in.controlsDisabled = false;
    s.WorkOutEnergyFromHunger(in);
    expect(s.player.hunger == 76, "the hour seen after the blocker");
    // The cheat stops everything; eating (calories) clears the hours.
    in.neverHungry = true;
    in.clockHours = static_cast<std::uint8_t>((in.clockHours + 1) % 24);
    s.WorkOutEnergyFromHunger(in);
    expect(s.player.hunger == 76, "cheat counts");
    s.player.health = 50.f;
    s.IncrementStat(245, 100.f);
    expect(s.player.hunger == 0, "eating clears the hours");
    expect(bars > 0, "stat bars of the losses");
    std::cout << "hunger behaviour: " << failures << " failures\n";
    return failures ? 1 : 0;
}
} // namespace
int main(int argc, char **argv) {
    if (argc == 2 && std::string(argv[1]) == "--hunger")
        return HungerBehavior();
    if (argc == 4 && std::string(argv[1]) == "--extract-save") {
        std::ifstream input(argv[2], std::ios::binary);
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(input)), {});
        sa::save::SaveGame game;
        sa::Stats stats;
        std::string error;
        if (!sa::save::CheckDataNotCorrupt(bytes) || !game.Parse(bytes, &error) || !game.LoadStats(stats)) {
            std::cerr << "save: " << error << '\n';
            return 1;
        }
        const auto original = game.blocks[sa::save::kStats];
        game.SaveStats(stats);
        sa::save::SaveGame reread;
        if (!reread.Parse(game.Write(), &error) || !reread.LoadStats(stats))
            return 1;
        std::ofstream output(argv[3], std::ios::binary);
        output.write(reinterpret_cast<const char *>(original.data()), original.size());
        for (unsigned id = 69; id <= 79; ++id)
            std::cout << id << '=' << stats.GetStatValue(static_cast<std::uint16_t>(id)) << ' ';
        std::cout << "; native save block " << original.size() << " bytes; complete game round trip passed\n";
        return output ? 0 : 1;
    }
    if (argc != 2)
        return 2;
    std::ifstream file(argv[1]);
    if (!file)
        return 2;
    sa::Stats stats;
    sa::StatsVehicle vehicle;
    std::string ar, disp, operation, expectedSave;
    std::vector<std::uint8_t> saved;
    std::vector<std::string> events;
    int line = 0, failures = 0, operations = 0;
    std::uint32_t result = 0;
    bool complete = false, hungerOp = false;
    stats.report = [&](const sa::StatsMessageEvent &e) {
        if (!e.textKey.empty())
            events.push_back("text:" + e.textKey +
                             (hungerOp ? ":" + std::to_string(e.quickMessage) + ":0:" + std::to_string(e.addToBrief)
                                       : std::string()));
        else
            events.push_back("bar:" + std::to_string(e.increase) + ":" + std::to_string(e.id) + ":" +
                             H(std::bit_cast<std::uint32_t>(e.difference)) + ":" +
                             H(std::bit_cast<std::uint32_t>(e.maximum)));
    };
    const auto check = [&](const std::string &mine, const std::string &expected) {
        if (mine == expected)
            return;
        if (failures++ >= 18)
            return;
        std::size_t at = 0;
        while (at < mine.size() && at < expected.size() && mine[at] == expected[at])
            ++at;
        std::cerr << "line " << line << " " << operation << " mismatch at " << at << "\nport "
                  << mine.substr(at, 100) << "\nexe  " << expected.substr(at, 100) << '\n';
    };
    for (std::string text; std::getline(file, text);) {
        ++line;
        std::istringstream words(text);
        std::vector<std::string> w;
        for (std::string x; words >> x;)
            w.push_back(x);
        if (w.empty())
            continue;
        if (w[0] == "ar")
            ar = Text(w[1]);
        else if (w[0] == "disp")
            disp = Text(w[1]);
        else if (w[0] == "saved")
            expectedSave = w[1];
        else if (w[0] == "op") {
            operation = text;
            ++operations;
            events.clear();
            result = 0;
            const auto name = w[1];
            const auto number = [&](std::size_t i) { return static_cast<std::uint32_t>(std::stoul(w[i])); };
            const auto id = [&]() { return static_cast<std::uint16_t>(number(2)); };
            if (name == "init") {
                stats.Init();
                stats.LoadActionReactionStats(ar);
                stats.LoadStatUpdateConditions(disp);
            } else if (name == "get")
                result = std::bit_cast<std::uint32_t>(stats.GetStatValue(id()));
            else if (name == "set")
                stats.SetStatValue(id(), F(w[3]));
            else if (name == "inc")
                stats.IncrementStat(id(), F(w[3]));
            else if (name == "dec")
                stats.DecrementStat(id(), F(w[3]));
            else if (name == "modify")
                stats.ModifyStat(id(), F(w[3]));
            else if (name == "env") {
                stats.controlsDisabled = w[2] == "1";
                stats.wideScreen = w[3] == "1";
                stats.replay = w[4] == "1";
                stats.helpDisplayed = w[5] == "1";
                stats.menuInUse = w[6] == "1";
                stats.showUpdates = w[7] == "1";
                stats.twoPlayer = w[8] == "1";
            } else if (name == "player") {
                stats.player.money = std::stoi(w[2]);
                stats.player.cheated = w[3] == "1";
                stats.player.health = F(w[4]);
                stats.player.maxHealth = static_cast<std::uint8_t>(number(5));
                stats.player.hunger = static_cast<std::int16_t>(number(6));
            } else if (name == "respect")
                stats.UpdateRespectStat(w[2] == "1", w[3] == "1", F(w[4]),
                                        static_cast<std::int32_t>(number(5)));
            else if (name == "sex")
                stats.UpdateSexAppealStat(w[2] == "1", 0.f);
            else if (name == "percentage")
                result = std::bit_cast<std::uint32_t>(stats.GetPercentageProgress());
            else if (name == "message") {
                stats.messageCount = 1;
                auto &m = stats.messages[0];
                m.id = id();
                m.displayed = false;
                m.condition = static_cast<std::uint8_t>(number(3));
                m.value = F(w[4]);
                m.key = {'O', 'R', 'A', 'T', 'E', 'S', 'T', 0};
            } else if (name == "clock")
                stats.timeStep = F(w[2]);
            else if (name == "counter")
                stats.counters[number(2)] = number(3);
            else if (name == "check")
                stats.CheckForStatsMessage();
            else if (name == "display")
                stats.DisplayScriptStatUpdateMessage(w[2] == "1", static_cast<std::uint16_t>(number(3)),
                                                     F(w[4]));
            else if (name == "run")
                stats.UpdateStatsWhenRunning();
            else if (name == "sprint")
                stats.UpdateStatsWhenSprinting();
            else if (name == "swim")
                stats.UpdateStatsWhenSwimming(w[2] == "1", w[3] == "1");
            else if (name == "weapon")
                stats.UpdateStatsWhenWeaponHit(static_cast<std::int32_t>(number(2)));
            else if (name == "fat")
                stats.UpdateFatAndMuscleStats(number(2));
            else if (name == "fight")
                stats.UpdateStatsWhenFighting();
            else if (name == "respawn")
                stats.UpdateStatsOnRespawn();
            else if (name == "health")
                stats.UpdateStatsAddToHealth(number(2));
            else if (name == "modifier")
                result = std::bit_cast<std::uint32_t>(stats.GetFatAndMuscleModifier(number(2)));
            else if (name == "rating")
                result = static_cast<std::uint32_t>(stats.FindCriminalRatingNumber());
            else if (name == "group")
                result = static_cast<std::uint32_t>(stats.FindMaxNumberOfGroupMembers());
            else if (name == "mins")
                result =
                    static_cast<std::uint32_t>(stats.ConvertToMins(std::bit_cast<std::int32_t>(number(2))));
            else if (name == "secs")
                result =
                    static_cast<std::uint32_t>(stats.ConvertToSecs(std::bit_cast<std::int32_t>(number(2))));
            else if (name == "vehicle") {
                vehicle.velocity = {F(w[2]), F(w[3]), F(w[4])};
                vehicle.gasPedal = F(w[5]);
                vehicle.upZ = F(w[6]);
                vehicle.vehicleType = static_cast<std::int32_t>(number(7));
                vehicle.wheelsOnGround = static_cast<std::uint8_t>(number(8));
                vehicle.onGround = w[9] == "1";
            } else if (name == "drive")
                stats.UpdateStatsWhenDriving(vehicle);
            else if (name == "fly")
                stats.UpdateStatsWhenFlying(vehicle);
            else if (name == "bike")
                stats.UpdateStatsWhenOnMotorBike(vehicle);
            else if (name == "cycle")
                stats.UpdateStatsWhenCycling(w[2] == "1", vehicle);
            else if (name == "hunger") {
                sa::HungerInputs in;
                in.neverHungry = w[2] == "1";
                in.controlsDisabled = w[3] == "1";
                in.menuInUse = w[4] == "1";
                in.wideScreen = w[5] == "1";
                in.cutsceneRunning = w[6] == "1";
                in.coopGame = w[7] == "1";
                in.remoteVehicle = w[8] == "1";
                in.pedExists = w[9] == "1";
                in.attached = w[10] == "1";
                in.clockHours = static_cast<std::uint8_t>(number(11));
                hungerOp = true;
                const sa::HungerResult r = stats.WorkOutEnergyFromHunger(in);
                hungerOp = false;
                // The events' order: Say and StartShake come before the help text or the stat bars.
                if (r.rumble)
                    events.insert(events.begin(), {"say:337", "shake:400:110:0"});
            } else if (name == "save") {
                saved = stats.Save();
                check(Hex(saved), expectedSave);
            } else if (name == "external")
                saved = Bytes(w[2]);
            else if (name == "load") {
                if (!stats.Load(saved))
                    check("loaded", "failed");
            } else
                check("known operation", name);
        } else if (w[0] == "state")
            check(Snapshot(stats), w[1]);
        else if (w[0] == "result")
            check(H(result), w[1]);
        else if (w[0] == "events") {
            std::string s;
            for (const auto &e : events)
                s += (s.empty() ? "" : "|") + e;
            check(s.empty() ? "-" : s, w[1]);
        } else if (w[0] == "hunger") {
            const auto &h = stats.hungerState;
            check(std::to_string(h.initialised) + " " + std::to_string(h.lastHour) + " " +
                      std::to_string(h.lastHungry) + " " + std::to_string(h.messageShown),
                  w[1] + " " + w[2] + " " + w[3] + " " + w[4]);
        } else if (w[0] == "complete")
            complete = std::stoi(w[1]) == operations;
        else
            check("known tag", w[0]);
    }
    if (!complete)
        ++failures;
    std::cout << operations << " stats operations, " << failures << " differences\n";
    return failures ? 1 : 0;
}
