// Behaviour of the CPickups / CPickup port (Pickups) from the gta_sa.exe 1.0 US disassembly.
// With weapon.dat and a fixture from tools/prepare_pickups_oracle.py the test replays every
// scene (GenerateNewOne, CPickup::Update, CPickups::Update, the removal and query calls,
// CreateSomeMoney) and compares the return values, the calls to other systems, the statics,
// the player and every pickup of the pool with the executable's.
#include "AnimManager.h"
#include "Pickups.h"

#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

std::string ReadFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

float Bits(const std::string& hex) { return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16))); }

std::vector<std::string> Split(const std::string& text, char by) {
    std::vector<std::string> parts;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, by)) { parts.push_back(part); }
    return parts;
}

std::string Hex8(float value) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(value));
    return text;
}

std::string Hex(std::uint32_t value) {
    char text[16];
    std::snprintf(text, sizeof text, "%x", value);
    return text;
}

sa::Vector3 Vec(const std::string& text) {
    const auto f = Split(text, ',');
    return {Bits(f[0]), Bits(f[1]), Bits(f[2])};
}

std::string Join(const std::vector<std::string>& parts, const char* by) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) { out += (i ? by : "") + parts[i]; }
    return out;
}

// One pool entry in the fixture's form (prepare_pickups_oracle.py, PickupOracle.entry).
std::string Entry(const sa::Pickups& pool, int index) {
    const sa::Pickup& p = pool.pickups[index];
    const sa::PickupObject& o = pool.objects[index];
    std::string out = Hex8(p.revenueValue) + "," + std::to_string(p.ammo) + "," + std::to_string(p.regenerationTime) +
                      "," + std::to_string(p.pos[0]) + "," + std::to_string(p.pos[1]) + "," + std::to_string(p.pos[2]) +
                      "," + std::to_string(p.moneyPerDay) + "," + std::to_string(p.model) + "," +
                      std::to_string(p.referenceIndex) + "," + std::to_string(p.type) + "," + std::to_string(p.flags) +
                      "," + (o.present ? "1" : "0");
    if (o.present) {
        out += "," + std::to_string(o.model) + "," + std::to_string(o.objectFlags & 0x200000Fu) + "," +
               std::to_string(o.bonusValue) + "," + std::to_string(o.costValue) + "," + Hex8(o.position.x) + "," +
               Hex8(o.position.y) + "," + Hex8(o.position.z) + "," + Hex8(o.moveSpeed.x) + "," + Hex8(o.moveSpeed.y) +
               "," + Hex8(o.moveSpeed.z) + "," + (o.underwater ? "1" : "0") + "," + (o.scorched ? "1" : "0");
    }
    return out;
}

void SetEntry(sa::Pickups& pool, int index, const std::string& text) {
    const auto f = Split(text, ',');
    sa::Pickup& p = pool.pickups[index];
    p.revenueValue = Bits(f[0]);
    p.ammo = static_cast<std::uint32_t>(std::stoul(f[1]));
    p.regenerationTime = static_cast<std::uint32_t>(std::stoul(f[2]));
    for (int i = 0; i < 3; ++i) { p.pos[i] = static_cast<std::int16_t>(std::stoi(f[3 + i])); }
    p.moneyPerDay = static_cast<std::uint16_t>(std::stoul(f[6]));
    p.model = static_cast<std::int16_t>(std::stoi(f[7]));
    p.referenceIndex = static_cast<std::uint16_t>(std::stoul(f[8]));
    p.type = static_cast<std::uint8_t>(std::stoul(f[9]));
    p.flags = static_cast<std::uint8_t>(std::stoul(f[10]));
    sa::PickupObject& o = pool.objects[index];
    o = sa::PickupObject{};
    if (f[11] == "1") {
        o.present = true;
        o.model = static_cast<std::int16_t>(std::stoi(f[12]));
        o.objectFlags = static_cast<std::uint32_t>(std::stoul(f[13]));
        o.bonusValue = static_cast<std::uint8_t>(std::stoul(f[14]));
        o.costValue = static_cast<std::uint16_t>(std::stoul(f[15]));
        o.position = {Bits(f[16]), Bits(f[17]), Bits(f[18])};
        o.moveSpeed = {Bits(f[19]), Bits(f[20]), Bits(f[21])};
        o.underwater = f[22] == "1";
        o.scorched = f[23] == "1";
    }
}

