#include "ExeTablesForTests.h"
#include "Cheat.h"
#include "CarCtrl.h"
#include "PopulationGroups.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// CCheat (docs/notes/cheats.ru.md): the typed string, its keys and every row of the function
// table against expectations read from the gta_sa.exe 1.0 US disassembly and, with a fixture of
// tools/prepare_cheat_oracle.py as the argument, against the executable itself.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        if (failures < 40) {
            std::cerr << "FAILED: " << what << '\n';
        }
        ++failures;
    }
}

std::uint32_t Bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return bits;
}

float Float(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, 4);
    return value;
}

// The game around CCheat as the oracle sees it: the fields the functions write, what their
// questions are answered with, and one line per call that leaves CCheat.
struct Recorder : sa::CheatGame {
    // Written by the cheats.
    std::uint32_t scale{Bits(1.0f)};
    int hours{12}, minutes{}, seconds{};
    std::uint32_t rain{}, wind{};
    std::int32_t money{};
    std::uint32_t health{Bits(100.0f)}, armour{}, vehicleHealth{Bits(1000.0f)};
    int gang{}, haze{};
    std::uint32_t playerFlags{};
    int wanted{};
    // Answers.
    bool cutscene{};
    int maxHealth{100}, maxArmour{100};
    bool driving{};
    int slot4{};
    bool player2{};
    int vehicleType{-1};
    bool vehicleOk{true};
    int trailerLoaded{1};
    std::vector<std::string> events;

    void Event(const std::string& line) { events.push_back(line); }
    static std::string Hex(std::uint32_t value) {
        char text[9];
        std::snprintf(text, sizeof(text), "%08x", value);
        return text;
    }

    bool CutsceneRunning() override { return cutscene; }
    void HelpMessage(bool deactivated) override { Event(deactivated ? "help 1" : "help 0"); }
    void IncrementStat(std::int32_t stat, float value) override {
        Event("statinc " + std::to_string(stat) + " " + Hex(Bits(value)));
    }
    void SetStatValue(std::int32_t stat, float value) override {
        Event("stat " + std::to_string(stat) + " " + Hex(Bits(value)));
    }
    void ForceWeatherNow(std::int32_t weather) override { Event("weather " + std::to_string(weather)); }
    void ReleaseWeather() override { Event("release"); }
    void SetRainAndWind(float r, float w) override { rain = Bits(r); wind = Bits(w); }
    float TimeScale() override { return Float(scale); }
    void SetTimeScale(float value) override { scale = Bits(value); }
    void SetClock(std::uint8_t h, std::uint8_t m, std::uint16_t s) override { hours = h; minutes = m; seconds = s; }
    void AddMoney(std::int32_t amount) override {
        money = static_cast<std::int32_t>(static_cast<std::uint32_t>(money) + static_cast<std::uint32_t>(amount));
    }
    std::uint8_t MaxHealth() override { return static_cast<std::uint8_t>(maxHealth); }
    std::uint8_t MaxArmour() override { return static_cast<std::uint8_t>(maxArmour); }
    void SetPlayerHealth(float value) override { health = Bits(value); }
    void SetPlayerArmour(float value) override { armour = Bits(value); }
    bool PlayerDriving() override { return driving; }
    std::int32_t WantedLevel() override { return wanted; }
    void CheatWantedLevel(std::int32_t level) override {
        Event("wanted " + std::to_string(level));
        wanted = level;
    }
    void RebuildPlayer() override { Event("rebuild"); }
    void SetPlayerClothes(const char* texture, const char* model, std::int32_t part) override {
        Event(std::string("clothes ") + (texture ? texture : "-") + " " + (model ? model : "-") + " " + std::to_string(part));
    }
    void ClearAdrenaline() override { playerFlags &= ~2u; }
    void GiveAdrenalinePickup() override { Event("adrenaline"); }
    bool SecondPlayer() override { return player2; }
    void GiveWeapon(std::int32_t player, std::int32_t type, std::int32_t ammo) override {
        Event("give " + std::to_string(player) + " " + std::to_string(type) + " " + std::to_string(ammo));
    }
    void SetCurrentWeapon(std::int32_t type) override { Event("current " + std::to_string(type)); }
    void GiveDelayedWeapon(std::int32_t type, std::int32_t ammo) override {
        Event("delayed " + std::to_string(type) + " " + std::to_string(ammo));
    }
    std::int32_t WeaponInSlot(std::int32_t slot) override { return slot == 4 ? slot4 : -1; }
    void GiveJetpack() override { Event("jetpack"); }
    void Suicide() override { Event("suicide"); }
    std::int32_t PlayerVehicleType() override { return vehicleType; }
    void SetPlayerVehicleHealth(float value) override { vehicleHealth = Bits(value); }
    void FixPlayerVehicle() override { Event("fix"); }
    void RequestModel(std::int32_t model, std::int32_t flags) override {
        Event("request " + std::to_string(model) + " " + std::to_string(flags));
    }
    void LoadAllRequestedModels() override { Event("load"); }
    void SetModelIsDeletable(std::int32_t model) override { Event("deletable " + std::to_string(model)); }
    bool ModelLoaded(std::int32_t model) override { return model == 584 && trailerLoaded == 1; }
    void StreamPedsIntoRandomSlots(const std::array<std::int32_t, 8>& models) override {
        std::string line = "peds";
        for (std::int32_t model : models) line += " " + std::to_string(model);
        Event(line);
    }
    void ReclassifyLoadedCars() override { Event("reclassify"); }
    void SetOnlyCreateRandomGangMembers(bool on) override { gang = on; }
    void SetHeatHaze(bool on) override { haze = on; }
    void Mayhem() override { Event("mayhem"); }
    void EverybodyAttacksPlayer() override { Event("attack"); }
    void BlowUpAllCars() override { Event("blowup"); }
    bool SpawnVehicle(std::int32_t model) override {
        Event("vehicle " + std::to_string(model));
        return vehicleOk;
    }
    void AttachTankerTrailer() override { Event("trailer"); }
};