std::string Statics(const sa::Pickups& pool) {
    std::string out;
    for (int i = 0; i < sa::Pickups::kCollectedCount; ++i) { out += (i ? "," : "") + std::to_string(pool.collected[i]); }
    return out + ";" + std::to_string(pool.collectedIndex) + ";" + std::to_string(pool.displayHelpMessage) + ";" +
           std::to_string(pool.playerOnWeaponPickup) + ";" + std::to_string(pool.collectPickupBuffer);
}

void SetStatics(sa::Pickups& pool, const std::string& text) {
    const auto f = Split(text, ';');
    const auto c = Split(f[0], ',');
    for (int i = 0; i < sa::Pickups::kCollectedCount; ++i) { pool.collected[i] = std::stoi(c[i]); }
    pool.collectedIndex = static_cast<std::uint16_t>(std::stoul(f[1]));
    pool.displayHelpMessage = static_cast<std::uint8_t>(std::stoul(f[2]));
    pool.playerOnWeaponPickup = std::stoi(f[3]);
    pool.collectPickupBuffer = std::stoi(f[4]);
}

std::string FormatWeapon(const sa::Weapon& w) {
    return std::to_string(w.type) + "," + std::to_string(static_cast<std::uint32_t>(w.state)) + "," +
           std::to_string(w.ammoInClip) + "," + std::to_string(w.totalAmmo) + "," + std::to_string(w.timeForNextShot) +
           "," + (w.fxActive ? "1" : "0");
}

std::string Player(const sa::PickupPlayer& player) {
    std::string slots;
    for (int i = 0; i < sa::PedWeapons::kSlotCount; ++i) { slots += (i ? "|" : "") + FormatWeapon(player.weapons->slots[i]); }
    return Hex8(player.health) + ";" + Hex8(player.armour) + ";" + std::to_string(player.money) + ";" + slots + ";" +
           std::to_string(player.weapons->activeSlot) + ";" + std::to_string(player.weapons->chosenWeapon) + ";" +
           std::to_string(player.delayedWeapon) + ";" + std::to_string(player.delayedWeaponAmmo) + ";" +
           std::to_string(player.weapons->playerFlags) + ";" + std::to_string(player.adrenalineEndTime) + ";" +
           Hex8(player.sprintEnergy);
}

void SetPlayer(sa::PickupPlayer& player, const std::string& text) {
    const auto f = Split(text, ';');
    player.health = Bits(f[0]);
    player.armour = Bits(f[1]);
    player.money = std::stoi(f[2]);
    const auto slots = Split(f[3], '|');
    for (int i = 0; i < sa::PedWeapons::kSlotCount; ++i) {
        const auto w = Split(slots[i], ',');
        sa::Weapon& weapon = player.weapons->slots[i];
        weapon = sa::Weapon{};
        weapon.type = std::stoi(w[0]);
        weapon.state = static_cast<sa::WeaponState>(std::stoul(w[1]));
        weapon.ammoInClip = static_cast<std::uint32_t>(std::stoul(w[2]));
        weapon.totalAmmo = static_cast<std::uint32_t>(std::stoul(w[3]));
        weapon.timeForNextShot = static_cast<std::uint32_t>(std::stoul(w[4]));
        weapon.fxActive = w[5] == "1";
    }
    player.weapons->activeSlot = static_cast<std::int8_t>(std::stoi(f[4]));
    player.weapons->chosenWeapon = static_cast<std::int8_t>(std::stoi(f[5]));
    player.delayedWeapon = std::stoi(f[6]);
    player.delayedWeaponAmmo = static_cast<std::uint32_t>(std::stoul(f[7]));
    player.weapons->playerFlags = static_cast<std::uint32_t>(std::stoul(f[8]));
    player.adrenalineEndTime = static_cast<std::uint32_t>(std::stoul(f[9]));
    player.sprintEnergy = Bits(f[10]);
}

std::string Coordinates(const sa::Vector3& v) { return Hex8(v.x) + "/" + Hex8(v.y) + "/" + Hex8(v.z); }

// The world of one operation; its calls are recorded as the oracle records the executable's.
class World : public sa::PickupWorld {
public:
    bool loaded{true}, canCreate{true}, touchPlayer{}, touchAny{}, water{}, ground{};
    int vehicles{};
    float waterLevel{}, groundZ{};
    std::uint32_t seed{};
    std::vector<std::string>* calls{};

    bool ModelLoaded(std::int32_t) override { return loaded; }
    void RequestModel(std::int32_t model) override { calls->push_back("request:" + std::to_string(model)); }
    bool CanCreateObject() override { return canCreate; }
    bool PlayerVehicleTouchesSphere(const sa::Vector3& centre, float radius) override {
        calls->push_back("touch:" + Coordinates(centre) + "/" + Hex8(radius));
        return touchPlayer;
    }
    bool AnyVehicleTouchesSphere(const sa::Vector3&, float) override { return vehicles > 0 && touchAny; }
    bool WaterLevel(float x, float y, float z, float& level) override {
        calls->push_back("water:" + Coordinates({x, y, z}));
        if (water) { level = waterLevel; }
        return water;
    }
    bool GroundZ(float x, float y, float zIn, float& z) override {
        if (close) {
            calls->push_back("ground:" + Coordinates({x, y, zIn}));
            const std::size_t i = groundCall++;
            z = Bits(closeZ.at(i));
            return closeFound.at(i) == '1';
        }
        z = groundZ;
        return ground;
    }
    bool LineOfSightClear(const sa::Vector3& from, const sa::Vector3& to, bool vehiclesToo, bool objects) override {
        calls->push_back("los:" + Coordinates(from) + "/" + Coordinates(to) + ":1" + (vehiclesToo ? "1" : "0") + "0" +
                         (objects ? "1" : "0") + "000");
        return closeLos.at(losCall++) == '1';
    }
    bool SphereTouchesVehicle(const sa::Vector3& centre, float radius) override {
        calls->push_back("sphere:" + Coordinates(centre) + "/" + Hex8(radius) + ":010000:0");
        return closeSphere.at(sphereCall++) == '1';
    }
    // CreatePickupCoorsCloseToCoors: the answers in call order.
    bool close{};
    std::string closeFound, closeLos, closeSphere;
    std::vector<std::string> closeZ;
    std::size_t groundCall{}, losCall{}, sphereCall{};
    std::int32_t Rand() override {
        seed = seed * 214013u + 2531011u;
        return static_cast<std::int32_t>((seed >> 16) & 0x7FFF);
    }
};

std::vector<std::string> EventCalls(const std::vector<sa::PickupEvent>& events) {
    std::vector<std::string> out;
    for (const sa::PickupEvent& e : events) {
        switch (e.kind) {
        case sa::PickupEventKind::Audio: out.push_back("fe:" + std::to_string(e.a)); break;
        case sa::PickupEventKind::Say: out.push_back("say:" + Hex(static_cast<std::uint32_t>(e.a))); break;
        case sa::PickupEventKind::Help:
            out.push_back(std::string("help:") + e.text + ":" + std::to_string(e.a) + ":0:" + std::to_string(e.b));
            break;
        case sa::PickupEventKind::HelpWithNumber:
            out.push_back(std::string("help:") + e.text + "#" + std::to_string(e.a) + ":0:0:0");
            break;
        case sa::PickupEventKind::ClearHelp: out.push_back("help:clear:1:0:0"); break;
        case sa::PickupEventKind::Shake: out.push_back("shake"); break;
        case sa::PickupEventKind::ClearBlip: out.push_back("blip:" + Hex(static_cast<std::uint32_t>(e.a))); break;
        case sa::PickupEventKind::AddToHealthStat: out.push_back("healthstat:" + std::to_string(e.a)); break;
        case sa::PickupEventKind::IncrementStat: out.push_back("stat:" + Hex(static_cast<std::uint32_t>(e.a))); break;
        case sa::PickupEventKind::SetWantedLevel: out.push_back("wanted:" + std::to_string(e.a)); break;
        case sa::PickupEventKind::Explosion: out.push_back("explosion:" + Coordinates(e.position)); break;
        case sa::PickupEventKind::JetPack: out.push_back("jetpack"); break;
        case sa::PickupEventKind::Oyster: out.push_back("oyster"); break;
        case sa::PickupEventKind::Horseshoe: out.push_back("horseshoe"); break;
        default: break; // the pickup camera and the two player start set statics only
        }
    }
    return out;
}