std::int32_t Type(sa::Cheats& cheats, Recorder& game, const std::string& text) {
    std::int32_t last = -1;
    for (char key : text) {
        const std::int32_t row = cheats.AddToCheatString(key, game);
        if (row >= 0) last = row;
    }
    return last;
}

bool Has(const Recorder& game, const std::string& line) {
    for (const std::string& event : game.events) {
        if (event == line) return true;
    }
    return false;
}

void Behaviour() {
    using namespace sa::cheat;
    // Every known string runs its row. The letter strings are the ones found by searching the
    // keys; the phrases key the same rows.
    struct Known { const char* text; std::int32_t row; };
    static const Known known[]{
        {"LXGIWYL", 0}, {"KJKSZPJ", 1}, {"UZUMYMW", 2}, {"HESOYAM", 3}, {"OSRBLHH", 4}, {"ASNAEB", 5},
        {"AFZLLQLL", 6}, {"ICIKPYH", 7}, {"ALNSFMZO", 8}, {"AUIFRVQS", 9}, {"CFVFGMJ", 10}, {"YSOHNUL", 11},
        {"PPGWJHT", 12}, {"LIYOAAY", 13}, {"AJLOJYQY", 14}, {"BAGOWPG", 15}, {"FOOOXFT", 16}, {"AIWPRTON", 17},
        {"CQZIJMB", 18}, {"JQNTDMH", 19}, {"PDNEJOH", 20}, {"VPJTQWV", 21}, {"AQTBCODX", 22}, {"KRIJEBR", 23},
        {"UBHYZHQ", 24}, {"RZHSUEW", 25}, {"CPKTNWT", 26}, {"XICWMD", 27}, {"PGGOMOY", 28}, {"SZCMAWO", 29},
        {"ZEIIVG", 30}, {"YLTEICZ", 31}, {"LLQPFBN", 32}, {"IOWDLAC", 33}, {"AFSNMSMW", 35}, {"BTCDBCB", 36},
        {"JYSDSOD", 37}, {"KVGYZQK", 38}, {"ASBHGRB", 39}, {"BGLUAWML", 40}, {"CIKGCGX", 41}, {"MROEMZH", 42},
        {"BIFBUZZ", 43}, {"AFPHULTL", 44}, {"BEKKNQV", 45}, {"BGKGTJH", 46}, {"GUSNHDE", 47}, {"RIPAZHA", 48},
        {"JHJOECW", 49}, {"JUMPJET", 50}, {"KGGGDKP", 51}, {"JCNRUAD", 52}, {"COXEFGU", 53}, {"BSXSGGC", 54},
        {"XJVSNAJ", 55}, {"OFVIAC", 56}, {"MGHXYRM", 57}, {"CWJXUOC", 58}, {"LFGMHAL", 60}, {"BAGUVIX", 61},
        {"CVWKXAM", 62}, {"AIYPWZQP", 63}, {"YECGAA", 64}, {"AEZAKMI", 65}, {"LJSPQK", 66}, {"IAVENJQ", 67},
        {"AEDUWNV", 68}, {"IOJUFZN", 69}, {"PRIEBJ", 70}, {"MUNASEF", 71}, {"WANRLTW", 72}, {"OUIQDMW", 73},
        {"THGLOJ", 74}, {"FVTMNBZ", 75}, {"SJMAHPE", 76}, {"BMTPWHR", 77}, {"ZSOXFSQ", 78}, {"OGXSDAG", 79},
        {"EHIBXQS", 80}, {"VKYPQCF", 81}, {"NCSGDAG", 82}, {"VQIMAHA", 83}, {"OHDUDE", 84}, {"AKJJYGLC", 85},
        {"AMOMHRER", 86}, {"EEGCYXT", 87}, {"URKQSRK", 88}, {"AGBDLCID", 89},
        {"THUGSARMOURY", 0}, {"PROFESSIONALSKIT", 1}, {"NUTTERSTOYS", 2}, {"INEEDSOMEHELP", 3},
        {"TURNUPTHEHEAT", 4}, {"TURNDOWNTHEHEAT", 5}, {"PLEASANTLYWARM", 6}, {"TOODAMNHOT", 7}, {"DULLDULLDAY", 8},
        {"STAYINANDWATCHTV", 9}, {"CANTSEEWHEREIMGOING", 10}, {"TIMEJUSTFLIESBY", 11}, {"SPEEDITUP", 12},
        {"SLOWITDOWN", 13}, {"ROUGHNEIGHBOURHOOD", 14}, {"STOPPICKINGONME", 15}, {"SURROUNDEDBYNUTTERS", 16},
        {"TIMETOKICKASS", 17}, {"OLDSPEEDDEMON", 18}, {"NOTFORPUBLICROADS", 20}, {"VROCKPOKEY", 20},
        {"JUSTTRYANDSTOPME", 21}, {"WHERESTHEFUNERAL", 22}, {"CELEBRITYSTATUS", 23}, {"TRUEGRIME", 24},
        {"ALLCARSGOBOOM", 26}, {"WHEELSONLYPLEASE", 27}, {"STICKLIKEGLUE", 28}, {"GOODBYECRUELWORLD", 29},
        {"DONTTRYANDSTOPME", 30}, {"ALLDRIVERSARECRIMINALS", 31}, {"PINKISTHENEWCOOL", 32}, {"SOLONGASITSBLACK", 33},
        {"FLYINGFISH", 35}, {"WHOATEALLTHEPIES", 36}, {"BUFFMEUP", 37}, {"LEANANDMEAN", 38}, {"BLUESUEDESHOES", 39},
        {"ATTACKOFTHEVILLAGEPEOPLE", 40}, {"LIFESABEACH", 41}, {"ONLYHOMIESALLOWED", 42}, {"BETTERSTAYINDOORS", 43},
        {"NINJATOWN", 44}, {"LOVECONQUERSALL", 45}, {"EVERYONEISPOOR", 46}, {"EVERYONEISRICH", 47},
        {"CHITTYCHITTYBANGBANG", 48}, {"CJPHONEHOME", 49}, {"IWANTTOHOVER", 51}, {"TOUCHMYCARYOUDIE", 52},
        {"SPEEDFREAK", 53}, {"BUBBLECARS", 54}, {"NIGHTPROWLER", 55}, {"DONTBRINGONTHENIGHT", 56},
        {"SCOTTISHSUMMER", 57}, {"SANDINMYEARS", 58}, {"KANGAROO", 60}, {"NOONECANHURTME", 61},
        {"MANFROMATLANTIS", 62}, {"LETSGOBASEJUMPING", 63}, {"ROCKETMAN", 64}, {"IDOASIPLEASE", 65},
        {"BRINGITON", 66}, {"STINGLIKEABEE", 67}, {"IAMNEVERHUNGRY", 68}, {"STATEOFEMERGENCY", 69},
        {"CRAZYTOWN", 70}, {"TAKEACHILLPILL", 71}, {"FULLCLIP", 72}, {"IWANNADRIVEBY", 73}, {"GHOSTTOWN", 74},
        {"HICKSVILLE", 75}, {"WANNABEINMYGANG", 76}, {"NOONECANSTOPUS", 77}, {"ROCKETMAYHEM", 78},
        {"WORSHIPME", 79}, {"HELLOLADIES", 80}, {"ICANGOALLNIGHT", 81}, {"PROFESSIONALKILLER", 82},
        {"NATURALTALENT", 83}, {"FOURWHEELFUN", 85}, {"HITTHEROADJACK", 86}, {"ITSALLBULL", 87},
        {"FLYINGTOSTUNT", 88}, {"MONSTERMASH", 89},
    };
    bool rows[Count]{};
    for (const Known& entry : known) {
        sa::Cheats cheats;
        Recorder game;
        const std::int32_t row = Type(cheats, game, entry.text);
        Check(row == entry.row, std::string(entry.text) + " runs row " + std::to_string(entry.row) + ", got " +
                                    std::to_string(row));
        Check(cheats.HasPlayerCheated() && cheats.String()[0] == 0, std::string(entry.text) + " marks and clears");
        Check(Has(game, "help 0") && Has(game, "statinc 137 3f800000"), std::string(entry.text) + " message and stat");
        if (row >= 0) rows[row] = true;
        // A flag-only row is its flag; a row with a function runs it instead.
        if (row >= 0 && !sa::CheatHasFunction(row)) {
            Check(cheats.Active(row), std::string(entry.text) + " sets its flag");
        }
    }
    for (std::int32_t row = 0; row < Count; ++row) {
        const bool keyed = sa::CheatHashKey(row) != 0 || row == StockCar2;
        Check(rows[row] == keyed, "row " + std::to_string(row) + " has a string exactly when it has a key");
    }

    // The string holds the newest key first, so a code is keyed back to front.
    Check(sa::CheatKey("MAYOSEH") == 0xEECCEA2B && sa::CheatKey("") == 0xFFFFFFFF, "CKeyGen::GetKey");
    {
        sa::Cheats cheats;
        Recorder game;
        Check(Type(cheats, game, "HESOY") == -1 && std::string(cheats.String()) == "YOSEH", "newest key first");
        Check(Type(cheats, game, "AM") == MoneyArmourHealth, "the last key completes the code");
        Check(game.money == 250000 && game.armour == Bits(100.0f) && game.health == Bits(100.0f), "money, armour, health");
        Check(!Has(game, "fix"), "no vehicle: nothing to fix");
        // Lower case keys a different string; keys before a code do not matter.
        Check(Type(cheats, game, "hesoyam") == -1, "lower case has another key");
        Check(Type(cheats, game, "WWASDQQHESOYAM") == MoneyArmourHealth && game.money == 500000, "keys before the code");
        // 29 keys are kept: a code after more than that still runs.
        Check(Type(cheats, game, std::string(40, 'W') + "ATTACKOFTHEVILLAGEPEOPLE") == VillagePeople, "a 24 key code");
        Check(cheats.Active(VillagePeople) && cheats.Active(EveryoneArmed) && cheats.Active(EverybodyAttacksPlayer),
            "village people arms everyone and sets them on the player");
        Check(Type(cheats, game, "BGLUAWML") == VillagePeople && !cheats.Active(VillagePeople) &&
                  !cheats.Active(EveryoneArmed) && !cheats.Active(EverybodyAttacksPlayer), "and off again");
    }
    {
        // A flag cheat: on with "Cheat activated" (CHEAT1), off with "Cheat deactivated" (CHEAT8).
        sa::Cheats cheats;
        Recorder game;
        Type(cheats, game, "BAGUVIX");
        Check(cheats.Active(InfiniteHealth) && game.events[0] == "help 0", "on: CHEAT1");
        game.events.clear();
        Type(cheats, game, "BAGUVIX");
        Check(!cheats.Active(InfiniteHealth) && game.events[0] == "help 1", "off: CHEAT8");
        // During a cutscene keys are dropped.
        game.cutscene = true;
        Check(Type(cheats, game, "BAGUVIX") == -1 && cheats.String()[0] == 0, "no keys in a cutscene");
        game.cutscene = false;
        // The key 0 (rows 19, 34, 59, 90, 91) goes to the first row holding it.
        Check(Type(cheats, game, "JQNTDMH") == StockCar2 && Has(game, "vehicle 505"), "key 0 is the Rancher's row");
    }
    {
        // JQNTDMH (key 0): the exe has no guard for key 0 (0x438510); fewer than six keys are
        // never keyed (0x4384D3), and the empty string is never keyed either.
        using sa::cheat::StockCar2;
        Check(sa::CheatKey("HMDTNQJ") == 0 && sa::CheatHashKey(StockCar2) == 0, "JQNTDMH keys 0");
        const auto rancher = [](const char* typed, const char* start, const std::int32_t* on, std::size_t ons) {
            sa::Cheats cheats;
            Recorder game;
            if (start) cheats.SetString(start, std::strlen(start));
            for (std::size_t index = 0; index < ons; ++index) cheats.SetActive(on[index], true);
            const std::int32_t row = Type(cheats, game, typed);
            const bool spawned = Has(game, "vehicle 505");
            return std::pair<std::int32_t, bool>{row, spawned};
        };
        Check(rancher("JQNTDMH", nullptr, nullptr, 0) == std::pair<std::int32_t, bool>{StockCar2, true},
              "JQNTDMH: a Rancher");
        Check(rancher("JQNTDM", nullptr, nullptr, 0).first == -1, "JQNTDM: nothing");
        Check(rancher("QNTDMH", nullptr, nullptr, 0).first == -1, "QNTDMH: nothing");
        Check(rancher("JQNTD", nullptr, nullptr, 0).first == -1, "five keys: nothing");
        Check(rancher("XYZWJQNTDMH", nullptr, nullptr, 0).first == StockCar2, "after other keys");
        Check(rancher("H", "MDTNQJ", nullptr, 0).first == StockCar2, "completed in the string");
        const std::int32_t keyZero[]{34, 59, 90, 91};
        const auto flagged = rancher("JQNTDMH", nullptr, keyZero, 4);
        Check(flagged.first == StockCar2 && flagged.second, "the other key-0 rows' flags change nothing");
        Check(rancher("JQNTDMHJQNTDMH", nullptr, nullptr, 0).first == StockCar2, "twice: a Rancher each time");
    }
    {
        // Game speed: doubled below 4, halved above 0.25.
        sa::Cheats cheats;
        Recorder game;
        for (int press = 0; press < 4; ++press) Type(cheats, game, "SPEEDITUP");
        Check(game.scale == Bits(4.0f), "speed stops at 4");
        for (int press = 0; press < 6; ++press) Type(cheats, game, "SLOWITDOWN");
        Check(game.scale == Bits(0.25f), "and at 0.25");
        // Pink and black traffic exclude each other; ninja turns black on and off.
        Type(cheats, game, "LLQPFBN");
        Type(cheats, game, "IOWDLAC");
        Check(cheats.Active(BlackCars) && !cheats.Active(PinkCars), "black replaces pink");
        Type(cheats, game, "NINJATOWN");
        Check(cheats.Active(Ninja) && cheats.Active(BlackCars) && Has(game, "give 0 8 0") && Has(game, "current 8"),
            "ninja: black cars and a katana");
        Type(cheats, game, "NINJATOWN");
        Check(!cheats.Active(Ninja) && !cheats.Active(BlackCars), "ninja off: black cars off");
        // Clock cheats set the clock when they come on.
        Type(cheats, game, "NIGHTPROWLER");
        Check(cheats.Active(Midnight) && game.hours == 0 && game.minutes == 0, "midnight");
        Type(cheats, game, "OFVIAC");
        Check(cheats.Active(Dusk) && game.hours == 21, "21:00");
        // The themes replace each other.
        Type(cheats, game, "LIFESABEACH");
        Type(cheats, game, "CRAZYTOWN");
        Check(cheats.Active(Funhouse) && !cheats.Active(BeachParty) && game.haze == 1, "funhouse replaces the beach");
        Check(cheats.IsZoneStreamingAllowed(), "a theme is on");
        // ResetCheats.
        cheats.ResetCheats(game);
        bool any = false;
        for (bool flag : cheats.Flags()) any = any || flag;
        Check(!any && game.scale == Bits(1.0f) && !cheats.HasPlayerCheated() && game.events.back() == "release",
            "ResetCheats clears the flags, the speed and the weather");
    }
    {
        // HESOYAM in a car repairs it; in a boat only the health is set.
        sa::Cheats cheats;
        Recorder game;
        game.vehicleType = 0;
        game.vehicleHealth = Bits(300.0f);
        Type(cheats, game, "HESOYAM");
        Check(game.vehicleHealth == Bits(1000.0f) && Has(game, "fix"), "car repaired");
        game.events.clear();
        game.vehicleType = 5;
        game.vehicleHealth = Bits(300.0f);
        Type(cheats, game, "HESOYAM");
        Check(game.vehicleHealth == Bits(1000.0f) && !Has(game, "fix"), "boat: health only");
        // Wanted level: two stars up to six.
        game.wanted = 3;
        Type(cheats, game, "OSRBLHH");
        Check(game.wanted == 5, "two stars more");
        Type(cheats, game, "OSRBLHH");
        Check(game.wanted == 6, "six at most");
        // The tanker gets its trailer only when the cab was made and the trailer model is loaded.
        game.events.clear();
        Type(cheats, game, "AMOMHRER");
        Check(Has(game, "vehicle 514") && Has(game, "request 584 0") && Has(game, "trailer"), "tanker and trailer");
        game.events.clear();
        game.vehicleOk = false;
        Type(cheats, game, "AMOMHRER");
        Check(Has(game, "vehicle 514") && !Has(game, "trailer"), "no cab, no trailer");
    }
    {
        // DoCheats: a key down now and up on the frame before, lowest key first.
        sa::Cheats cheats;
        Recorder game;
        std::int16_t now[256]{}, before[256]{};
        const char* code = "ASNAEB";
        int ran = 0;
        for (const char* key = code; *key; ++key) {
            std::memset(now, 0, sizeof(now));
            now[static_cast<unsigned char>(*key)] = 255;
            ran += cheats.DoCheats(now, before, game);
            std::memcpy(before, now, sizeof(now));
            ran += cheats.DoCheats(now, before, game); // held: not typed again
            std::memset(before, 0, sizeof(before));
        }
        Check(ran == 1 && Has(game, "wanted 0"), "DoCheats types new presses");
    }
    {
        // CCheat::VehicleCheat's place: bound radius + 2 metres ahead, turned a quarter left.
        const float position[3]{10.0f, 20.0f, 3.0f}, forward[3]{0.0f, 1.0f, 0.0f};
        const sa::CheatVehiclePlacement place = sa::PlaceCheatVehicle(position, forward, 0.5f, 2.5f);
        Check(place.x == 10.0f && place.y == 24.5f && place.z == 3.0f && place.heading == 0.5f + 1.5707964f,
            "vehicle placement");
    }
    {
        // CVehicleModelInfo::ChooseVehicleColour's cheat branch (0x4C8500): black wins over pink,
        // a model without colours is black, otherwise the model's pairs are chosen.
        std::uint8_t colour = 7;
        Check(!sa::CheatVehicleColour(false, false, 4, colour) && colour == 7, "no traffic colour cheat");
        Check(sa::CheatVehicleColour(true, false, 4, colour) && colour == 126, "pink traffic");
        Check(sa::CheatVehicleColour(true, true, 4, colour) && colour == 0, "black over pink");
        colour = 7;
        Check(sa::CheatVehicleColour(true, false, 0, colour) && colour == 0, "no colours: black");
        colour = 7;
        Check(sa::CheatVehicleColour(true, false, 256, colour) && colour == 0, "the count is a byte");
    }
}