bool IsEventCall(const std::string& call) {
    static const char* const prefixes[] = {"fe:", "say:", "help:", "shake", "blip:", "healthstat:", "stat:", "wanted:",
                                           "explosion:", "jetpack", "oyster", "horseshoe"};
    for (const char* prefix : prefixes) {
        if (call.rfind(prefix, 0) == 0) { return true; }
    }
    return false;
}

using Fields = std::map<std::string, std::string>;

Fields Parse(const std::vector<std::string>& tokens, std::size_t from) {
    Fields fields;
    for (std::size_t i = from; i < tokens.size(); ++i) {
        const auto eq = tokens[i].find('=');
        if (eq != std::string::npos) { fields[tokens[i].substr(0, eq)] = tokens[i].substr(eq + 1); }
    }
    return fields;
}

const char* const kMessages[] = {nullptr, "PROP_3", "PROP_4", "prop_3", "OTHER"};

struct Replay {
    const sa::WeaponInfoTable& table;
    sa::Pickups pool;
    sa::PedWeapons weapons;
    sa::PickupPlayer player;
    std::array<std::string, sa::Pickups::kCount> expected;
    Fields header;
    bool broken{};   // the scene already differed; its other operations are skipped
    int scene{-1};
    int operations{}, mismatches{};
    std::string op;
    Fields in;

    explicit Replay(const sa::WeaponInfoTable& weaponTable) : table(weaponTable) {}

    void Begin(int number, const Fields& fields) {
        scene = number;
        header = fields;
        broken = false;
        pool = sa::Pickups{};
        pool.Init();
        weapons = sa::PedWeapons{};
        weapons.hasPlayerData = true;
        player = sa::PickupPlayer{};
        player.weapons = &weapons;
        player.ownerFor = [this](std::int32_t type) {
            sa::WeaponOwner owner;
            owner.present = true;
            owner.skill = sa::PedWeaponSkill(table, type, 0, Bits(header.at("stat")), std::stoi(header.at("pedSkill")));
            owner.focusPlayer = true;
            owner.fastReload = header.at("fastReload") == "1";
            owner.statsProgress = Bits(header.at("progress"));
            owner.satchelSlotAmmo = static_cast<std::int32_t>(weapons.slots[8].totalAmmo);
            return owner;
        };
        for (int i = 0; i < sa::Pickups::kCount; ++i) { expected[i] = Entry(pool, i); }
    }

    void Fail(const std::string& what, const std::string& exe, const std::string& port) {
        broken = true;
        if (++mismatches <= 12) {
            std::cerr << "scene " << scene << " op " << op << " " << what << ":\n  exe  " << exe << "\n  port " << port << '\n';
        }
    }

    void Result(const Fields& out, const std::string& changes) {
        if (broken) { return; }
        ++operations;
        const auto I = [&](const char* key) { return std::stoll(in.at(key)); };
        const auto B = [&](const char* key) { return in.at(key) != "0"; };
        const auto F = [&](const char* key) { return Bits(in.at(key)); };

        sa::PickupFrame frame;
        frame.timeInMilliseconds = static_cast<std::uint32_t>(I("now"));
        frame.frameCounter = static_cast<std::uint32_t>(I("frame"));
        frame.timeStep = F("step");
        frame.cameraPosition = Vec(in.at("camera"));
        frame.replayPlayback = B("replay");
        frame.cutsceneLoaded = B("cutLoaded");
        frame.cutsceneRunning = B("cutRunning");
        frame.widescreen = B("widescreen");
        frame.onMission = B("onMission");
        frame.frenzyOnGoing = B("frenzy");
        frame.killFrenzyAllowed = B("killFrenzy");
        frame.germanGame = B("german");
        frame.coopGame = B("coop");
        frame.secondPlayer = B("second");
        frame.collectPickupJustDown = B("collectDown");
        frame.padTarget = B("padTarget");
        frame.padMode = static_cast<std::uint16_t>(I("padMode"));
        frame.playerBusy = B("busy");
        frame.helpMessageDisplayed = B("helpShown");
        frame.pad2TouchedDelta = static_cast<std::uint32_t>(I("pad2delta"));

        player.position = Vec(in.at("pos"));
        player.coors = Vec(in.at("coors"));
        player.inVehicle = B("inVehicle");
        player.pedState = static_cast<std::int32_t>(I("pedState"));
        player.lastHSMissileLOSTime = static_cast<std::uint32_t>(I("lastHS"));
        player.wantedLevel = static_cast<std::int32_t>(I("wanted"));
        player.maxHealth = static_cast<std::uint8_t>(I("maxHealth"));
        player.maxArmour = static_cast<std::uint8_t>(I("maxArmour"));
        player.canStartMission = B("canStart");
        player.jetPack = B("jetpack");
        player.controlsDisabled = B("controlsOff");
        player.sprintEnergyReset = F("sprintReset");

        std::vector<std::string> worldCalls;
        World world;
        world.calls = &worldCalls;
        world.loaded = B("loaded");
        world.canCreate = B("canCreate");
        world.touchPlayer = B("touchPlayer");
        world.touchAny = B("touchAny");
        world.vehicles = static_cast<int>(I("vehicles"));
        world.water = B("water");
        world.waterLevel = F("waterLevel");
        world.ground = B("ground");
        world.groundZ = F("groundZ");
        weapons.trace = &worldCalls;

        std::vector<sa::PickupEvent> events;
        std::int64_t ret = 0;
        if (op == "one") {
            ret = pool.UpdatePickup(static_cast<int>(I("i")), table, frame, player, world, events) ? 1 : 0;
        } else if (op == "upd") {
            pool.Update(table, frame, player, world, events);
        } else if (op == "gen" || op == "genw") {
            const sa::Vector3 at = Vec(in.at("at"));
            const auto type = static_cast<std::uint8_t>(I("type"));
            const auto ammo = static_cast<std::uint32_t>(I("ammo"));
            const char* message = kMessages[I("msg")];
            if (op == "gen") {
                ret = pool.GenerateNewOne(table, frame, world, at, static_cast<std::uint32_t>(I("model")), type, ammo,
                                          static_cast<std::uint32_t>(I("mpd")), B("empty"), message);
            } else {
                ret = pool.GenerateNewOneWeaponType(table, frame, world, at, static_cast<std::int32_t>(I("weapon")), type,
                                                    ammo, B("empty"), message);
            }
        } else if (op == "rem") {
            pool.RemovePickUp(static_cast<std::int32_t>(I("handle")), events);
        } else if (op == "picked") {
            ret = pool.IsPickUpPickedUp(static_cast<std::int32_t>(I("handle"))) ? 1 : 0;
        } else if (op == "mpd") {
            pool.UpdateMoneyPerDay(static_cast<std::int32_t>(I("handle")), static_cast<std::uint16_t>(I("money")));
        } else if (op == "mission") {
            pool.RemoveMissionPickUps(events);
        } else if (op == "area") {
            const auto box = Split(in.at("box"), ',');
            pool.RemovePickUpsInArea(Bits(box[0]), Bits(box[1]), Bits(box[2]), Bits(box[3]), Bits(box[4]), Bits(box[5]),
                                     events);
        } else if (op == "unnecessary") {
            pool.RemoveUnnecessaryPickups(Vec(in.at("at")), F("radius"), events);
        } else if (op == "bubble") {
            ret = pool.TestForPickupsInBubble(Vec(in.at("at")), F("radius")) ? 1 : 0;
        } else if (op == "merge") {
            ret = pool.TryToMergeWeaponType(table, Vec(in.at("at")), static_cast<std::int32_t>(I("weapon")),
                                            static_cast<std::uint8_t>(I("type")), static_cast<std::uint32_t>(I("ammo")))
                      ? 1 : 0;
        } else if (op == "pass") {
            pool.PassTime(static_cast<std::uint32_t>(I("ms")));
        } else if (op == "objs") {
            pool.RemovePickupObjects();
        } else if (op == "money") {
            world.seed = static_cast<std::uint32_t>(I("seed"));
            pool.CreateSomeMoney(table, frame, world, Vec(in.at("at")), static_cast<std::int32_t>(I("amount")));
        } else if (op == "reinit") {
            pool.ReInit(events);
        } else if (op == "close") {
            world.seed = static_cast<std::uint32_t>(I("seed"));
            world.close = true;
            world.closeFound = in.at("gf");
            world.closeZ = Split(in.at("gz"), ',');
            world.closeLos = in.at("los");
            world.closeSphere = in.at("sph");
            const sa::Vector3 spot = pool.CreatePickupCoorsCloseToCoors(Vec(in.at("at")), player.coors, world);
            worldCalls.push_back("out:" + Coordinates(spot));
        } else {
            Fail("unknown operation", op, "");
            return;
        }
        weapons.trace = nullptr;

        if (std::to_string(ret) != out.at("ret")) { return Fail("return", out.at("ret"), std::to_string(ret)); }
        std::vector<std::string> exeEvents, exeWorld;
        if (out.at("calls") != "-") {
            for (const std::string& call : Split(out.at("calls"), ',')) {
                (IsEventCall(call) ? exeEvents : exeWorld).push_back(call);
            }
        }
        const std::string portEvents = Join(EventCalls(events), ",");
        if (Join(exeEvents, ",") != portEvents) { return Fail("events", Join(exeEvents, ","), portEvents); }
        if (Join(exeWorld, ",") != Join(worldCalls, ",")) {
            return Fail("world calls", Join(exeWorld, ","), Join(worldCalls, ","));
        }
        if (Statics(pool) != out.at("g")) { return Fail("statics", out.at("g"), Statics(pool)); }
        if (Player(player) != out.at("pl")) { return Fail("player", out.at("pl"), Player(player)); }
        if (changes != "-") {
            for (const std::string& change : Split(changes, ' ')) {
                const auto eq = change.find('=');
                expected[std::stoi(change.substr(0, eq))] = change.substr(eq + 1);
            }
        }
        for (int i = 0; i < sa::Pickups::kCount; ++i) {
            const std::string port = Entry(pool, i);
            if (port != expected[i]) { return Fail("pickup " + std::to_string(i), expected[i], port); }
        }
    }
};