struct State {
    std::string flags, text;
    long long values[15]{};
};

bool ReadState(std::istringstream& in, State& state) {
    in >> state.flags >> state.text;
    std::string field;
    // cheated scale hours minutes seconds rain wind money health armour vehicleHealth gang haze flags wanted
    static const bool hex[15]{false, true, false, false, false, true, true, false, true, true, true, false, false, true, false};
    for (int index = 0; index < 15; ++index) {
        if (!(in >> field)) return false;
        state.values[index] = hex[index] ? static_cast<long long>(std::stoull(field, nullptr, 16)) : std::stoll(field);
    }
    return state.flags.size() == sa::cheat::Count && state.text.size() == 60;
}

std::vector<int> Bytes(const std::string& hex) {
    std::vector<int> bytes;
    if (hex == "-") return bytes;
    for (std::size_t at = 0; at + 1 < hex.size(); at += 2) bytes.push_back(std::stoi(hex.substr(at, 2), nullptr, 16));
    return bytes;
}

void Apply(const State& state, sa::Cheats& cheats, Recorder& game) {
    for (int row = 0; row < sa::cheat::Count; ++row) cheats.SetActive(row, state.flags[static_cast<std::size_t>(row)] == '1');
    std::string text;
    for (int byte : Bytes(state.text)) text.push_back(static_cast<char>(byte));
    cheats.SetString(text.data(), text.size());
    cheats.SetHasPlayerCheated(state.values[0] != 0);
    game.scale = static_cast<std::uint32_t>(state.values[1]);
    game.hours = static_cast<int>(state.values[2]);
    game.minutes = static_cast<int>(state.values[3]);
    game.seconds = static_cast<int>(state.values[4]);
    game.rain = static_cast<std::uint32_t>(state.values[5]);
    game.wind = static_cast<std::uint32_t>(state.values[6]);
    game.money = static_cast<std::int32_t>(state.values[7]);
    game.health = static_cast<std::uint32_t>(state.values[8]);
    game.armour = static_cast<std::uint32_t>(state.values[9]);
    game.vehicleHealth = static_cast<std::uint32_t>(state.values[10]);
    game.gang = static_cast<int>(state.values[11]);
    game.haze = static_cast<int>(state.values[12]);
    game.playerFlags = static_cast<std::uint32_t>(state.values[13]);
    game.wanted = static_cast<int>(state.values[14]);
}