void RunFixture(const sa::WeaponInfoTable& table, const std::string& path) {
    std::ifstream fixture(path);
    Replay replay(table);
    int scenes = 0;
    for (std::string line; std::getline(fixture, line);) {
        if (!line.empty() && line.back() == '\r') { line.pop_back(); }
        if (line.empty()) { continue; }
        const std::size_t space = line.find(' ');
        const std::string kind = line.substr(0, space);
        if (kind == "r") {
            // "r ret=.. calls=.. g=.. pl=.. d=<entries separated by spaces>"
            const std::size_t d = line.find(" d=");
            replay.Result(Parse(Split(line.substr(0, d), ' '), 1), line.substr(d + 3));
            continue;
        }
        const auto tokens = Split(line, ' ');
        if (kind == "scene") {
            ++scenes;
            replay.Begin(std::stoi(tokens[1]), Parse(tokens, 2));
        } else if (kind == "p") {
            const int index = std::stoi(tokens[1]);
            SetEntry(replay.pool, index, tokens[2]);
            replay.expected[index] = tokens[2];
        } else if (kind == "g") {
            SetStatics(replay.pool, tokens[1]);
        } else if (kind == "pl") {
            SetPlayer(replay.player, tokens[1]);
        } else if (kind == "op") {
            replay.op = tokens[1];
            replay.in = Parse(tokens, 2);
        }
    }
    Check(scenes > 0, "fixture scenes present");
    Check(replay.mismatches == 0, std::to_string(replay.mismatches) + " scenes differ");
    std::cout << scenes << " scenes, " << replay.operations << " operations compared, " << replay.mismatches
              << " scenes differ\n";
}

bool Has(const std::vector<sa::PickupEvent>& events, sa::PickupEventKind kind, std::int32_t a) {
    for (const sa::PickupEvent& e : events) {
        if (e.kind == kind && e.a == a) { return true; }
    }
    return false;
}

void Behaviour(const sa::WeaponInfoTable& table) {
    sa::Pickups pool;
    pool.Init();
    sa::PickupWorld world;
    sa::PedWeapons weapons;
    weapons.hasPlayerData = true;
    sa::PickupPlayer player;
    player.weapons = &weapons;
    player.ownerFor = [](std::int32_t) {
        sa::WeaponOwner owner;
        owner.present = true;
        owner.focusPlayer = true;
        return owner;
    };
    sa::PickupFrame frame;
    frame.timeInMilliseconds = 100000;
    frame.cameraPosition = {10.0f, 20.0f, 5.0f};
    std::vector<sa::PickupEvent> events;

    // A health pickup on the street: the handle is (reference 2 << 16) | slot 0, its object exists.
    const std::int32_t health = pool.GenerateNewOne(table, frame, world, {10.0f, 20.0f, 5.0f}, pool.models.health,
                                                    sa::pickup_type::OnStreet, 0);
    Check(health == 0x20000 && pool.objects[0].present, "first handle and object");
    player.position = player.coors = {10.5f, 20.0f, 5.5f};
    player.health = 40.0f;
    Check(pool.UpdatePickup(0, table, frame, player, world, events) && player.health == 100.0f, "health restored");
    Check(Has(events, sa::PickupEventKind::Audio, sa::pickup_audio::Health) &&
          Has(events, sa::PickupEventKind::AddToHealthStat, 60), "health sound and stat");
    Check((pool.pickups[0].flags & sa::pickup_flag::Disabled) && !pool.objects[0].present &&
          pool.pickups[0].regenerationTime == 130000, "street pickup regenerates in 30 s");
    // It comes back after the time once the player is more than 10 m away.
    frame.timeInMilliseconds = 130001;
    pool.UpdatePickup(0, table, frame, player, world, events);
    Check(!pool.objects[0].present, "no regeneration next to the player");
    player.position = player.coors = {30.0f, 20.0f, 5.0f};
    pool.UpdatePickup(0, table, frame, player, world, events);
    Check(pool.objects[0].present && !(pool.pickups[0].flags & sa::pickup_flag::Disabled), "regenerated");
    // Full health: the pickup stays.
    player.position = player.coors = {10.0f, 20.0f, 5.0f};
    Check(!pool.UpdatePickup(0, table, frame, player, world, events) && pool.objects[0].present, "full health keeps it");

    // An AK-47 with 60 rounds, picked up once: slot 5, the chosen weapon follows from the fist.
    const sa::WeaponInfo* ak = table.Get(sa::weapon::Ak47);
    const std::int32_t akHandle = pool.GenerateNewOneWeaponType(table, frame, world, {10.0f, 20.0f, 5.0f},
                                                                sa::weapon::Ak47, sa::pickup_type::Once, 60);
    const std::int32_t akIndex = pool.GetActualPickupIndex(akHandle);
    Check(akIndex == 1 && pool.pickups[1].model == ak->modelId1, "weapon pickup model");
    events.clear();
    Check(pool.UpdatePickup(akIndex, table, frame, player, world, events), "weapon collected");
    Check(weapons.slots[5].type == sa::weapon::Ak47 && weapons.slots[5].totalAmmo == 60 && weapons.chosenWeapon == 5,
          "AK-47 in slot 5 with the pickup's ammo");
    Check(pool.pickups[akIndex].type == sa::pickup_type::None && pool.GetActualPickupIndex(akHandle) == akIndex &&
          Has(events, sa::PickupEventKind::Audio, sa::pickup_audio::Weapon), "once pickup removed");

    // Money: collected into the player's money, or gone after 30 s.
    const std::int32_t cash = pool.GenerateNewOne(table, frame, world, {10.0f, 20.0f, 5.0f}, pool.models.money,
                                                  sa::pickup_type::Money, 250);
    const std::int32_t cashIndex = pool.GetActualPickupIndex(cash);
    events.clear();
    Check(pool.UpdatePickup(cashIndex, table, frame, player, world, events) && player.money == 250, "money collected");
    const std::int32_t cash2 = pool.GenerateNewOne(table, frame, world, {60.0f, 20.0f, 5.0f}, pool.models.money,
                                                   sa::pickup_type::Money, 250);
    frame.timeInMilliseconds += 30001;
    const std::int32_t cash2Index = pool.GetActualPickupIndex(cash2);
    Check(!pool.UpdatePickup(cash2Index, table, frame, player, world, events) &&
          pool.pickups[cash2Index].type == sa::pickup_type::None, "money times out, not collected");

    // CPickups::Update puts the collected handle where HAS_PICKUP_BEEN_COLLECTED finds it once.
    const std::int32_t armour = pool.GenerateNewOne(table, frame, world, {10.0f, 20.0f, 5.0f}, pool.models.bodyArmour,
                                                    sa::pickup_type::Once, 0);
    for (std::uint32_t i = 0; i < 6; ++i) {
        frame.frameCounter = i;
        pool.Update(table, frame, player, world, events);
    }
    Check(player.armour == 100.0f && pool.IsPickUpPickedUp(armour) && !pool.IsPickUpPickedUp(armour),
          "armour collected through Update");

    // A bribe asks for one wanted level less.
    pool.GenerateNewOne(table, frame, world, {10.0f, 20.0f, 5.0f}, pool.models.bribe, sa::pickup_type::OnStreetSlow, 0);
    player.wantedLevel = 3;
    events.clear();
    for (std::uint32_t i = 0; i < 6; ++i) {
        frame.frameCounter = i;
        pool.Update(table, frame, player, world, events);
    }
    Check(Has(events, sa::PickupEventKind::SetWantedLevel, 2), "bribe lowers the wanted level");
}

}