std::string Describe(const sa::Cheats& cheats, const Recorder& game) {
    std::ostringstream out;
    for (bool flag : cheats.Flags()) out << (flag ? '1' : '0');
    out << ' ';
    // The exe's bytes after the first 0 are kept by the port too: a later key moves them back in.
    char text[3];
    const char* string = cheats.String();
    for (int index = 0; index < sa::kCheatStringSize; ++index) {
        std::snprintf(text, sizeof(text), "%02x", static_cast<unsigned char>(string[index]));
        out << text;
    }
    out << ' ' << cheats.HasPlayerCheated() << ' ' << Recorder::Hex(game.scale) << ' ' << game.hours << ' '
        << game.minutes << ' ' << game.seconds << ' ' << Recorder::Hex(game.rain) << ' ' << Recorder::Hex(game.wind)
        << ' ' << game.money << ' ' << Recorder::Hex(game.health) << ' ' << Recorder::Hex(game.armour) << ' '
        << Recorder::Hex(game.vehicleHealth) << ' ' << game.gang << ' ' << game.haze << ' '
        << Recorder::Hex(game.playerFlags) << ' ' << game.wanted;
    return out.str();
}

void Compare(const char* path) {
    std::ifstream file(path);
    Check(file.good(), std::string("fixture opens: ") + path);
    std::string line;
    sa::Cheats cheats;
    Recorder game;
    std::vector<std::string> events;
    std::vector<int> fired;
    int cases = 0, number = 0, typed = 0;
    while (std::getline(file, line)) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        const std::string where = "case " + std::to_string(number);
        if (kind == "keys") {
            std::string key;
            for (int row = 0; row < sa::cheat::Count; ++row) {
                in >> key;
                Check(sa::CheatHashKey(row) == std::stoul(key, nullptr, 16), "key of row " + std::to_string(row));
            }
        } else if (kind == "case") {
            ++number;
            cheats = sa::Cheats{};
            game = Recorder{};
            events.clear();
            fired.clear();
        } else if (kind == "init") {
            State state;
            Check(ReadState(in, state), where + ": init line");
            Apply(state, cheats, game);
        } else if (kind == "setup") {
            int vehicleOk = 0, cutscene = 0, driving = 0, player2 = 0;
            in >> cutscene >> game.maxHealth >> game.maxArmour >> driving >> game.slot4 >> player2 >> game.vehicleType >>
                vehicleOk >> game.trailerLoaded;
            game.cutscene = cutscene != 0;
            game.driving = driving != 0;
            game.player2 = player2 != 0;
            game.vehicleOk = vehicleOk != 0;
        } else if (kind == "typed") {
            std::string hex;
            in >> hex;
            for (int key : Bytes(hex)) {
                const std::int32_t row = cheats.AddToCheatString(static_cast<char>(key), game);
                if (row >= 0) fired.push_back(row);
                ++typed;
            }
        } else if (kind == "frame") {
            std::string now, before;
            in >> now >> before;
            std::int16_t newKeys[256]{}, oldKeys[256]{};
            for (int key : Bytes(now)) newKeys[key] = 255;
            for (int key : Bytes(before)) oldKeys[key] = 255;
            // DoCheats tells how many rows ran, not which: -1 stands for any row here.
            for (std::int32_t ran = cheats.DoCheats(newKeys, oldKeys, game); ran > 0; --ran) fired.push_back(-1);
        } else if (kind == "apply") {
            int row = 0;
            in >> row;
            cheats.ApplyCheat(row, game);
        } else if (kind == "reset") {
            cheats.ResetCheats(game);
        } else if (kind == "event") {
            events.push_back(line.substr(6));
        } else if (kind == "fired") {
            std::vector<int> expected;
            for (int row = 0; in >> row;) expected.push_back(row);
            bool same = fired.size() == expected.size();
            for (std::size_t index = 0; same && index < fired.size(); ++index) {
                same = fired[index] == expected[index] || fired[index] == -1;
            }
            Check(same, where + ": the rows that ran");
            if (events != game.events) {
                std::string detail = where + ": calls differ (" + std::to_string(events.size()) + " in the exe, " +
                                     std::to_string(game.events.size()) + " in the port)";
                for (std::size_t index = 0; index < events.size() || index < game.events.size(); ++index) {
                    const std::string exe = index < events.size() ? events[index] : "<none>";
                    const std::string port = index < game.events.size() ? game.events[index] : "<none>";
                    if (exe != port) {
                        detail += ": #" + std::to_string(index) + " exe '" + exe + "' port '" + port + "'";
                        break;
                    }
                }
                Check(false, detail);
            }
        } else if (kind == "state") {
            const std::string expected = line.substr(6);
            const std::string actual = Describe(cheats, game);
            Check(expected == actual, where + ": state\n  exe  " + expected + "\n  port " + actual);
            ++cases;
        }
    }
    Check(cases > 0, "the fixture has cases");
    std::cout << "cheats: " << cases << " cases and " << typed << " keys against the executable\n";
}

}