std::uint32_t FloatBits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

// DoPickUpEffects' scale (0x455C07): from the collision box, not the mesh (bug 285). Expected
// bits from the same float32 arithmetic (numpy): the weapon box 0.5 m -> 1.84, the info
// pickup's 0.4 m (dynamic.col) -> 2.2, the brass knuckles' mesh 0.16 m (what the port used) ->
// 4.9, a model past 1.2 m -> 1.0, the minigun 1.2 whatever its box.
void ObjectScale() {
    const auto Box = [](float x, float y, float z) {
        return sa::PickupObjectScale(331, {-x / 2, -y / 2, -z / 2}, {x / 2, y / 2, z / 2});
    };
    Check(FloatBits(sa::PickupObjectScale(331, sa::kWeaponColBoxMin, sa::kWeaponColBoxMax)) == 0x3feb8520u,
          "weapon box scale 1.84");
    Check(FloatBits(Box(0.4f, 0.4f, 0.4f)) == 0x400ccccdu, "0.4 m box scale 2.2");
    Check(FloatBits(Box(0.8f, 0.8f, 0.8f)) == 0x3fa66666u, "0.8 m box scale 1.3");
    Check(FloatBits(sa::PickupObjectScale(331, {0, 0, 0}, {0.1f, 0.16f, 0.04f})) == 0x409cccceu, "0.16 m box scale 4.9");
    Check(Box(2.0f, 0.1f, 0.1f) == 1.0f && Box(0.1f, 2.0f, 0.1f) == 1.0f && Box(0.1f, 0.1f, 2.0f) == 1.0f,
          "largest extent of any axis, at least 1");
    Check(sa::PickupObjectScale(0x16A, {0, 0, 0}, {0.1f, 0.1f, 0.1f}) == 1.2f, "minigun 1.2");
}

int main(int argc, char** argv) {
    ObjectScale();
    if (argc < 2) {
        if (failures) {
            std::cerr << failures << " failures\n";
            return 1;
        }
        std::cout << "pickups_behavior: needs data/weapon.dat (skipped)\n";
        return 0;
    }
    sa::AnimManager anims;
    sa::WeaponInfoTable table;
    table.LoadWeaponData(ReadFile(argv[1]), anims);
    Behaviour(table);
    if (argc > 2) { RunFixture(table, argv[2]); }
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "pickups_behavior: ok\n";
    return 0;
}