// The readers this port gives to flag-only rows: InvisibleCars (CAutomobile::Render 0x6A2B4B,
// CBoat::Render 0x6F0226) and the theme cheats' car group (StreamOneNewCar 0x1563B41).
void FlagReaders() {
    using D = sa::InvisibleCarsDraw;
    Check(sa::InvisibleCarsRender(false, 0, 0) == D::Everything, "invisible cars off");
    Check(sa::InvisibleCarsRender(true, 0, 0) == D::WheelsOnly, "an automobile keeps its wheels");
    Check(sa::InvisibleCarsRender(true, 0, 1) == D::WheelsOnly, "a monster truck is an automobile");
    Check(sa::InvisibleCarsRender(true, 0, 3) == D::Everything && sa::InvisibleCarsRender(true, 0, 4) == D::Everything,
          "CHeli::Render and CPlane::Render do not read the flag");
    Check(sa::InvisibleCarsRender(true, 5, 5) == D::Nothing, "a boat draws nothing");
    Check(sa::InvisibleCarsRender(true, 9, 9) == D::Everything, "a bike does not read the flag");
    Check(!sa::InvisibleCarsDrawsNode(1) && sa::InvisibleCarsDrawsNode(2) && sa::InvisibleCarsDrawsNode(7) &&
              !sa::InvisibleCarsDrawsNode(8),
          "only wheel frames 2..7");
    sa::CarThemeCheats t;
    Check(sa::CheatCarGroup(t) == -1, "no theme, no group");
    t.funhouse = true;
    Check(sa::CheatCarGroup(t) == 33, "funhouse 33");
    t.ninja = true;
    Check(sa::CheatCarGroup(t) == 32, "ninja before funhouse");
    t.allCarsAreGreat = true;
    Check(sa::CheatCarGroup(t) == 31, "great 31");
    t.allCarsAreShit = true;
    Check(sa::CheatCarGroup(t) == 30, "shit before great");
    t.countrysideInvasion = true;
    Check(sa::CheatCarGroup(t) == 3, "countryside 3");
    t.beachParty = true;
    Check(sa::CheatCarGroup(t) == 4, "beach party first, group 4");
    sa::PopulationGroups groups;
    Check(!sa::CarGroupHasModel(groups, 30, 400), "an empty group has no model");
}

int main(int argc, char** argv) {
    if (!sa_test::LoadExeTablesOrSkip()) {
        return 0;
    }
    Behaviour();
    FlagReaders();
    if (argc > 1) {
        Compare(argv[1]);
    }
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "cheats: ok\n";
    return 0;
}
